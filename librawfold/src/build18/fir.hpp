#pragma once
#include "guide.hpp"

namespace guide {
// Predict only the detail component. Fit a small linear filter per phase
// and luma range on same-colour differences (not on absolute raw values).
// All four CFA phases have their own responses to sharpened JPEG edges.
struct Filter {
  static constexpr int K=12;
  int weight[4][8][K]{};
  const Image &im;
  bool color;
  Filter(const Image &image,bool chroma):im(image),color(chroma){}
  using Features=std::array<int,K>;
  static int ring(const uint8_t *p,int dx,int dy) {
    return p[-dx]+p[dx]+p[-dy]+p[dy];
  }
  Features features(int i) const {
    const auto *y=im.y.data()+i;
    int ref=ring(y,8,w*8);
    Features f={4*y[0]-ref,2*(y[-1]+y[1])-ref,2*(y[-w]+y[w])-ref,
      ring(y,w+1,w-1)-ref,ring(y,2,2*w)-ref,ring(y,2*w+2,2*w-2)-ref,
      ring(y,4,4*w)-ref,ring(y,4*w+4,4*w-4)-ref};
    if(color) {
      auto addChroma=[&](const uint8_t *p,int j) {
        int avg=ring(p,4,w*4);
        f[j]=4*p[0]-avg; f[j+1]=ring(p,1,w)-avg;
      };
      addChroma(im.cb.data()+i/2,8);addChroma(im.cr.data()+i/2,10);
    }
    return f;
  }
  int level(int i) const {
    return (ring(im.y.data()+i,2,w*2)+4*im.y[i])/8;
  }
  // Encoder-only, still the same mode 30 integer weights. Fit *the difference
  // of two interpolated predictions* instead of classifying a difference by
  // the first endpoint's brightness. Two round reweighting for heavy tails.
  void refine(const Pixels &a,ByteVec &out,U iso) {
    check(!color && a.size()==W*H);
    canon::Noise noise;
    noise.estimate(a,W,H,iso);
    constexpr int taps=8,n=8*taps;
    neural::parallel([&](U phase) {
      if(phase>=4)return;
      int c=int(phase);
      std::array<double,n> solution{};
      for(int pass=0;pass<2;++pass) {
        double m[n][n+1]{};
        for(int r=12+c/2;r<h-10;r+=2) for(int x=12+c%2+2*(r*7%29);x<w-10;x+=58) {
          int i=r*w+x,p=Guide::at(r,x);
          bool hor=((r+x)&2)!=0;
          int j=i-(hor?2:2*w),q=p-(hor?2:2*W);
          double target=int(a[p])-int(a[q]);
          int index[32],size=0;
          double value[32];
          for(int pos:{i,j}) {
            auto f=features(pos);
            int t=std::clamp(level(pos)-16,0,223);
            for(int k=0;k<2;++k) {
              double scale=(pos==i?1.:-1.)*(k?t%32:32-t%32)/32;
              for(int b=0;b<taps;++b) {
                index[size]=(t/32+k)*taps+b;
                value[size++]=scale*f[b];
              }
            }
          }
          double e=target;
          if(pass)for(int t=0;t<size;t++)e-=value[t]*solution[index[t]];
          double tau=std::max(16,2*noise.scale(c,(a[p]+a[q])/2));
          double scale=tau/(tau+std::abs(e));
          for(int t=0;t<size;++t) {
            auto &row=m[index[t]];
            double u=scale*value[t];
            for(int k=0;k<size;++k)row[index[k]]+=u*value[k];
            row[n]+=u*target;
          }
        }
        // Positive diagonal prior, so empty luminance intervals are valid.
        for(int j=0;j<n;++j) {
          double den=m[j][j]+50000.;
          for(int k=j+1;k<=n;++k)m[j][k]/=den;
          for(int r=j+1;r<n;++r)
            for(int k=j+1;k<=n;++k)m[r][k]-=m[r][j]*m[j][k];
        }
        for(int j=n-1;j>=0;--j) {
          solution[j]=m[j][n];
          for(int k=j+1;k<n;++k)solution[j]-=m[j][k]*solution[k];
        }
      }
      for(int l=0;l<8;l++)for(int j=0;j<K;j++) {
        int v=j<taps?int(std::round(std::clamp(solution[l*taps+j],-100.,100.)*256)):0;
        weight[c][l][j]=v;
      }
    });
    for(auto &phase:weight)for(auto &row:phase)for(int v:row)put(out,v+32768,2);
  }
  void train(const Pixels &a,ByteVec &out) {
    check(a.size()==W*H);
    double stats[4][8][K][K+1]{};
    for(int r=12;r<h-10;r++) for(int x=12+(r*7%13);x<w-10;x+=13) {
      int i=r*w+x,p=Guide::at(r,x);
      int v=(r+x)&2;
      auto f=features(i),g=features(i-(v?2:2*w));
      auto &s=stats[2*(r&1)+(x&1)][level(i)>>5];
      int z=int(a[p])-int(a[p-(v?2:2*W)]);
      for(int j=0;j<K;j++)f[j]-=g[j];
      double robust=512./(512+std::abs(z));
      for(int j=0;j<K;j++) {
        double m=robust*f[j];
        for(int k=0;k<K;k++)s[j][k]+=m*f[k];
        s[j][K]+=m*z;
      }
    }
    for(int c=0;c<4;c++)for(int l=0;l<8;l++) {
      auto &m=stats[c][l];
      for(int j=0;j<K;j++)m[j][j]+=500000;
      for(int j=0;j<K;j++) {
        double den=m[j][j];
        for(int k=j;k<=K;k++)m[j][k]/=den;
        for(int r=0;r<K;r++) if(r!=j) {
          double z=m[r][j];
          for(int k=j;k<=K;k++)m[r][k]-=z*m[j][k];
        }
      }
      for(int j=0;j<K;j++) {
        int v=int(std::round(std::clamp(m[j][K],-100.,100.)*256));
        weight[c][l][j]=v;put(out,v+32768,2);
      }
    }
  }
  void read(const ByteVec &b,size_t &p,size_t end) {
    check(p+4*8*K*2<=end);
    for(auto &phase:weight)for(auto &row:phase)for(auto &a:row) {
      a=int(rd(b,p,2))-32768;check(std::abs(a)<=25600);p+=2;
    }
  }
  void apply(Pixels &a,bool inverse) const {
    check(a.size()==W*H);
    neural::parallel([&](U band){
      int first=10+int(band)*(h-20)/neural::N;
      int last=10+int(band+1)*(h-20)/neural::N;
      for(int r=first;r<last;r++)for(int x=10;x<w-10;x++){
        int i=r*w+x,p=Guide::at(r,x);
        auto f=features(i);
        int t=std::clamp(level(i)-16,0,223),sum=0;
        auto &lo=weight[2*(r&1)+(x&1)][t/32];
        auto &hi=weight[2*(r&1)+(x&1)][t/32+1];
        for(int j=0;j<K;j++)sum+=f[j]*((lo[j]*(32-t%32)+hi[j]*(t%32)+16)>>5);
        int z=std::clamp((sum+128)>>8,-3072,3072);
        a[p]=Pixel((int(a[p])+(inverse?z:-z))&16383);
      }
    });
  }
};
} // namespace guide
