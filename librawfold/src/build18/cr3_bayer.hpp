#pragma once
#include "cr3_layout.hpp"
#include "cr3_jpeg.hpp"
#include <cmath>

namespace cr3 {
struct Crop {int x,y;};
// Canon SensorInfo, TIFF SHORT[17] relative to the CMT3 box, not the file.
// Use the stored active rectangle, not a centre crop or camera-specific LUT.
inline Crop sensorCrop(const ByteVec& file,const cr3layout::Track& t,const cr3jpeg::Image& im) {
  using namespace cr3layout::detail;
  Bytes movie,vendor,maker;
  check(child(file,"moov",movie) && child(movie,"uuid",vendor) && vendor.size()>=16
        && child(vendor.subspan(16),"CMT3",maker),"No CR3 sensor information");
  auto get=[&](size_t pos,U n=2){
    check(pos<=maker.size() && n<=maker.size()-pos);
    U v=0;
    for(U i=0;i<n;i++)v|=U(maker[pos+i])<<(8*i);
    return v;
  };
  check(get(0,4)==0x002a4949);
  size_t p=get(4,4);U count=get(p);p+=2;
  check(count<=1024 && p+12*count<=maker.size());
  for(U n=0;n<count;n++,p+=12) {
    if(get(p)!=0xe0)continue;
    check(get(p+2)==3 && get(p+4,4)>=9);
    size_t pos=get(p+8,4);
    check(get(pos+2)==t.width && get(pos+4)==t.height);
    U x=get(pos+10),y=get(pos+12);
    check(x+im.w<=t.width && y+im.h<=t.height &&
          x+im.w==get(pos+14)+1 && y+im.h==get(pos+16)+1,"CR3 active area differs from JPEG");
    return {int(x),int(y)};
  }
  throw std::runtime_error("Missing Canon SensorInfo");
}

// Predict spatial detail *before* the Bayer network. Fit a luminance filter to
// same-phase differences in this photo. The decoder needs only signed Q8 taps.
// Each basis function has zero DC response; dark margins are untouched.
struct BayerGuide {
  static constexpr int N=4;
  using Features=std::array<int,N>;
  struct Fit {
    double sum[N][N+1]{};
    void sample(const Features& a,int target) {
      double weight=1.0/(64+std::abs(target));
      for(int i=0;i<N;i++) {
        double z=a[i]*weight;
        for(int j=i;j<N;j++)sum[i][j]+=z*a[j];
        sum[i][N]+=z*target;
      }
    }
    Features solve() const {
      double m[N][N+1];
      for(int i=0;i<N;i++) {
        for(int j=0;j<=N;j++)m[i][j]=j<i?sum[j][i]:sum[i][j];
        m[i][i]+=64+sum[i][i]*0.005;
      }
      for(int i=0;i<N;i++) {
        double z=m[i][i];
        for(int j=i;j<=N;j++)m[i][j]/=z;
        for(int r=0;r<N;r++)if(r!=i) {
          double k=m[r][i];
          for(int j=i;j<=N;j++)m[r][j]-=k*m[i][j];
        }
      }
      Features result;
      for(int i=0;i<N;i++)result[i]=int(std::lround(std::clamp(m[i][N]*256.,-8191.,8191.)));
      return result;
    }
  };
  const cr3jpeg::Image& image;
  Crop origin;
  int width;
  std::array<Features,16*4> filters{};
  BayerGuide(const cr3jpeg::Image& jpeg,Crop crop,int w):
    image(jpeg),origin(crop),width(w) {}
  Features features(int x,int y) const {
    auto at=image.y.data()+y*image.w+x;
    Features a;
    for(int k=0;k<N;k++) {
      int d=1<<k;
      a[k]=4*at[0]-at[-d]-at[d]-at[-image.w*d]-at[image.w*d];
    }
    return a;
  }
  int index(int x,int y) const {
    int cell=image.y[y*image.w+x]>>4;
    return cell*4+2*(y&1)+(x&1);
  }
  void train(const Pixels& a) {
    std::vector<Fit> stats(filters.size());
    for(int y=10;y<image.h-8;y++) {
      auto row=a.data()+(y+origin.y)*width+origin.x;
      for(int x=10+(y*19%7);x<image.w-8;x+=7) {
        auto v=features(x,y),l=features(x-2,y),u=features(x,y-2);
        for(int i=0;i<N;i++)v[i]=2*v[i]-l[i]-u[i];
        stats[index(x,y)].sample(v,2*row[x]-row[x-2]-(row-width*2)[x]);
      }
    }
    for(size_t i=0;i<filters.size();i++)filters[i]=stats[i].solve();
  }
  void apply(Pixels& a,bool inverse,U y0,U y1) const {
    for(int y=std::max(8,int(y0)-origin.y);y<std::min(image.h-8,int(y1)-origin.y);y++) {
      auto row=a.data()+(y+origin.y)*width+origin.x;
      for(int x=8;x<image.w-8;x++) {
        auto v=features(x,y);
        auto& weights=filters[index(x,y)];
        int correction=0;
        for(int i=0;i<N;i++)correction+=v[i]*weights[i];
        correction=std::clamp((correction+128)>>8,-4095,4095);
        row[x]=Pixel((int(row[x])+(inverse?correction:-correction))&16383);
      }
    }
  }
  // Each independently coded NN band can keep its old samples. Both
  // variants use the same inferred CFA, even when the filter changes it.
  ByteVec encode(Pixels& a,camera08::sensorNet::SensorLayout& layout,bool& selected) {
    using namespace camera08::sensorNet;
    static_assert(bands==24);
    train(a);
    flz::detail::align_layout(std::span<const uint16_t>(a),layout);
    std::array<ByteVec,bands> parts;
    std::array<size_t,bands> gains{};
    neural::parallel([&](U i){
      U y=boundary(i,layout),stop=boundary(i+1,layout);
      auto encodeBand=[&](){
        neural::BlockWriter w;
        check(code(w,layout,a.data(),y,stop-y,false));
        w.flush();
        return std::move(w.out);
      };
      parts[i]=encodeBand();
      apply(a,false,y,stop);
      auto filtered=encodeBand();
      if(filtered.size()<parts[i].size()) {
        gains[i]=parts[i].size()-filtered.size();
        parts[i]=std::move(filtered);
      }
    });
    U mask=0;size_t gain=0;
    for(U i=0;i<bands;i++)if(gains[i]){mask|=1u<<i;gain+=gains[i];}
    selected=gain>3+filters.size()*N*2;
    ByteVec out;
    if(selected) {
      put(out,mask,3);
      for(auto& f:filters)for(int v:f)put(out,U(v+8192),2);
    }
    put(out,U(width));put(out,layout.green_diagonal,1);
    for(U i=0;i<bands;i++) {
      if(!selected && gains[i]) {
        U y=boundary(i,layout),stop=boundary(i+1,layout);
        apply(a,true,y,stop);
        neural::BlockWriter w;
        check(code(w,layout,a.data(),y,stop-y,false));
        w.flush();parts[i]=std::move(w.out);
      }
      put(out,U(parts[i].size()));add(out,parts[i]);
    }
    return out;
  }
  Pixels decode(const camera08::Strip& s,const ByteVec& b,size_t start,size_t end) {
    using namespace camera08::sensorNet;
    check(start+3+filters.size()*N*2<end);
    U mask=rd(b,start,3);start+=3;check(mask);
    for(auto& f:filters)for(int& v:f) {
      v=int(rd(b,start,2))-8192;start+=2;
      check(v>=-8191 && v<=8191);
    }
    SensorLayout l;
    auto a=decodePixels(s,b,start,end,false,l);
    neural::parallel([&](U i){
      if(mask&(1u<<i))apply(a,true,boundary(i,l),boundary(i+1,l));
    });
    return a;
  }
};
} // namespace cr3
