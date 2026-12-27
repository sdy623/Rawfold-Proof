#pragma once
// External to the frozen FLZ tree: arbitrary even geometry with the same
// integer predictors, 24 CFA-aligned bands and bounded rANS event traces.
namespace sensorNet {
using flz::detail::SensorLayout;
using flz::detail::FujiData;
constexpr U bands=neural::N;
// Long X-Trans bands retain more causal history. Track the past error of
// each probability range, gently pulling the next estimate by that bias.
// Fixed integer arithmetic and fresh state at every independent band.
template<class Coder> struct Calibrate {
  static constexpr bool kEncodes=Coder::kEncodes;
  Coder &coder;
  std::array<int32_t,128> error{};
  int bit(int v,int q) {
    check(q>0 && q<4096);
    auto &e=error[q>>5];
    int p=std::clamp(q+e/4096,1,4095);
    int b=coder.bit(v,p);
    e+=b*4096-q-e/4096;
    return b;
  }
};
template<class Coder> inline bool code(Coder&coder,SensorLayout&l,Pixel *a,U y,U rows,bool deep){
  if(!deep)return flz::detail::sensor_detail::code_band(coder,l,a+y*l.width,rows);
  Calibrate<Coder> adjusted{coder};
  return flz::detail::sensor_detail::code_band(adjusted,l,a+y*l.width,rows);
}
inline U boundary(U i,const SensorLayout& l) {
  if(i==bands)return U(l.height);
  U step=l.pattern?6:2;
  return U(l.height/step*i/bands)*step;
}
inline FujiData descriptor(const Strip &s) {
  FujiData f;
  f.header={true,14,s.h,((s.w+767)/768)*768,s.w,768,(s.w+767)/768};
  return f;
}
inline void validatePattern(const std::array<uint8_t,36>&c){
  check(std::count(c.begin(),c.end(),0)==8 && std::count(c.begin(),c.end(),2)==8 &&
        std::count(c.begin(),c.end(),1)==20);
}
inline FujiData pattern(const Strip&s,const ByteVec&b){
  auto f=descriptor(s);
  size_t p=be(b,92,4),end=p+be(b,96,4);
  U n=be(b,p,4);p+=4;
  check(end<=b.size() && n<1024);
  for(U i=0;i<n;i++){
    U id=be(b,p,2),size=be(b,p+2,2);p+=4;
    check(p+size<=end);
    if(id==305 && size==36){
      std::reverse_copy(b.begin()+p,b.begin()+p+36,f.colours.begin());
      validatePattern(f.colours);return f;
    }
    p+=size;
  }
  throw std::runtime_error("No X-Trans pattern tag");
}
inline ByteVec encodePixels(Pixels& a,SensorLayout& l,bool deep);
inline ByteVec encode(const Strip&s,const ByteVec&b,ByteVec&extra,bool deep){
  Pixels a;SensorLayout l;l.networks=true;l.width=s.w;l.height=s.h;
  if(s.fmt==XT16 || s.fmt==XT_RICE){
    auto f=pattern(s,b);
    if(s.fmt==XT_RICE){
      check(s.h%6==0 && s.h>=144 && uint64_t(f.header.rounded_width)*s.h<=55000000);
      auto input=std::span<const uint8_t>(b).subspan(s.pos,s.len);
      check(flz::detail::fuji_samples(input,f,a,l.width),"Non-canonical Fuji IS");
      extra.insert(extra.end(),f.colours.begin(),f.colours.end());
    }
    l.pattern=true;l.period=6;
    std::copy(f.colours.begin(),f.colours.end(),l.colours.begin());
  }
  if(s.fmt==NEF14)a=unpackNef(b,s,extra);
  if(a.empty()){
    check(s.len==2*s.pixels());a.resize(s.pixels());
    for(U i=0;i<s.pixels();i++){
      U v=rd(b,s.pos+2*i,2);if(s.big)v=__builtin_bswap16(v);check(v<16384);a[i]=Pixel(v);
    }
  }
  return encodePixels(a,l,deep);
}
inline ByteVec encodePixels(Pixels& a,SensorLayout& l,bool deep){
  flz::detail::align_layout(std::span<const uint16_t>(a),l);
  ByteVec payload;
  put(payload,U(l.width));put(payload,l.green_diagonal,1);
  if(l.pattern)payload.insert(payload.end(),l.colours.begin(),l.colours.begin()+36);
  std::array<ByteVec,bands> parts;
  const U step=deep?4:1;
  neural::parallel([&](U i){
    if(i%step)return;
    auto y=boundary(i,l);neural::BlockWriter writer;
    check(code(writer,l,a.data(),y,boundary(i+step,l)-y,deep));
    writer.flush();parts[i]=std::move(writer.out);
  });
  for(U i=0;i<bands;i+=step){put(payload,parts[i].size());add(payload,parts[i]);}
  return payload;
}
inline Pixels decodePixels(const Strip&s,const ByteVec&b,size_t p,size_t stop,bool deep,SensorLayout& l){
  check(p<=stop && stop<=b.size() && stop-p>=5);
  l.networks=true;l.height=s.h;l.width=rd(b,p);p+=4;
  check(l.width==s.w || (s.fmt==XT_RICE && l.width==descriptor(s).header.rounded_width));
  check(l.width*l.height<=55000000 && s.fmt!=ARW2);
  check(p<b.size() && b[p]<=1);l.green_diagonal=b[p++]!=0;
  if(s.fmt==XT16 || s.fmt==XT_RICE){
    l.pattern=true;l.period=6;
    check(p+36<=b.size());std::array<uint8_t,36> pattern{};
    std::copy_n(b.begin()+p,36,pattern.begin());p+=36;
    validatePattern(pattern);
    std::copy(pattern.begin(),pattern.end(),l.colours.begin());
  }
  std::array<size_t,bands> offset,end;
  const U step=deep?4:1;
  for(U i=0;i<bands;i+=step){
    U n=rd(b,p);p+=4;offset[i]=p;p+=n;check(n>=8 && p<=b.size());end[i]=p;
  }
  check(p==stop);
  Pixels a(l.width*l.height);
  neural::parallel([&](U i){
    if(i%step)return;
    U y=boundary(i,l);neural::BlockReader r{b,offset[i],end[i]};
    check(code(r,l,a.data(),y,boundary(i+step,l)-y,deep));
    r.validateBlock();check(r.p==r.end);
  });
  return a;
}
inline ByteVec decode(const Strip&s,const ByteVec&b,size_t p,const ByteVec&extra,bool deep){
  SensorLayout l;
  auto a=decodePixels(s,b,p,b.size(),deep,l);
  if(s.fmt==NEF14)return repackNef(s,a,extra);
  ByteVec out;
  if(s.fmt==XT_RICE){
    check(extra.size()==36 && s.h%6==0);
    auto f=descriptor(s);std::copy_n(extra.begin(),36,f.colours.begin());validatePattern(f.colours);
    out.resize(s.len);check(flz::detail::fuji_restore(a,l.width,f,out));
  }else{
    out.reserve(s.len);
    for(U v:a){check(v<16384);put(out,s.big?__builtin_bswap16(v):v,2);}
  }
  return out;
}
} // namespace sensorNet
