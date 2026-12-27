#pragma once
// Canon CRX wavelet detail bands. Coefficients here are signed integers as
// recorded, before inverse quantization, synthesis, clipping or CFA conversion.
#include "cr3_bits.hpp"

namespace cr3detail {
using U = uint32_t;

// One plane of a horizontal tile strip; w,h are in/out. At an interior right
// edge the next scale needs one more high-pass sample, and its low-pass support
// spans an odd number of samples until the final split.
inline bool dimensions(U& w,U& h,U levels,U band,bool hasLeft,bool hasRight) {
  if(!w || !h || w>16384 || h>16384 || levels>3 || band>3*levels)return false;
  for(U level=levels;level;--level) {
    const U highW=w/2+hasRight+hasLeft, highH=h/2;
    w=hasRight ? w/2+1 : (w+1)/2;
    h=(h+1)/2;
    const U first=3*level-2;
    if(band>=first) {
      if(band!=first+1)w=highW;
      else if(hasRight && level>1)w|=1;
      if(band!=first)h=highH;
      break;
    }
  }
  return w && h;
}

inline bool validSize(U w,U h) {
  return w && h && w<=16384 && h<=16384 && w*h<=16u*1024*1024;
}

// The caller supplies a full raster, zero-initialized when reading. Long
// runs can then skip their zeros rather than writing each one again.
template<class IO,class Coeff>
inline void transfer(IO& io,Coeff& coeff,U width,U height) {
  cr3bits::require(validSize(width,height) && coeff.size()==size_t(width)*height);
  U k=0,state=0;
  std::vector<uint8_t> history(width);
  for(U y=0;y<height;++y) {
    auto row=coeff.data()+size_t(y)*width;
    const int32_t* up=y ? row-width : nullptr;
    for(U x=0;x<width;) {
      const bool sparse=x+1<width && (!x || !row[x-1]) && (!up || (!up[x] && !up[x+1]));
      if(sparse) {
        U zeros=0;
        if constexpr(IO::writing)
          while(x+zeros<width && !row[x+zeros])++zeros;
        zeros=io.run(state,width-x,zeros);
        // A run resets the column histories, not the active Rice parameter.
        std::fill_n(history.data()+x,zeros,0);
        x+=zeros;
        if(x==width)break;
      }
      // The first value after a run (even of length zero) excludes zero.
      U code=0;
      if constexpr(IO::writing) {
        const U zig=(U(row[x])<<1) ^ (0u-U(row[x]<0));
        code=io.rice(k,zig-U(sparse));
      } else {
        code=io.rice(k);
        const U zig=code+U(sparse);
        row[x]=(zig&1) ? -int32_t((zig+1)/2) : int32_t(zig/2);
      }
      k=cr3bits::adapt(k,code);
      if(up && x+1<width && history[x+1]>k+1)++k;
      k=std::min(k,15u);
      history[x++]=uint8_t(k);
    }
  }
}

} // namespace cr3detail
