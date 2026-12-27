// Experimental format 0x80000003. Use the fixed FLZ 2.2 snapshot.
#pragma once
#include "sensor_coding.hpp"
#include <charconv>
#include <string_view>
namespace neural {
using namespace flz::detail;
static_assert(kProbabilityOne == canon::SCALE);
constexpr unsigned N=24;
// A band is a bitstream boundary; a worker is not. Bound the number of
// simultaneously resident model and reverse-trajectory buffers.
template<class F> inline void parallel(F fn) {
  U limit=N;
  if(auto text=std::getenv("CR2C_THREADS")) {
    auto last=text+std::strlen(text);
    auto result=std::from_chars(text,last,limit);
    check(result.ec==std::errc{} && result.ptr==last && limit>0 && limit<=N,
          "CR2C_THREADS must be 1..24");
  }
  std::atomic<U> next{0};
  sensor_detail::for_each_band(limit,[&](size_t){
    for(U i=next++;i<N;i=next++)fn(i);
  });
}
struct Writer {
  static constexpr bool kEncodes=true;
  std::vector<uint16_t> events;
  int bit(int v,int q) {
    check(q>0 && q<4096);
    events.push_back(uint16_t(q | (v<<12)));
    return v;
  }
  ByteVec finish() {
    canon::RansWrite state;
    for(auto it=events.rbegin();it!=events.rend();++it) {
      U q=*it & 4095, start=*it>>12 ? 4096-q : 0, f=start?q:4096-q;
      state.shrink(f);
      state.x=(state.x/f)*4096+(state.x%f)+start;
    }
    return state.finish();
  }
};
struct Reader {
  static constexpr bool kEncodes=false;
  canon::RansRead state;
  int bit(int,int q) {
    check(q>0 && q<4096);
    U slot=state.x&4095,z=4096-q;
    int one=slot>=z;
    state.x=(state.x>>12)*(one?q:z)+slot-(one?z:0);
    state.refill();
    return one;
  }
};
inline U start(U i,U h) { return 2*((h/2)*i/N); }
inline void validate(U w,U h) {
  check(w==5920 && h==3950,"Experimental profile only accepts full 5D3 dimensions");
}
// Mode 16 bounds the reverse trace at 512 KiB/worker. Only the rANS state
// resets; FLZ's features and adaptive counts persist across chunks.
constexpr U CHUNK=1u<<18;
struct BlockWriter:Writer {
  ByteVec out;
  BlockWriter(){events.reserve(CHUNK);}
  void flush() {
    if(events.empty())return;
    auto piece=Writer::finish();put(out,piece.size());add(out,piece);events.clear();
  }
  int bit(int v,int q) {
    if(events.size()==CHUNK)flush();
    return Writer::bit(v,q);
  }
};
struct BlockReader {
  static constexpr bool kEncodes=false;
  const ByteVec &b;
  size_t p,end;
  U left=0;
  std::optional<Reader> reader;
  void validateBlock() {
    if(reader) check(reader->state.x==canon::LOW && reader->state.p==reader->state.minp);
  }
  int bit(int v,int q) {
    if(!left) {
      validateBlock();check(p+4<=end);
      U n=rd(b,p);p+=4;check(n>=4 && p+n<=end);
      reader.emplace(Reader{canon::RansRead(b,p,p+n)});p+=n;left=CHUNK;
    }
    --left;return reader->bit(v,q);
  }
};
inline bool networks(U mode){return mode!=13 && mode!=14;}
inline bool range(U mode){return mode==14 || mode==15;}
inline ByteVec encode(Pixels &a,U w,U h,U mode=7) {
  validate(w,h);
  SensorLayout layout; layout.width=w; layout.height=h; layout.networks=networks(mode);
  align_layout(std::span<const uint16_t>(a),layout);
  std::array<ByteVec,N> parts;
  parallel([&](U i){
    U y=start(i,h),rows=start(i+1,h)-y;
    if(range(mode)) {
      RangeEncoder writer;
      check(sensor_detail::code_band(writer,layout,a.data()+size_t(w)*y,rows));
      parts[i]=writer.finish();
      return;
    }
    if(mode==16) {
      BlockWriter writer;
      check(sensor_detail::code_band(writer,layout,a.data()+size_t(w)*y,rows));
      writer.flush();parts[i]=std::move(writer.out);return;
    }
    Writer writer;
    writer.events.reserve(size_t(rows)*w*12);
    check(sensor_detail::code_band(writer,layout,a.data()+size_t(w)*y,rows));
    parts[i]=writer.finish();
  });
  ByteVec b;put(b,layout.green_diagonal);
  for(auto &v:parts){put(b,U(v.size()));add(b,v);}
  return b;
}
inline Pixels decode(const ByteVec& b,size_t p,size_t end,U w,U h,U mode=7) {
  validate(w,h);
  SensorLayout layout; layout.width=w; layout.height=h; layout.networks=networks(mode);
  check(p+4<=end && rd(b,p)<=1); layout.green_diagonal=rd(b,p);p+=4;
  Pixels a(size_t(w)*h);
  std::array<size_t,N> offset,len;
  for(U i=0;i<N;i++){
    check(p+4<=end); len[i]=rd(b,p);p+=4;
    check(len[i]>=4 && len[i]<=end-p);
    offset[i]=p;p+=len[i];
  }
  check(p==end);
  parallel([&](U i){
    U y=start(i,h),rows=start(i+1,h)-y;
    if(range(mode)) {
      RangeDecoder reader({b.data()+offset[i],len[i]});
      check(sensor_detail::code_band(reader,layout,a.data()+size_t(w)*y,rows));
      check(!reader.overrun());return;
    }
    if(mode==16) {
      BlockReader reader{b,offset[i],offset[i]+len[i]};
      check(sensor_detail::code_band(reader,layout,a.data()+size_t(w)*y,rows));
      reader.validateBlock();check(reader.p==reader.end);return;
    }
    Reader reader{canon::RansRead(b,offset[i],offset[i]+len[i])};
    check(sensor_detail::code_band(reader,layout,a.data()+size_t(w)*y,rows));
    check(reader.state.p==offset[i] && reader.state.x==canon::LOW);
  });
  return a;
}
}
