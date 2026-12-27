#pragma once
// Canon CRX: MSB-first run and adaptive Rice syntax shared by all subbands.
// Reject rather than normalise non-canonical or truncated codes.
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace cr3bits {
using U = uint32_t;
inline void require(bool ok) {
  if(!ok) throw std::runtime_error("Invalid CRX bitstream");
}
inline U adapt(U k,U code) {
  return k + ((code>>k)>=3) + ((code>>k)>=6) - (code<((1u<<k)>>1));
}
template<class IO> struct Runs {
  U run(U& state,U remaining,U actual=0) {
    auto& io=static_cast<IO&>(*this);
    require(remaining>=2 && actual<=remaining);
    if(!io.field(1,actual!=0))return 0;
    U n=1;
    for(;;) {
      const U exponent=state<16?state/4:state<24?state/2-4:state-16;
      const U next=n+(1u<<exponent);
      if(!io.field(1,actual>=next || actual==remaining)) {
        n+=io.field(exponent,actual-n);
        if(state)--state;
        require(n<=remaining);
        return n;
      }
      if(next>remaining)return remaining;
      if(state<31)++state;
      if(next==remaining)return remaining;
      n=next;
    }
  }
};
struct Reader:Runs<Reader> {
  static constexpr bool writing=false;
  const uint8_t* data;
  size_t size,at=0;
  Reader(const uint8_t* p,size_t n):data(p),size(n){require(p && n<=96u*1024*1024);}
  size_t bits() const {return at;}
  uint64_t window() const {
    size_t i=at>>3;
    uint64_t word=0;
    if(size-i>=8)std::memcpy(&word,data+i,8);
    else std::memcpy(&word,data+i,size-i);
    return __builtin_bswap64(word)<<(at&7);
  }
  U field(U n,U=0) {
    if(!n)return 0;
    const U v=U(window()>>(64-n));
    at+=n;require(at<=8*size);
    return v;
  }
  U rice(U k,U=0) {
    require(k<=15);
    const uint64_t word=window();
    U q=std::countl_zero(word);
    require(q<=41);
    if(q==41) {
      at+=42;require(at<=8*size);
      U v=field(21);
      require((v>>k)>=41);
      return v;
    }
    at+=q+1+k;require(at<=8*size);
    return (q<<k)|(U(word>>(63-q-k))&((1u<<k)-1));
  }
};
struct Writer:Runs<Writer> {
  static constexpr bool writing=true;
  std::vector<uint8_t>& dst;
  uint64_t buffer=0;
  U pending=0,pad=0;
  const size_t maxBits;
  explicit Writer(std::vector<uint8_t>& out,size_t limit=96u*1024*1024):
    dst(out),maxBits(8*limit){dst.clear();}
  size_t bits() const {return dst.size()*8+pending-pad;}
  U field(U n,U v) {
    require(!pad && n<=56 && (uint64_t(v)>>n)==0 && bits()+n<=maxBits);
    buffer=(buffer<<n)|v;
    pending+=n;
    while(pending>=8) {
      pending-=8;
      dst.push_back(uint8_t(buffer>>pending));
    }
    return v;
  }
  U rice(U k,U v) {
    require(k<=15 && v<(1u<<21));
    U q=v>>k;
    if(q>=41){field(42,1);field(21,v);}
    else field(q+1+k,(1u<<k)|(v&((1u<<k)-1)));
    return v;
  }
  void finish() {
    if(pending) {
      pad=8-pending;
      dst.push_back(uint8_t(buffer<<pad));
      pending=0;
    }
  }
};
} // namespace cr3bits
