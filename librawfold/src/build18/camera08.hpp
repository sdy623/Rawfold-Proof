#pragma once
// Reversible sensor transforms for specific, validated layouts. Never decode
// to RGB. Unsuitable strips stay eligible for the byte-preserving fallback.
namespace camera08 {
using namespace canon;
enum : U { SONY16=1, ARW2, NIKON16, NEF14, XT16, XT_RICE };
inline const char* label(U fmt) {
  switch(fmt) {
    case 7:return "CR3-CRX-rANS";
    case 8:return "CR3-wavelet-rANS";
    case 9:return "CR3-guided-rANS";
    case 10:return "CR3-JPEG-wavelet";
    case 11:return "CR3-JPEG-phase";
    case 23:return "CR3-CRX-NN";
    case 24:return "CR3-JPEG-NN";
    case SONY16+16:return "ARW-Bayer-NN";
    case NIKON16+16:return "NEF-Bayer-NN";
    case NEF14+16:return "NEF-Huffman-NN";
    case XT16+16:return "RAF-XTrans-NN";
    case XT_RICE+48:return "RAF-IS-cal";
    case XT_RICE+16:return "RAF-IS-NN";
    case SONY16:return "ARW-Bayer";
    case ARW2:return "ARW2-block";
    case NIKON16:return "NEF-Bayer";
    case NEF14:return "NEF-Huffman";
    case XT16:return "RAF-XTrans";
    case XT_RICE:return "RAF-Rice";
    default:return "unknown";
  }
}
struct Strip {
  U fmt=0,pos=0,len=0,w=0,h=0,big=0;
  U pixels() const {return w*h;}
  void validate() const {
    check(w>=128 && h>=96 && w<=16000 && h<=12000 && uint64_t(w)*h<=50000000
      && !(w&1) && big<=1 && pos>0 && len>0 && len<=MAXSIZE,"Unrecognized raw layout");
    switch(fmt) {
      case SONY16:case NIKON16:case XT16:check(len==2*pixels());break;
      case ARW2:check(!(w%32) && pixels()==len);break;
      case NEF14:check(len>=pixels()/4 && len<=2*pixels());break;
      case XT_RICE:check(len>=pixels()/8 && len<=2*pixels());break;
      default:check(false);
    }
  }
};
inline U be(const ByteVec& b,size_t p,U n){
  U v=rd(b,p,n);return n==4?__builtin_bswap32(v):__builtin_bswap16(v);
}
inline Strip strip(const ByteVec &b,const std::string &ext) {
  check(ext=="NEF" || ext=="ARW" || ext=="RAF");
  bool xt=ext=="RAF";
  size_t origin=xt?be(b,100,4):0;
  bool big=rd(b,origin,2)==0x4d4d;
  auto get=[&](size_t p,U n=4){return big?be(b,p+origin,n):rd(b,p+origin,n);};
  check(get(2,2)==42);
  auto tag=[&](U dir,U key) -> size_t {
    U count=get(dir,2);check(count<=1024);
    for(size_t i=0;i<count;i++){
      size_t p=size_t(dir)+2+i*12;if(get(p,2)==key)return p;
    }
    return 0;
  };
  auto at=[&](size_t p,U i=0u){
    check(p!=0);
    U type=get(p+2,2),count=get(p+4);
    check((type==3||type==4||type==13) && count<=16384 && i<count);
    U size=type==3?2:4;
    return get((size*count<=4?p+8:get(p+8))+i*size,size);
  };
  U root=get(4);size_t branches=tag(root,xt?0xf000:330);
  U n=branches?get(branches+4):0;check(n>=1 && n<=32);
  for(U j=0;j<n;j++){
    U d=at(branches,j);
    auto scalar=[&](U k){auto p=tag(d,k);check(p && get(p+4)==1);return at(p);};
    if(!tag(d,xt?0xf007:273) || !tag(d,xt?0xf003:258))continue;
    if(get(tag(d,xt?0xf003:258)+4)!=1 || scalar(xt?0xf003:258)!=14)continue;
    Strip s;s.w=scalar(xt?0xf001:256);s.h=scalar(xt?0xf002:257);s.big=big;
    size_t offsets=tag(d,xt?0xf007:273),lengths=tag(d,xt?0xf008:279);
    check(offsets && lengths);
    U strips=get(offsets+4);check(strips>0 && strips<=16384 && get(lengths+4)==strips);
    check(origin+at(offsets)<=b.size());s.pos=U(origin+at(offsets));
    for(U i=0;i<strips;i++) {
      U len=at(lengths,i);
      check(origin+at(offsets,i)==size_t(s.pos)+s.len && size_t(s.pos)+s.len+len<=b.size());
      s.len+=len;
    }
    U compression=scalar(xt?0xf009:259);
    if(xt) s.fmt=(compression==136||compression==142) && uint64_t(s.w)*s.h*2==s.len?XT16:
                 compression==142 && be(b,s.pos,4)==0x49530110?XT_RICE:0;
    else if(ext=="NEF")s.fmt=compression==1?NIKON16:compression==34713?NEF14:0;
    else s.fmt=compression==1?SONY16:compression==32767?ARW2:0;
    s.validate();return s;
  }
  throw std::runtime_error("No supported sensor strip");
}

struct Stream {
  Model m{};
  std::vector<Record> seq;
  void emit(U ctx,U v) {
    U low,t=split(v,low);check(t<NS && ctx<NC);
    m.f[ctx][t]++;seq.push_back({uint16_t(low),uint8_t(ctx),uint8_t(t)});
  }
  ByteVec finish() {
    for(auto &row:m.f)allocate(row,SCALE);
    m.build();
    RansWrite coder;
    for(auto i=seq.rbegin();i!=seq.rend();++i)coder.push(*i,m);
    ByteVec out;
    for(auto &row:m.f)for(U n:row)put(out,n,2);
    add(out,coder.finish());return out;
  }
};
struct Input {
  Model m{};
  RansRead r;
  Input(const ByteVec&b,size_t p,size_t end):r(b,p+NC*NS*2,end) {
    for(auto &row:m.f)for(auto &v:row){v=rd(b,p,2);p+=2;}
    m.build();
  }
  U get(U ctx) {check(ctx<NC);return r.pop(ctx,m);}
  void finish(){check(r.x==LOW && r.p==r.minp);}
};
inline U zig(int x){return x<0?-2*x-1:2*x;}
inline int unzig(U v){return (v&1)?-1-int(v>>1):int(v>>1);}
inline U context(int grad){return std::min<int>(13,bits(grad));}

// Embedded NEF compression 34713: 14-bit lossless difference categories.
// Each parity has a predictor origin; transmit four translations, not a
// camera-specific calibration table. Preserve the unconsumed final bits.
struct Categories {
  struct Node {U value=0,n=0;};
  std::array<Node,15> enc{};
  std::array<Node,256> dec{};
  Categories(){
    constexpr U byLength[]={0,1,4,2,2,3,1,2};
    constexpr U alphabet[]={7,6,8,5,9,4,10,3,11,12,2,0,1,13,14};
    U c=0,i=0;
    for(U n=1;n<=8;n++,c*=2)for(U t=0;t<byLength[n-1];t++,c++){
      U k=alphabet[i++];enc[k]={c,n};
      for(U z=c<<(8-n);z<((c+1)<<(8-n));z++)dec[z]={k,n};
    }
  }
};
inline const Categories nefCodes;
inline Pixels unpackNef(const ByteVec&b,const Strip&s,ByteVec&extra){
  Pixels a(s.pixels());int start[4]{},lo[4]{},hi[4]{};
  uint64_t pool=0;U left=0;size_t i=s.pos,end=i+s.len;
  for(U y=0;y<s.h;y++){
    int cur[2]{};
    for(U x=0;x<s.w;x++){
      while(left<8 && i<end){pool=pool*256+b[i++];left+=8;}
      check(left);
      auto code=nefCodes.dec[uint8_t((pool<<8)>>left)];check(code.n && code.n<=left);
      left-=code.n;U k=code.value;
      while(left<k){check(i<end);pool=pool*256+b[i++];left+=8;}
      left-=k;int diff=int((pool>>left)&((1u<<k)-1));
      if(k && diff<(1<<(k-1)))diff+=1-(1<<k);
      U g=2*(y&1)+(x&1);
      if(x<2)cur[x]=start[g]+=diff;
      else cur[x&1]+=diff;
      int value=cur[x&1];
      lo[g]=std::min(lo[g],value);hi[g]=std::max(hi[g],value);
      check(hi[g]-lo[g]<16384,"NEF code range");
      a[y*s.w+x]=Pixel(value);
    }
  }
  for(int x:lo)put(extra,-x,2);
  for(U y=0;y<s.h;y++)for(U x=0;x<s.w;x++)a[y*s.w+x]-=lo[2*(y&1)+(x&1)];
  put(extra,left,1);put(extra,U(pool)&((1u<<left)-1),1);
  check(end-i<65536);append(extra,b,i,end-i);
  return a;
}
inline ByteVec repackNef(const Strip&s,const Pixels&a,const ByteVec&extra){
  check(extra.size()>=10 && extra[8]<8 && extra[9]<(1u<<extra[8]));
  ByteVec out;out.reserve(s.len);
  U pool=0,left=0;
  for(U y=0;y<s.h;y++)for(U x=0;x<s.w;x++){
    U i=s.w*y+x;
    int pred=x>=2?a[i-2]:y>=2?a[i-2*s.w]:rd(extra,2*(2*y+x),2);
    int d=int(a[i])-pred;U k=bits(std::abs(d));check(k<15);
    auto code=nefCodes.enc[k];
    pool=(pool<<(code.n+k))|(code.value<<k)|(U(d-(d<0))&((1u<<k)-1));
    left+=code.n+k;
    while(left>=8){left-=8;out.push_back(uint8_t(pool>>left));}
  }
  check((left+extra[8])%8==0);
  if(left)out.push_back(uint8_t((pool<<extra[8])|extra[9]));
  append(out,extra,10,extra.size()-10);check(out.size()==s.len);
  return out;
}

// Sony's 16-byte groups store extrema + positions and 14 quantized offsets.
// Predict *the existing quantization indices* in their own step domain.
// Neither a camera tone curve nor lossy dequantization is used for restore.
template<bool decode> void sony(ByteVec&b,U start,U w,U rows,Stream*out,Input*in){
  std::vector<int> above(2*w);
  for(U y=0;y<rows;y++){
    int prev[2]{};
    for(U x=0;x<w;x+=16){
      U pos=start+y*w+x,base=(x&~31u)+((x/16)&1),side=base&1;
      U mx=0,mn=0,indices=0;
      if(!decode) {
        U header=rd(b,pos);mx=header&2047;mn=(header>>11)&2047;indices=(header>>22)&255;
      }
      int *up=above.data()+(y%2)*w+base;
      int lower=up[0],upper=up[0];
      for(U z=2;z<32;z+=2){lower=std::min(lower,up[z]);upper=std::max(upper,up[z]);}
      auto symbol=[&](U ctx,U actual){if constexpr(decode)return in->get(ctx);else{out->emit(ctx,actual);return actual;}};
      int p=(lower*3+prev[side]+2)/4;
      mn=p+unzig(symbol(0,zig(int(mn)-p)));
      p=mn+upper-lower;
      mx=p+unzig(symbol(1,zig(int(mx)-p)));
      indices=symbol(2,indices);
      check(mx>=mn && mx<=2047 && indices<256 && (indices&15)!=(indices>>4));
      U shift=std::min(4,std::max(0,bits(mx-mn)-7));
      if(decode){
        U first=mx|(mn<<11)|(indices<<22);
        for(U j=0;j<4;j++)b[pos+j]=uint8_t(first>>(8*j));
      }
      U bit=30;int last=prev[side],lastUp=last;
      for(U j=0;j<16;j++){
        int north=up[j*2],v;
        if(j==(indices&15))v=mx;
        else if(j==(indices>>4))v=mn;
        else {
          int pred=std::clamp(last+north-lastUp,std::min(last,north),std::max(last,north));
          int q=std::clamp((pred-int(mn)+int((1u<<shift)/2))>>shift,0,127);
          U at=pos+bit/8,n=bit%8;
          int raw=decode?0:((b[at]|(U(n>1?b[at+1]:0)<<8))>>n)&127;
          U ctx=3+std::min(10,bits((std::abs(last-lastUp)+std::abs(north-lastUp))>>shift));
          int z=q+unzig(symbol(ctx,zig(raw-q)));check(U(z)<128);
          if(decode){b[at]|=uint8_t(z<<n);if(n>1)b[at+1]=uint8_t(z>>(8-n));}
          v=mn+(z<<shift);bit+=7;
        }
        lastUp=north;up[j*2]=last=v;
      }
      prev[side]=last;
    }
  }
}

// 36 independent X-Trans phase fits. Learn from causal taps in the camera
// lattice (including optical black), then transmit Q10 coefficients. No
// dependence on a hard-coded crop, white balance or external model.
struct Phase {
  static constexpr int K=20;
  int delta[K],weight[36][K]{};
  explicit Phase(int w):delta{-1,-2,-3,-4,-6,-w+2,-w+1,-w,-w-1,-w-2,-2*w+2,-2*w+1,
                     -2*w,-2*w-1,-2*w-2,-3*w+1,-3*w,-3*w-1,-4*w,-6*w}{}
  void train(const Pixel*a,U w,U h) {
    struct Fit {double m[K][K+1]{};};
    std::vector<Fit> stat(36);
    for(U y=6;y<h;y++)for(U x=6+(y*11%17);x+2<w;x+=17){
      const Pixel *p=a+y*w+x;auto &m=stat[y%6*6+x%6].m;
      double f[K+1];
      for(int i=0;i<K;i++)f[i]=int(p[delta[i]])-8192;
      f[K]=int(*p)-8192;
      for(int i=0;i<K;i++)for(int j=0;j<=K;j++)m[i][j]+=f[i]*f[j];
    }
    for(int c=0;c<36;c++){
      auto &m=stat[c].m;
      for(int i=0;i<K;i++)m[i][i]+=100000;
      for(int i=0;i<K;i++){
        double norm=1/m[i][i];
        for(int j=i;j<=K;j++)m[i][j]*=norm;
        for(int j=0;j<K;j++)if(j!=i){
          double z=m[j][i];for(int k=i;k<=K;k++)m[j][k]-=z*m[i][k];
        }
      }
      for(int i=0;i<K;i++)weight[c][i]=std::clamp(int(std::round(m[i][K]*1024)),-2048,2048);
    }
  }
  template<bool decode> void code(Pixel*a,U w,U h,Stream *out,Input *in)const{
    std::vector<U> err(w,500);
    for(U y=0;y<h;y++){
      U left=500;
      for(U x=0;x<w;x++,a++){
        int predict=x>=6?int(a[-6]):y>=6?int(a[-6*int(w)]):8192;
        if(y>=6 && x>=6 && x+2<w) {
          const int *wt=weight[y%6*6+x%6];int sum=0;
          for(int k=0;k<K;k++)sum+=wt[k]*(int(a[delta[k]])-8192);
          predict=std::clamp(8192+sum/1024,0,16383);
        }
        U ctx=context((err[x]+left+1)/2);
        if constexpr(decode){
          int v=predict+unzig(in->get(ctx));check(U(v)<16384);*a=Pixel(v);
        }else out->emit(ctx,zig(*a-predict));
        U e=std::abs(*a-predict);left=(left+e*3)/4;err[x]=(err[x]+3*e)/4;
      }
    }
  }
};

template<bool decode> ByteVec planeBands(const Strip&s,Pixels&a,ByteVec&bytes,const ByteVec&src,size_t pos=0){
  std::array<size_t,9> start{};std::array<ByteVec,8> data;
  if constexpr(decode) {
    for(U i=0;i<8;i++){
      U n=rd(src,pos);pos+=4;start[i]=pos;
      check(n>=NC*NS*2+4 && pos+n<=src.size());
      pos+=n;
    }
    check(pos==src.size());start[8]=pos+4;
  }
  std::future<void> jobs[8];
  for(U i=0;i<8;i++)jobs[i]=std::async(std::launch::async,[&,i]{
    U y=i*s.h/8,h=(i+1)*s.h/8-y;
    U offset=y*s.w;
    Phase phase(s.w);
    if constexpr(decode){
      size_t p=start[i],end=start[i+1]-4;
      if(s.fmt==XT16)for(auto&row:phase.weight)for(int &v:row){v=int(rd(src,p,2))-2048;check(v<=2048);p+=2;}
      check(p+NC*NS*2+4<=end);
      Input in(src,p,end);
      if(s.fmt==XT16)phase.code<true>(a.data()+offset,s.w,h,nullptr,&in);
      else sony<true>(bytes,offset,s.w,h,nullptr,&in);
      in.finish();
    } else {
      Stream out;out.seq.reserve(size_t(h)*s.w*9/8);
      if(s.fmt==XT16){
        phase.train(a.data()+offset,s.w,h);
        for(auto&row:phase.weight)for(int v:row)put(data[i],v+2048,2);
        phase.code<false>(a.data()+offset,s.w,h,&out,nullptr);
      }else sony<false>(bytes,offset,s.w,h,&out,nullptr);
      add(data[i],out.finish());
    }
  });
  for(auto &j:jobs)j.get();
  ByteVec encoded;
  if constexpr(!decode)for(auto&d:data){put(encoded,U(d.size()));add(encoded,d);}
  return encoded;
}
#include "fuji08.hpp"
inline ByteVec compressSensor(const Strip&s,const ByteVec&b,ByteVec &extra) {
  Pixels a;ByteVec words;
  if(s.fmt==ARW2)append(words,b,s.pos,s.len);
  else if(s.fmt==NEF14)a=unpackNef(b,s,extra);
  else if(s.fmt==XT_RICE)return is14::convert<false>(s,b,s.pos);
  else{
    a.resize(s.pixels());
    for(U i=0;i<s.pixels();i++){
      U v=rd(b,s.pos+2*i,2);if(s.big)v=__builtin_bswap16(v);
      check(v<16384);a[i]=Pixel(v);
    }
  }
  if(s.fmt==XT16 || s.fmt==ARW2)return planeBands<false>(s,a,words,b);
  return canon::encode(a,s.w,s.h,nullptr,true);
}
inline ByteVec expandSensor(const Strip&s,const ByteVec&b,size_t at,const ByteVec&extra) {
  Pixels a;ByteVec words;
  if(s.fmt==XT16 || s.fmt==ARW2){
    if(s.fmt==XT16)a.resize(s.pixels());
    else words.resize(s.len);
    planeBands<true>(s,a,words,b,at);
    if(s.fmt==ARW2)return words;
  }else{
    if(s.fmt==XT_RICE)return is14::convert<true>(s,b,at);
    a=canon::decode(b,at,b.size(),s.w,s.h);
    if(s.fmt==NEF14)return repackNef(s,a,extra);
  }
  words.reserve(s.len);
  for(U v:a)put(words,s.big?__builtin_bswap16(v):v,2);
  return words;
}
#include "sensornet08.hpp"
// Sensor packets only operate on the non-preview bytes. Each contains all
// strip geometry and the remainder of TIFF/RAF, including trailing padding.
inline ByteVec compress(const ByteVec &b,const std::string &ext,U offset,U prefix,bool strong,bool longFuji) {
  Strip s=strip(b,ext);
  check(size_t(offset)+prefix<=s.pos);
  ByteVec shell,extra,result;
  append(shell,b,0,offset);append(shell,b,offset+prefix,s.pos-offset-prefix);
  append(shell,b,s.pos+s.len,b.size()-s.pos-s.len);
  auto zip=deflateBytes(shell);
  auto payload=compressSensor(s,b,extra);
  if(strong && s.fmt!=ARW2 && s.h>=144 && s.h%2==0) {
    try{
      ByteVec aux;
      const bool deep=longFuji && s.fmt==XT_RICE;
      auto nn=sensorNet::encode(s,b,aux,deep);
      if(nn.size()+aux.size()<payload.size()+extra.size()){
        payload.swap(nn);extra.swap(aux);s.fmt+=deep?48:16;
      }
    }catch(const std::runtime_error&err){
    }
  }
  for(U v:{s.fmt,s.pos,s.len,s.w,s.h,s.big,U(zip.size()),U(extra.size())})put(result,v);
  add(result,zip);add(result,extra);add(result,payload);
  return result;
}
inline ByteVec expand(const ByteVec&b,U prefix,U offset,U original){
  size_t p=prefix;
  auto next=[&](){p+=4;return rd(b,p-4);};
  Strip s{next(),next(),next(),next(),next(),next()};
  bool deep=s.fmt==XT_RICE+48;
  if(deep)s.fmt-=32;
  bool nn=(s.fmt&16)!=0;s.fmt&=~16u;s.validate();
  if(nn)check(s.h>=144 && s.h%2==0);
  U z=next(),e=next();
  check(s.pos>=uint64_t(offset)+prefix && uint64_t(s.pos)+s.len<=original && p+z+e<b.size() && e<=65546);
  auto shell=inflateBytes(b,p,z,original-prefix-s.len);
  p+=z;ByteVec extra;append(extra,b,p,e);p+=e;
  auto sensor=nn?sensorNet::decode(s,b,p,extra,deep):expandSensor(s,b,p,extra);
  check(sensor.size()==s.len);
  shell.insert(shell.begin()+s.pos-prefix,sensor.begin(),sensor.end());
  return shell;
}
} // namespace camera08
