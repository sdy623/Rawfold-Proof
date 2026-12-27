#pragma once
#include "camera_jpeg.hpp"
#include "neural.hpp"

// SOF2 using non-overlapping spectral selection, without successive approximation.
// Every scan is complete (Al=Ah=0). No resampling or requantization.
// 4:2:2 MCU order already matches raster order within each component here.
namespace spectral {
using namespace camera;
using Block=std::array<int16_t,64>;
struct Dct {
  std::vector<Block> component[3];
  Dct(){for(int i=0;i<3;i++)component[i].resize(360*480*(i?1:2));}
  Block &block(int m,int i) {
    return i<2?component[0][2*m+i]:component[i-1][m];
  }
};
struct Scan {int c,lo,hi;};
inline std::vector<Scan> script() {
  std::vector<Scan> s{{0,0,0},{1,0,0},{2,0,0}};
  for(int c=0;c<3;c++){
    int first=1;
    for(int last:{2,5,9,14,20,35,63}) {
      if(c && (last==9 || last==20 || last==35))continue;
      s.push_back({c,first,last});first=last+1;
    }
  }
  return s;
}
inline int extend(U v,U n){return (n && v<(1u<<(n-1)))?int(v)+1-(1<<n):int(v);}
inline U magnitude(int v,int n){return U(v-(v<0))&((1u<<n)-1);}
inline void emit(Output &out,const Table &t,U symbol,U v=0,U n=0) {
  auto h=t.code[symbol];check(h.len);out.emit(h.v,h.len);out.emit(v,n);
}
template<class F>
inline void events(const std::vector<Block> &blocks,int lo,int hi,F send) {
  U pending=0;
  auto eob=[&]{
    if(!pending)return;
    int n=bits(pending)-1;
    send(n<<4,pending-(1u<<n),n);
    pending=0;
  };
  for(auto &a:blocks) {
    if(!lo) {
      int n=bits(std::abs(a[0]));send(n,magnitude(a[0],n),n);continue;
    }
    int zeros=0;
    for(int i=lo;i<=hi;i++) {
      if(!a[i]){zeros++;continue;}
      eob();
      while(zeros>=16){send(240,0,0);zeros-=16;}
      int n=bits(std::abs(a[i]));
      send(zeros*16+n,magnitude(a[i],n),n);zeros=0;
    }
    if(zeros && ++pending==32767)eob();
  }
  eob();
}
inline void encodeScan(ByteVec &b,const Dct &d,Scan scan) {
  auto [c,lo,hi]=scan;
  Table t;
  events(d.component[c],lo,hi,[&](int symbol,U,U){++t.count[symbol];});
  size_t p=b.size();
  add(b,{255,196,0,0});
  t.optimal(b,lo?16:0);
  b[p+2]=(b.size()-p-2)>>8;b[p+3]=b.size()-p-2;
  size_t q=p+5;t.read(b,q,b.size(),false);
  add(b,{255,218,0,8,1,uint8_t(c+1),0,uint8_t(lo),uint8_t(hi),0});
  Output out{b};
  events(d.component[c],lo,hi,[&](U symbol,U v,U n){emit(out,t,symbol,v,n);});
  out.finish(-1);b.resize(b.size()-2);
}
inline void decodeScan(const ByteVec &b,size_t &p,Dct &d,Scan scan) {
  auto [c,lo,hi]=scan;
  check(be(b,p)==0xffc4 && rd(b,p+4,1)==(lo?16:0));
  size_t end=p+2+be(b,p+2);check(end+10<b.size());
  Table t;p+=5;t.read(b,p,end,true);
  ByteVec sos={255,218,0,8,1,uint8_t(c+1),0,uint8_t(lo),uint8_t(hi),0};
  check(p==end && std::equal(sos.begin(),sos.end(),b.begin()+p));
  p+=10;size_t start=p;
  while(p+1<b.size()){
    if(b[p]!=255)++p;
    else if(b[p+1]==0)p+=2;
    else break;
  }
  check(p+1<b.size() && p>start);
  ByteVec v;append(v,b,start,p+2-start);
  Bits input{v,0};
  auto get=[&]{
    auto code=t.lookup[input.peek()];check(code.len);input.take(code.len);return code.v;
  };
  U pending=0;
  for(auto &a:d.component[c]){
    if(!lo) {
      U n=get();check(n<=11);a[0]=int16_t(extend(input.take(n),n));continue;
    }
    if(pending){--pending;continue;}
    int k=lo;
    while(k<=hi) {
      int s=get(),run=s>>4,n=s&15;
      if(!n && run!=15) {
        pending=(1u<<run)+input.take(run)-1;
        break;
      }
      k+=run;check(k<=hi && n<=10);
      a[k++]=int16_t(extend(input.take(n),n));
    }
  }
  check(!pending && input.p+2==v.size() && input.left<8);
  int pad=input.left;check(input.take(pad)==(1u<<pad)-1);
}
inline ByteVec rebuild(const Dct &d,const ByteVec &header,const ByteVec &side) {
  check(side.size()>=5 && be(side,3)+3==side.size());
  Tables dest;dest.read(side,1,false);
  ByteVec b;append(b,header,0,155);b[137]=192;
  append(b,side,1,side.size()-1);
  add(b,{255,218,0,12,3,1,0,2,17,3,17,0,63,0});
  Output out{b};
  for(int m=0;m<360*480;m++)for(int i=0;i<4;i++){
    auto &a=i<2?d.component[0][2*m+i]:d.component[i-1][m];
    auto &dc=dest.tab[i>=2],&ac=dest.tab[2+(i>=2)];
    int n=bits(std::abs(a[0]));
    emit(out,dc,n,magnitude(a[0],n),n);
    int zeros=0;
    for(int k=1;k<64;k++) {
      if(!a[k]){zeros++;continue;}
      while(zeros>=16){emit(out,ac,240);zeros-=16;}
      n=bits(std::abs(a[k]));
      emit(out,ac,zeros*16+n,magnitude(a[k],n),n);zeros=0;
    }
    if(zeros)emit(out,ac,0);
  }
  out.finish(side[0]);return b;
}
inline ByteVec invert(const ByteVec &b,const ByteVec &side,bool adaptive=false) {
  check(be(b,136)==0xffc2 && be(b,b.size()-2)==0xffd9);
  Dct d;size_t p=155;
  if(adaptive) {
    for(int c=0;c<3;c++)decodeScan(b,p,d,{c,0,0});
    for(int c=0;c<3;c++) {
      int steps=0;
      for(int lo=1;lo<64;) {
        check(++steps<=12);
        int hi=rd(b,p+2+be(b,p+2)+8,1);
        check(hi>=lo && hi<64);
        decodeScan(b,p,d,{c,lo,hi});lo=hi+1;
      }
    }
  } else for(auto scan:script())decodeScan(b,p,d,scan);
  check(p+2==b.size());return rebuild(d,b,side);
}
// Edge costs are actual bytes including scan headers, byte stuffing, new
// tables, and alignment. No cross-scan state: shortest path is exact on
// this grid, including the option to encode the entire AC range together.
inline ByteVec bestAC(const Dct &d) {
  constexpr int cuts[]={0,1,2,3,5,9,14,20,27,35,48,63};
  constexpr int n=std::size(cuts);
  ByteVec edges[3][n][n],result;
  std::vector<Scan> jobs;
  for(int span=n-1;span>0;span--)for(int i=0;i+span<n;i++)
    for(int c=0;c<3;c++)jobs.push_back({c,i,i+span});
  std::atomic<size_t> next{0};
  neural::parallel([&](U){
    for(size_t k=next++;k<jobs.size();k=next++) {
      auto [c,i,j]=jobs[k];
      encodeScan(edges[c][i][j],d,{c,cuts[i]+1,cuts[j]});
    }
  });
  for(auto &component:edges) {
    std::array<ByteVec,n> best;
    for(int j=1;j<n;j++)for(int i=0;i<j;i++) {
      auto &candidate=component[i][j];
      if(best[j].empty() || best[i].size()+candidate.size()<best[j].size()) {
        best[j]=best[i];add(best[j],candidate);
      }
    }
    add(result,best.back());
  }
  return result;
}
inline ByteVec optimize(const ByteVec &src,ByteVec &side,bool adaptive=false) {
  Frame f(src);
  ByteVec b;append(b,src,0,155);b[137]=194;
  ByteVec s;
  {
    Dct d;
    int pad=f.walk<false,true>(nullptr,nullptr,[&](int m,int i,int *v){
      std::copy_n(v,64,d.block(m,i).begin());
    });
    s.push_back(pad);append(s,src,f.dht,f.dhtLen);
    if(adaptive) {
      for(int c=0;c<3;c++)encodeScan(b,d,{c,0,0});
      add(b,bestAC(d));
    } else for(auto scan:script())encodeScan(b,d,scan);
    add(b,{255,217});
  }
  check(invert(b,s,adaptive)==src,"Spectral JPEG did not reconstruct");
  if(adaptive) {
    ByteVec alternate;auto baseline=camera::optimize(src,alternate);
    if(baseline.size()+alternate.size()<=b.size()+s.size()) {
      side=std::move(alternate);return baseline;
    }
  }
  if(b.size()+s.size()+4>=src.size())return src;
  side=std::move(s);
  return b;
}
} // namespace spectral
