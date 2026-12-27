#pragma once
#include "rgb.hpp"

namespace fraction {
using namespace rgb;
// Estimate an integer white balance for each phase-combined channel. The
// saturation applies ONLY to prediction. Symbol 2 carries any u16 verbatim.
struct Gain {int a,b;};
struct Guess {int first,second;U context;};
constexpr U contexts=3*16;
using Counts=U[contexts][3];

template<class F>
void visit(const Pixels &pix,const Gain (&gain)[3],F fn) {
  check(pix.size()==5920*3950);
  std::vector<Sums> sums(N);
  for(U y=0;y<H*10;y++) {
    for(U x=0;x<W*10;x++) {
      int c=(x&1)+(y&1);
      int value=pix[y*5920+x]*gain[c].a+gain[c].b;
      sums[(y/10)*W+x/10][c]+=std::clamp(value,0,14809*1024);
    }
  }
  for(U i=0;i<N;i++)for(U c=0;c<3;c++) {
    int den=(c==1 ? 50 : 25)*1024;
    int q=(sums[i][c]+den/2)/den,rem=sums[i][c]-q*den;
    U ctx=16*c+std::min(15,std::abs(rem)*32/den);
    fn(3*i+c,Guess{q,q+(rem<0?-1:1),ctx});
  }
}
inline ByteVec strip(const ByteVec &shell,U off,const Pixels &pix,const std::vector<Sums> &sums,
                     bool midtones) {
  Gain g[3];ByteVec payload;
  for(int c=0;c<3;c++) {
    Model m;m.fit(sums,c,shell,off,midtones);
    int n=c==1 ? 50 : 25;
    int a=std::min(8192,(m.slope*n+8192)>>14);
    int64_t bias=0;int count=0;
    for(U i=0;i<N;i++) {
      int v=rd(shell,off+i*6+c*2,2);
      if(v>128 && v<14000 && std::abs(v-m.predict(sums[i][c]))<=2) {
        bias+=int64_t(v)*n*1024-int64_t(a)*sums[i][c];count+=n;
      }
    }
    int b=count?int(std::clamp<int64_t>(bias/count,-(1<<26),1<<26)):m.intercept;
    g[c]={a,b};put(payload,a);put(payload,b);
  }
  Counts counts{};ByteVec escapes;
  struct Rec {uint8_t context,value;};
  std::vector<Rec> records;records.reserve(N*3);
  visit(pix,g,[&](U i,Guess guess){
    int v=rd(shell,off+2*i,2);
    U symbol=v==guess.first?0:v==guess.second?1:2;
    ++counts[guess.context][symbol];
    if(symbol==2)put(escapes,v,2);
    records.push_back({uint8_t(guess.context),uint8_t(symbol)});
  });
  for(auto &row:counts){canon::allocate(row,canon::SCALE);put(payload,row[0],2);put(payload,row[1],2);}
  put(payload,escapes.size());add(payload,escapes);
  canon::RansWrite state;
  for(auto r=records.rbegin();r!=records.rend();++r) {
    auto &row=counts[r->context];U t=r->value,f=row[t],start=t?row[0]+(t==2?row[1]:0):0;
    state.shrink(f);state.x=state.x/f*4096+state.x%f+start;
  }
  add(payload,state.finish());
  return payload;
}
inline ByteVec encode(const ByteVec &shell,U off,U len,const Pixels &pix,bool search) {
  check(len==6*N && size_t(off)+len<=shell.size());
  auto sums=aggregate(pix,5920,3950);
  auto payload=strip(shell,off,pix,sums,false);
  // A healthy fit is normally much smaller than one bit per channel.
  // Retry only an expensive strip. Compare complete serialized payloads
  // (including escaped u16s); the remaining shell is identical.
  if(search && payload.size()>3*N/8) {
    auto alt=strip(shell,off,pix,sums,true);
    if(alt.size()<payload.size())payload.swap(alt);
  }
  ByteVec b,other;
  put(b,payload.size());add(b,payload);
  append(other,shell,0,off);append(other,shell,off+len,shell.size()-off-len);
  add(b,deflateBytes(other));return b;
}
inline void undo(ByteVec &shell,U off,const ByteVec &b,size_t p,size_t end,const Pixels &pix) {
  check(p+24+4*contexts+8<=end);
  Gain g[3];Counts counts{};
  for(auto &v:g) {
    v={int(rd(b,p)),int(rd(b,p+4))};p+=8;
    check(U(v.a)<=8192 && v.b>=-(1<<26) && v.b<=(1<<26));
  }
  for(auto &row:counts) {
    row[0]=rd(b,p,2);row[1]=rd(b,p+2,2);p+=4;
    check(row[0]+row[1]<=4096);row[2]=4096-row[0]-row[1];
  }
  size_t n=rd(b,p);p+=4;check(p+n+4<=end && n%2==0 && n<=N*6);
  size_t start=p+n;canon::RansRead state(b,start,end);
  visit(pix,g,[&](U i,Guess guess){
    auto &row=counts[guess.context];U rem=state.x&4095;
    U t=rem<row[0]?0:rem<row[0]+row[1]?1:2;
    state.x=(state.x>>12)*row[t]+rem-(t?row[0]+(t==2?row[1]:0):0);
    state.refill();
    int v=t?guess.second:guess.first;
    if(t==2){check(p+2<=start);v=rd(b,p,2);p+=2;}
    check(U(v)<=65535);
    shell[off+2*i]=uint8_t(v);shell[off+2*i+1]=uint8_t(v>>8);
  });
  check(p==start && state.p==start && state.x==canon::LOW);
}
} // namespace fraction
