#pragma once
#include <cmath>
#include <queue>

// Included after codec.hpp's basic types. The fit never runs on decode.
// Camera profile: 5D III, optical black near 2048; parameters in ADC units.
namespace canon {
struct Noise {
  struct Phase { U slope=0, floor=0; }; // variance slope Q12, intercept Q4
  Phase fit[4]{};
  uint16_t sigma[4][1024]{};
  void init() {
    for (int i=0;i<4;i++) {
      auto [a,b]=fit[i];
      check(a<=128*4096 && b<=(1u<<24),"Invalid noise profile");
      for (int k=0;k<1024;k++) {
        U v=(a*std::max(k*16+8-2048,0)+b*256+2048)>>12;
        // Integer square root. No dependence on the host FP mode.
        U s=0;
        for(U t=2048;t;t>>=1) if((s+t)*(s+t)<=v) s+=t;
        sigma[i][k]=b ? std::clamp(s,4u,512u) : 0;
      }
    }
  }
  int scale(int phase,int value) const { return sigma[phase][value>>4]; }
  void estimate(const Pixels &raw,U w,U h,U iso) {
    check(w==5920 && h==3950 && raw.size()==w*h);
    for(int phase=0;phase<4;phase++) {
      // Use disjoint same-phase pairs. Median |difference| is 0.95387 sigma
      // for Gaussian noise. Reject high local contrast using separate taps.
      std::array<std::vector<int>,32> groups;
      for(U y=100+phase/2;y<h-20;y+=6) for(U x=144+phase%2;x<w-24;x+=8) {
        auto p=raw.data()+y*w+x;
        int a=p[0],b=p[2],lum=(a+b)/2;
        if(std::max(a,b)>=14500 || lum<1950 ||
           std::abs(p[-2]-p[4])+std::abs(p[-2*int(w)]-p[2*w])>std::max(96,lum/4)) continue;
        groups[std::max(0,lum-2048)/400].push_back(std::abs(a-b));
      }
      double n=0,sx=0,sy=0,sxx=0,sxy=0;
      for(int i=0;i<32;i++) {
        auto &g=groups[i];
        if(g.size()<128) continue;
        auto m=g.begin()+g.size()/2;
        std::nth_element(g.begin(),m,g.end());
        double x=i*400+200,y=std::pow(*m/0.95387255,2);
        // Cap the influence of very large shadow buckets.
        double weight=std::min<size_t>(4096,g.size());
        n+=weight;sx+=weight*x;sy+=weight*y;sxx+=weight*x*x;sxy+=weight*x*y;
      }
      if(n<512 || n*sxx<=sx*sx) continue; // fall back to fixed thresholds
      double a=std::clamp((n*sxy-sx*sy)/(n*sxx-sx*sx),0.,128.);
      double b=std::max(16.,(sy-a*sx)/n);
      if(iso>0 && iso<=102400) {
        double gain=iso/100.;
        a=0.8*a+0.2*std::min(128.,0.23*gain);
        b=0.8*b+0.2*(64.+0.6*gain*gain);
      }
      fit[phase]={U(std::round(a*4096)),U(std::round(std::min(b,1048576.)*16))};
    }
    init();
  }
};

// Exact marginal allocation for a fixed table cost. Ties break by index.
template<size_t S>
inline void allocate(U (&row)[S], U budget) {
  struct Entry {
    double gain; U i;
    bool operator<(const Entry &e) const { return gain!=e.gain ? gain<e.gain : i>e.i; }
  };
  U counts[S]; std::copy_n(row,S,counts);
  std::priority_queue<Entry> q;
  auto push=[&](U i){q.push({counts[i]*std::log1p(1./row[i]),i});};
  for(U i=0;i<S;i++) if(counts[i]) {
    check(budget>0); --budget; row[i]=1; push(i);
  }
  if(q.empty()) {row[0]=budget;return;}
  while(budget--) {
    U i=q.top().i; q.pop(); ++row[i]; push(i);
  }
}
} // namespace canon
