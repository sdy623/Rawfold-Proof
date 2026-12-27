#pragma once
// Wavelet-domain CRX. Each packet restarts at a subband boundary; rANS traces
// are bounded. The optional JPEG model is not part of the legacy ID 8/9 path.
#include <type_traits>
namespace cr3 {
struct Counts {
  U ones=1,total=2;
  U probability() const {return (ones*4096+total/2)/total;}
  U observe(U b) {
    ones+=b;
    if(++total>=1024) {
      U zeros=(total-ones+1)/2;
      ones=(ones+1)/2;
      total=zeros+ones;
    }
    return b;
  }
  template<class C> U bit(C& io,U v) {return observe(io.bit(v,probability()));}
};
inline U energy(U v) {
  int n=std::max(0,bits(v)-3);
  return std::min(63u,(v>>n)+4*n);
}
inline int side(int v) {return (v>0)-(v<0);}

// The LL approximation is continuous; use a clamped gradient and condition
// on recent prediction errors. Details are centred on zero, with long quiet
// patches interspersed with high activity. Code significance, log magnitude,
// mantissa and polarity separately, adapted to local energy and direction.
template<class C,class Hint=void> void coefficients(C& io,std::vector<int32_t>& a,U w,U h,bool ll,
                                    const int32_t* guide=nullptr,Hint* hint=nullptr) {
  Counts length[64][4][22], mantissa[16][22][3], polarity[27][3][4];
  std::vector<U> last(w+2);
  for(U y=0;y<h;y++) {
    auto row=a.data()+size_t(y)*w;
    U left=0,corner=0;
    for(U x=0;x<w;x++) {
      int l=x?row[x-1]:0,t=y?(row-w)[x]:0;
      int pred=0;
      if(ll) {
        pred=x && y ? std::clamp(l+t-(row-w)[x-1],std::min(l,t),std::max(l,t)) : (x?l:t);
      }
      const U spatial=2*(left+last[x])+corner+last[x+1];
      U support=0,relative=0,strength=0;
      int direction=0;
      if(guide) {
        // The other phases are displaced by half a sample. A five-point
        // neighbourhood is more stable than a single collocated coefficient.
        U i=y*w+x,ref=std::abs(guide[i]);
        direction=side(guide[i]);
        support=4*ref;
        if(x)support+=std::abs(guide[i-1]);
        if(y)support+=std::abs(guide[i-w]);
        if(x+1<w)support+=std::abs(guide[i+1]);
        if(y+1<h)support+=std::abs(guide[i+w]);
        relative=(2*support>spatial)+(support>2*spatial)+(support>8*spatial);
        strength=(ref*12>spatial)+(ref*3>spatial)+(ref>spatial);
      }
      const U scale=energy(spatial+(support>>1));
      int err=C::kEncodes?row[x]-pred:0;
      U value=U(std::abs(err)),n=0;
      if constexpr(!std::is_void_v<Hint>)hint->sample(x,y);
      while(n<21) {
        auto& count=length[scale][relative][n];
        U v=value>=(1u<<n);
        if constexpr(std::is_void_v<Hint>)v=count.bit(io,v);
        else v=hint->length(io,count,v,scale,relative,n);
        if(!v)break;
        ++n;
      }
      U mag=0;
      if(n) {
        mag=1;
        for(U j=1;j<n;j++) {
          U b=(value>>(n-1-j))&1;
          if(j<=3)b=mantissa[scale/4][n][j-1].bit(io,b);
          else b=io.bit(b,2048);
          mag=2*mag+b;
        }
        U context=13+9*direction+3*side(l)+side(t);
        U bucket=(n>1)+(n>3);
        auto& count=polarity[context][bucket][strength];
        U negative=err<0;
        if constexpr(std::is_void_v<Hint>)negative=count.bit(io,negative);
        else negative=hint->sign(io,count,negative,context,bucket,strength);
        err=negative?-int(mag):int(mag);
      }
      if constexpr(!C::kEncodes) {
        row[x]=pred+err;
        check(row[x]>=-1048576 && row[x]<=1048576);
      }
      corner=last[x];last[x]=left=mag;
    }
  }
}
} // namespace cr3
