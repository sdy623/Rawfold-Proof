#pragma once
#include "camera_jpeg.hpp"
#include "rgb.hpp"

// Fixed-point guide, never used to render the JPEG. Storage coordinates, no
// EXIF rotation. 5D3 JPEG registration, not LibRaw's larger active window
// (122,80). This offset affects prediction only, never the stored dimensions.
namespace guide {
constexpr int w=5760,h=3840,W=5920,H=3950,X=140,Y=96;
constexpr int zigzag[64]={
  0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,
  7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,
  31,39,46,53,60,61,54,47,55,62,63};
// 4096 * 1/2 * C(k) * cos(pi*(2*x+1)*k/16)
constexpr int basis[8][8]={
  {1448,2009,1892,1703,1448,1138,784,400},
  {1448,1703,784,-400,-1448,-2009,-1892,-1138},
  {1448,1138,-784,-2009,-1448,400,1892,1703},
  {1448,400,-1892,-1138,1448,1703,-784,-2009},
  {1448,-400,-1892,1138,1448,-1703,-784,2009},
  {1448,-1138,-784,2009,-1448,-400,1892,-1703},
  {1448,-1703,784,400,-1448,2009,-1892,1138},
  {1448,-2009,1892,-1703,1448,-1138,784,-400}
};
// One 8x8 guide block, not the gallery decoder. Preserve both rounding
// stages exactly. Reflection of a basis row negates only the odd terms.
inline void idct(const int* coefficients,const uint8_t* quant,uint8_t* p,int stride) {
  int z[64],t[64];
  for(int k=0;k<64;k++)z[zigzag[k]]=coefficients[k]*quant[k];
  for(int r=0;r<8;r++) {
    auto a=z+8*r;
    if(!(a[1]|a[2]|a[3]|a[4]|a[5]|a[6]|a[7])) {
      std::fill_n(t+8*r,8,int((int64_t(basis[0][0])*a[0]+128)>>8));
      continue;
    }
    for(int x=0;x<4;x++) {
      int64_t even=128,odd=0;
      for(int k=0;k<8;k+=2) {
        even+=int64_t(basis[x][k])*a[k];
        odd+=int64_t(basis[x][k+1])*a[k+1];
      }
      t[8*r+x]=int((even+odd)>>8);
      t[8*r+7-x]=int((even-odd)>>8);
    }
  }
  for(int r=0;r<4;r++) for(int x=0;x<8;x++) {
    int64_t even=32768,odd=0;
    for(int k=0;k<8;k+=2) {
      even+=int64_t(basis[r][k])*t[8*k+x];
      odd+=int64_t(basis[r][k+1])*t[8*(k+1)+x];
    }
    p[r*stride+x]=uint8_t(std::clamp<int64_t>(128+((even+odd)>>16),0,255));
    p[(7-r)*stride+x]=uint8_t(std::clamp<int64_t>(128+((even-odd)>>16),0,255));
  }
}
struct Image {
  ByteVec y,cb,cr;
  explicit Image(const ByteVec &jpg,bool color=false):y(w*h),cb(color?w*h/2:0),cr(cb.size()) {
    camera::Frame f(jpg);
    int dc[3]{};
    f.walk<false,true>(nullptr,nullptr,[&](int m,int i,int *v){
      if(i>=2 && !color)return;
      int c=i<2?0:i-1;
      v[0]=dc[c]+=v[0];check(std::abs(dc[c])<=2048);
      int stride=c?w/2:w;
      auto p=(c==0?y:c==1?cb:cr).data()+(m/360)*8*stride+(m%360)*(c?8:16)+(i==1?8:0);
      idct(v,jpg.data()+(c?72:7),p,stride);
    });
  }
  std::vector<rgb::Sums> sums() const {
    check(!cb.empty());
    std::vector<rgb::Sums> out(rgb::N);
    for(int row=0;row<h;row++)for(int x=0;x<w;x++) {
      int i=row*w+x,l=y[i],b=cb[i/2]-128,r=cr[i/2]-128;
      int ch=(x&1)+(row&1);
      int u=std::clamp(l+(ch==0 ? 359*r : ch==1 ? -88*b-183*r : 454*b)/256,0,255);
      out[((row+Y)/10)*rgb::W+(x+X)/10][ch]+=u*u/5;
    }
    return out;
  }
};

// Matched spatial high-pass filter over the luminance plane. Gains are learned
// on same-phase gradients, not the test set. Only integer coefficients are
// serialized; the decoder does not need the original measurements to choose one.
struct Guide {
  static constexpr int bins=16;
  int gain[4][bins]{};
  const ByteVec &y;
  explicit Guide(const Image &im):y(im.y){}
  int hp(int i) const {
    return 8*y[i]-y[i-2]-y[i+2]-y[i-2*w]-y[i+2*w]
        -y[i-2-2*w]-y[i+2-2*w]-y[i-2+2*w]-y[i+2+2*w];
  }
  static int at(int r,int x){return (r+Y)*W+x+X;}
  void train(const Pixels &raw,ByteVec &out) {
    check(raw.size()==W*H);
    struct Stat {int64_t xy=0,xx=0;} stats[4][bins]{};
    for(int r=6;r<h-4;r++) for(int x=6;x<w-4;x++) {
      int i=r*w+x,p=at(r,x);
      auto &s=stats[(r%2)*2+x%2][y[i]>>4];
      int a=2*hp(i)-hp(i-2)-hp(i-2*w),b=2*raw[p]-raw[p-2]-raw[p-2*W];
      s.xy+=int64_t(a)*b;s.xx+=a*a;
    }
    for(int c=0;c<4;c++)for(int k=0;k<bins;k++) {
      auto s=stats[c][k];
      gain[c][k]=int(std::clamp<int64_t>(s.xy*256/(100000+s.xx),0,4096));
      put(out,gain[c][k],2);
    }
  }
  void read(const ByteVec &b,size_t &p,size_t end) {
    check(p+8*bins<=end);
    for(auto &phase:gain)for(int &a:phase){a=rd(b,p,2);check(a<=4096);p+=2;}
  }
  void apply(Pixels &raw,bool inverse) const {
    check(raw.size()==W*H);
    for(int r=4;r<h-4;r++) for(int x=4;x<w-4;x++) {
      int i=r*w+x,p=at(r,x);
      int v=std::clamp((gain[(r%2)*2+x%2][y[i]>>4]*hp(i)+128)>>8,-2048,2048);
      // Modular subtract/add on the 14-bit alphabet. No clipping of raw values.
      raw[p]=Pixel((int(raw[p])+(inverse?v:-v))&16383);
    }
  }
};
} // namespace guide
