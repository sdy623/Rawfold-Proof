#pragma once
#include "codec.hpp"
#include <initializer_list>

// The small RGB strip is linear sensor data, not the display-referred JPEG.
// Reuse all 100 samples of each 10x10 cell, including masked margins.
// Fit only on encode; modulo-65536 residuals cover every possible channel value.
namespace rgb {
constexpr U W=592, H=395, N=W*H;
using Sums=std::array<int,3>;
inline std::vector<Sums> aggregate(const Pixels &pix,U w,U h) {
  check(w==W*10 && h==H*10 && pix.size()==w*h,"Unexpected RGB geometry");
  std::vector<Sums> out(N);
  for(U y=0;y<h;y+=2) {
    const auto *a=pix.data()+y*w;
    for(U i=0;i<W;i++) {
      auto &s=out[(y/10)*W+i];
      for(int j=0;j<5;j++,a+=2) {
        s[0]+=a[0]; s[1]+=a[1]+a[w]; s[2]+=a[w+1];
      }
    }
  }
  return out;
}
struct Model {
  static constexpr int Q=24;
  int slope=0, intercept=0;  // slope Q24 applied to sum, intercept Q10
  int predict(int sum) const {
    int64_t z=int64_t(slope)*sum+int64_t(intercept)*(1<<(Q-10));
    return int(std::clamp<int64_t>((z+(1<<(Q-1)))>>Q,0,14809));
  }
  void fit(const std::vector<Sums> &s,int ch,const ByteVec &shell,U off,bool midtones=false) {
    // Initial fit excludes clipped cells. Trim outliers and refit; discard
    // any FP differences by serializing the resulting integer coefficients.
    // Bright 10x10 blocks can contain clipped samples even when their average
    // is not clipped. A narrow gate immediately after a biased first fit can
    // freeze the wrong slope. The alternative uses midtones then tightens
    // the residual gate gradually. These are fit weights, NOT pixel edits.
    const int ceiling=midtones ? 14809*3/4 : 14000;
    const std::initializer_list<int> original={65536,32,2}, gradual={65536,512,64,8,2};
    for(int tol:midtones ? gradual : original) {
      double n=0,x=0,y=0,xx=0,xy=0;
      for(U i=0;i<N;i++) {
        int v=rd(shell,off+6*i+2*ch,2),u=s[i][ch];
        if(v<128 || v>=ceiling || std::abs(v-predict(u))>tol) continue;
        ++n; x+=u; y+=v; xx+=double(u)*u; xy+=double(u)*v;
      }
      if(n<256 || n*xx<=x*x) break;
      double a=std::clamp((n*xy-x*y)/(n*xx-x*x),0.,1.);
      double b=std::clamp((y-a*x)/n,-65536.,65536.);
      slope=int(std::round(a*(1<<Q))); intercept=int(std::round(b*1024));
    }
  }
};

inline void transform(ByteVec &shell,U off,U len,const std::vector<Sums> &s,Model (&model)[3],bool inverse) {
  check(s.size()==N && len==6*N && size_t(off)+len<=shell.size());
  for(int c=0;c<3;c++) {
    if(!inverse) model[c].fit(s,c,shell,off);
    for(U i=0;i<N;i++) {
      U p=off+6*i+2*c;
      int pred=model[c].predict(s[i][c]);
      U v=rd(shell,p,2)+(inverse ? pred : -pred);
      shell[p]=uint8_t(v); shell[p+1]=uint8_t(v>>8);
    }
  }
}
inline ByteVec encode(ByteVec &shell,U off,U len,std::vector<Sums> sums) {
  Model m[3];
  transform(shell,off,len,sums,m,false);
  ByteVec b;
  for(auto &v:m) { put(b,v.slope); put(b,v.intercept); }
  add(b,deflateBytes(shell));
  return b;
}
inline void undo(ByteVec &shell,U off,U len,const ByteVec &b,size_t p,const std::vector<Sums> &sums) {
  Model m[3];
  for(auto &v:m) {
    v={int(rd(b,p)),int(rd(b,p+4))}; p+=8;
    check(U(v.slope)<=(1<<24) && v.intercept>=-(1<<26) && v.intercept<=(1<<26));
  }
  transform(shell,off,len,sums,m,true);
}
} // namespace rgb
