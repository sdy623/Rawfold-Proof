#pragma once
#include "cr3_bits.hpp"
#include <cstdlib>

namespace cr3bits {
// Progressive CRX, without rounding. Predict *signed* samples; do not perform
// black-level correction, clipping, dequantisation or colour conversion.
// Inverse syntax uses reconstructed samples, not a saved residual stream.
template<class IO> void progressive(IO& io,U w,U h,std::vector<int32_t>& a) {
  require(w>=2 && h && uint64_t(w)*h<=12500000);
  if constexpr(IO::writing)require(a.size()==size_t(w)*h);
  else a.resize(size_t(w)*h);
  U state=0,k=0;
  int prevStart=0;
  for(U y=0;y<h;y++) {
    auto row=a.data()+size_t(y)*w;
    auto up=y?row-w:nullptr;
    int left=y?up[0]:0;
    const int start=left;
    for(U x=0;x<w;x++) {
      int pred=left;
      bool flat=x+1<w && (y?left==up[x] && left==up[x+1]:left==0);
      if(flat) {
        U n=0;
        if constexpr(IO::writing)while(n<w-x && row[x+n]==left)++n;
        n=io.run(state,w-x,n);
        if constexpr(!IO::writing)std::fill_n(row+x,n,left);
        x+=n;
        if(x==w)break;
        pred=y?up[x]:0;
      } else if(y) {
        int top=up[x],corner=x?up[x-1]:prevStart;
        pred=std::clamp(left+top-corner,std::min(left,top),std::max(left,top));
      }
      U v=0;
      if constexpr(IO::writing) {
        int delta=row[x]-pred;
        v=(U(delta)<<1)^U(-(delta<0));
      }
      v=io.rice(k,v);
      left=pred+(int(v>>1)^-int(v&1));
      require(left>=-1048576 && left<1048576);
      if constexpr(!IO::writing)row[x]=left;
      U scale=y && x+1<w?(v>>1)+std::abs(up[x+1]-up[x]):v;
      k=std::min(15u,adapt(k,scale));
    }
    prevStart=start;
  }
}
} // namespace cr3bits
