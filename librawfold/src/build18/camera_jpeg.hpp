#pragma once
#include "codec.hpp"
#include <queue>

// Transcode only Canon's interleaved baseline 4:2:2 profile. Neither the
// coefficient sequence (including zero runs) nor the quantizers change.
// Unsupported layouts, restart markers etc. must stay byte-for-byte opaque.
namespace camera {
inline U be(const ByteVec &b,size_t p) { return rd(b,p,1)*256+rd(b,p+1,1); }
struct Table {
  struct Code { uint16_t v=0,len=0; };
  Code code[256]{};
  std::vector<Code> lookup;
  U count[256]{};
  void read(const ByteVec &b,size_t &p,size_t end,bool decoding) {
    check(p+16<=end);
    size_t lengths=p; p+=16;
    U c=0;
    if(decoding) lookup.resize(65536);
    for(U n=1;n<=16;n++,c<<=1) for(U j=0;j<b[lengths+n-1];j++,c++) {
      check(p<end && c+1<(1u<<n));
      U v=b[p++];check(!code[v].len);
      code[v]={uint16_t(c),uint16_t(n)};
      if(decoding) std::fill_n(lookup.begin()+(c<<(16-n)),1u<<(16-n),Code{uint16_t(v),uint16_t(n)});
    }
    check(c>0);
  }
  void optimal(ByteVec &out,U id) const {
    // Reserve the all-ones code with a pseudo-symbol; flatten the histogram
    // if the unrestricted tree would exceed JPEG's 16-bit length limit.
    using Node=std::pair<U,int>;
    std::vector<int> order;
    for(int i=0;i<256;i++) if(count[i]) order.push_back(i);
    check(!order.empty());
    std::sort(order.begin(),order.end(),[&](int a,int b){
      return count[a]!=count[b]?count[a]>count[b]:a<b;
    });
    for(int shift=0;shift<=30;shift++) {
      std::priority_queue<Node,std::vector<Node>,std::greater<Node>> q;
      for(int v:order) q.push({std::max(1u,count[v]>>shift),v});
      q.push({1,256});
      int parent[514]{},next=257;
      while(q.size()>1) {
        auto a=q.top();q.pop();auto b=q.top();q.pop();
        parent[a.second]=parent[b.second]=next;
        q.push({a.first+b.first,next++});
      }
      int hist[258]{},maxlen=0;
      auto leaf=[&](int v) {
        int n=0;while(parent[v]) {++n;v=parent[v];}
        ++hist[n];maxlen=std::max(n,maxlen);
      };
      leaf(256);for(int v:order) leaf(v);
      if(maxlen>16)continue;
      --hist[maxlen];
      out.push_back(id);
      for(int i=1;i<=16;i++) { check(hist[i]<=255);out.push_back(hist[i]); }
      for(int v:order)out.push_back(v);
      return;
    }
    check(false,"Cannot fit JPEG table");
  }
};
struct Tables {
  Table tab[4];
  void read(const ByteVec &v,size_t pos,bool decoding) {
    check(be(v,pos)==0xffc4);
    size_t end=pos+2+be(v,pos+2),p=pos+4;
    check(end<=v.size());
    U mask=0;
    while(p<end) {
      U id=v[p++]; check((id&~17u)==0);
      int i=(id>>4)*2+(id&1);
      check(!(mask&(1<<i)));mask|=1<<i;
      tab[i].read(v,p,end,decoding);
    }
    check(mask==15);
  }
  ByteVec optimal() const {
    ByteVec b={255,196,0,0};
    for(int i:{0,2,1,3})tab[i].optimal(b,(i/2)*16+(i%2));
    b[2]=(b.size()-2)>>8;b[3]=b.size()-2;return b;
  }
};
struct Bits {
  const ByteVec &b;size_t p;
  U pool=0;int left=0;
  U peek() {
    while(left<16 && p<b.size()-2) {
      U c=b[p++];
      if(c==255) {check(p<b.size()-2 && b[p]==0,"JPEG restart or stuffing");p++;}
      pool=pool*256+c;left+=8;
    }
    return (left<16?pool<<(16-left):pool>>(left-16))&65535;
  }
  U take(int n) {
    if(n>left)peek();
    check(n<=left);left-=n;return (pool>>left)&((1u<<n)-1);
  }
};
struct Output {
  ByteVec &b;U pool=0;int left=0;
  void emit(U v,int n) {
    check(n<=16 && v<(1u<<n));pool=(pool<<n)|v;left+=n;
    while(left>=8) {
      left-=8;uint8_t c=pool>>left;b.push_back(c);if(c==255)b.push_back(0);
    }
  }
  void finish(int pad) {
    int n=(-left)&7;
    emit(pad<0?(1u<<n)-1:U(pad),n);
    b.push_back(255);b.push_back(217);
  }
};
struct Frame {
  enum class Geometry { Canon5D3, Aligned422 };
  const ByteVec &b;
  int width,height;
  size_t dht,dhtLen,start;
  Tables orig;
  explicit Frame(const ByteVec &v,Geometry geometry=Geometry::Canon5D3):b(v) {
    check(v.size()>170 && be(b,0)==0xffd8 && be(b,b.size()-2)==0xffd9);
    check(be(b,2)==0xffdb && be(b,4)==132 && b[6]==0 && b[71]==1);
    static constexpr uint8_t frame[]={255,192,0,17,8};
    static constexpr uint8_t components[]={3,1,33,0,2,17,1,3,17,1};
    static constexpr uint8_t sos[]={255,218,0,12,3,1,0,2,17,3,17,0,63,0};
    height=int(be(b,141));width=int(be(b,143));
    // Historical 5D3 calls must not silently accept another resolution.
    check(std::equal(std::begin(frame),std::end(frame),b.begin()+136) &&
          std::equal(std::begin(components),std::end(components),b.begin()+145) &&
          (geometry==Geometry::Canon5D3 ? width==5760 && height==3840 :
           width>0 && height>0 && !(width%16) && !(height%8) && uint64_t(width)*height<=64000000),
          "Unsupported JPEG frame");
    dht=145+sizeof(components);
    orig.read(b,dht,true);
    dhtLen=2+be(b,dht+2);
    start=dht+dhtLen+sizeof(sos);
    check(start+2<b.size() && std::equal(std::begin(sos),std::end(sos),b.begin()+dht+dhtLen));
  }
  // Callback receives blocks in MCU order: Y0,Y1,Cb,Cr, signed quantized
  // coefficients in zigzag order. DC here is still differential.
  template<bool Count,bool Inspect,class Visit>
  int walk(Tables *dest,Output *out,Visit visit) {
    Bits bits{b,start};
    const int mcus=(width/16)*(height/8);
    for(int m=0;m<mcus;m++) for(int i=0;i<4;i++) {
      int coeff[64];
      if constexpr(Inspect) std::fill_n(coeff,64,0);
      int k=0;
      while(k<64) {
        int idx=(k?2:0)+(i>=2);auto &t=orig.tab[idx];
        auto code=t.lookup[bits.peek()];check(code.len);
        bits.take(code.len);
        U symbol=code.v,run=symbol>>4,n=symbol&15;
        check(k ? (n<=10 && (n || run==0 || run==15)) : (symbol<=11));
        U v=bits.take(n);
        if constexpr(Count) ++t.count[symbol];
        if constexpr(!Count && !Inspect) {
          auto h=dest->tab[idx].code[symbol];check(h.len);
          out->emit(h.v,h.len);out->emit(v,n);
        }
        if(k && symbol==0) break;
        k+=run;check(k<64);
        if constexpr(Inspect) coeff[k]=(n && v<(1u<<(n-1))) ? int(v)+1-(1<<n) : int(v);
        k++;
      }
      if constexpr(Inspect)visit(m,i,coeff);
    }
    check(bits.p==b.size()-2 && bits.left<8);
    return int(bits.take(bits.left));
  }
  ByteVec transcode(const ByteVec &dhtBytes,int pad) {
    Tables dst; dst.read(dhtBytes,0,false);
    check(dhtBytes.size()==2+be(dhtBytes,2));
    ByteVec result; result.reserve(b.size());
    append(result,b,0,dht);add(result,dhtBytes);
    append(result,b,dht+dhtLen,start-dht-dhtLen);
    Output out{result};
    walk<false,false>(&dst,&out,nullptr);out.finish(pad);
    return result;
  }
};
inline ByteVec invert(const ByteVec &preview,const ByteVec &side) {
  check(side.size()>=5);
  ByteVec dht;append(dht,side,1,side.size()-1);
  return Frame(preview).transcode(dht,side[0]);
}
inline ByteVec optimize(const ByteVec &src,ByteVec &side) {
  Frame f(src);
  int pad=f.walk<true,false>(nullptr,nullptr,nullptr);
  ByteVec changed=f.transcode(f.orig.optimal(),-1);
  ByteVec s={uint8_t(pad)};append(s,src,f.dht,f.dhtLen);
  check(invert(changed,s)==src,"JPEG byte reconstruction failed");
  if(changed.size()+s.size()+4>=src.size()) return src;
  side=std::move(s);
  return changed;
}
} // namespace camera
