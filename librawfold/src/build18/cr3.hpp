#pragma once
#include "cr3_layout.hpp"
#include "cr3_predict.hpp"
#include "cr3_detail.hpp"
#include "cr3_coeff.hpp"
#include "cr3_preview.hpp"
#include "cr3_bayer.hpp"
#include "cr3_cguide.hpp"

// New kind-3 packets. Reconstruct the BMFF skeleton first, then derive all
// geometry from its CMP1 / sample tables. No auxiliary file or camera SDK.
namespace cr3 {
using cr3layout::Track;
using cr3layout::Band;
using Samples=std::vector<int32_t>;
using Span=std::pair<U,U>;
constexpr U Bayer=7, Wavelet=8, Guided=9, WaveJPEGID=10, PhaseJPEGID=11, BayerNN=23, BayerJPEGID=24;
inline U baseFormat(U code) {
  return code==WaveJPEGID || code==PhaseJPEGID ? Guided : code==BayerJPEGID ? BayerNN : code;
}
inline bool packet(U code) {
  U base=baseFormat(code);
  return base==Bayer || base==Wavelet || base==Guided || base==BayerNN;
}

struct Layout {
  std::vector<Track> tracks;
  std::vector<Span> holes;
  U removed=0;
  Layout(const ByteVec& b,U offset,U jpeg):tracks(cr3layout::parse(b)) {
    check(!tracks.empty() && tracks.size()<=2,"Unsupported CR3 track layout");
    std::sort(tracks.begin(),tracks.end(),[](auto& a,auto& b){return a.offset<b.offset;});
    uint64_t total=0;
    for(const auto& t:tracks) {
      check(t.encoding==0 && t.bits==14 && (t.levels==0 || t.levels==3) &&
            t.levels==tracks.front().levels && t.height==t.tile_height &&
            t.width>=128 && t.height>=144 && t.width<=16000 && t.height<=12000 &&
            uint64_t(t.width)*t.height<=50000000 && t.width<=2*t.tile_width &&
            (t.offset+t.size<=offset || t.offset>=size_t(offset)+jpeg),"Unsupported CRX geometry");
      total+=uint64_t(t.width)*t.height;
      for(auto& band:t.bands) {
        check(band.partial && !band.partial_qp && !band.rounded && band.size>=2,"Unsupported CRX band");
        // The last byte may contain arbitrary unused bits. Retain it verbatim
        // along with all tile QP data, inter-band alignment and metadata.
        holes.emplace_back(U(band.offset),U(band.size-1));
        removed+=U(band.size-1);
      }
    }
    check(total<=55000000 && holes.size()<=160);
  }
  U format(bool strong) const {
    if(tracks.front().levels)return strong ? Guided : Wavelet;
    return strong ? BayerNN : Bayer;
  }
};

inline void dims(const Track& t,const Band& band,U& w,U& h) {
  w=band.width;h=band.height;
  check(cr3detail::dimensions(w,h,t.levels,band.band,band.tile!=0,
        (band.tile+1)*t.tile_width<t.width) && w>=2 && uint64_t(w)*h<=12500000);
}
inline void emit(const Band& s,U w,U h,Samples& a,const ByteVec& original,ByteVec* dest) {
  ByteVec out;
  out.reserve(s.size);
  cr3bits::Writer writer(out,s.size);
  if(s.band)cr3detail::transfer(writer,a,w,h);
  else cr3bits::progressive(writer,w,h,a);
  writer.finish();
  check(out.size()==s.size,"CRX entropy length mismatch");
  const U pad=out.size()*8-writer.bits();
  auto src=original.data()+s.offset;
  check((out.back()>>pad)==(src[out.size()-1]>>pad),"CRX tail mismatch");
  if(dest)std::copy_n(out.data(),out.size()-1,dest->data()+s.offset);
  else check(std::equal(out.begin(),out.end()-1,src),"Noncanonical CRX run");
}
inline Samples read(const Band& s,U w,U h,const ByteVec& source) {
  Samples a;
  cr3bits::Reader reader(source.data()+s.offset,s.size);
  if(s.band) {
    a.resize(size_t(w)*h);
    cr3detail::transfer(reader,a,w,h);
  } else cr3bits::progressive(reader,w,h,a);
  check((reader.bits()+7)/8==s.size,"Unconsumed CRX entropy bytes");
  // Refuse any ambiguous run representation before selecting this codec.
  emit(s,w,h,a,source,nullptr);
  return a;
}

template<class F> void parallel(size_t count,F f) {
  neural::parallel([&](U i){for(;i<count;i+=neural::N)f(i);});
}
// Interleave four coded planes, including masked rows/columns. The phase
// permutation is deterministic; the predictor detects the green diagonal.
template<bool restore> void interleave(const Track& t,Pixels& a,const ByteVec& src,ByteVec* dst) {
  parallel(t.bands.size(),[&](U i) {
    auto& s=t.bands[i];
    U w,h;dims(t,s,w,h);
    Samples v;
    if constexpr(restore)v.resize(w*h);
    else v=read(s,w,h,src);
    const U start=s.tile*t.tile_width+(s.plane&1)+(s.plane>>1)*t.width;
    for(U y=0;y<h;y++) {
      auto row=a.data()+start+2*y*t.width;
      for(U x=0;x<w;x++) {
        if constexpr(restore)v[y*w+x]=int(row[2*x])-8192;
        else {
          U value=U(v[y*w+x]+8192);
          check(value<16384,"CRX signed sample outside 14 bits");
          row[2*x]=Pixel(value);
        }
      }
    }
    if constexpr(restore)emit(s,w,h,v,src,dst);
  });
}

inline void part(ByteVec& stream,const ByteVec& b) {
  check(!b.empty() && stream.size()+4+b.size()<=MAXSIZE);
  put(stream,U(b.size()));add(stream,b);
}
inline Span next(const ByteVec& b,size_t& p) {
  U n=rd(b,p);p+=4;check(n && p+n<=b.size());
  U start=U(p);p+=n;
  return {start,U(p)};
}

// A guide is another subband from this same track. First process the LL
// bands and plane 1. Only retain that plane's details across the barrier;
// all three remaining planes can then proceed independently.
template<class F> void wavelet(const Track& t,bool guided,F process) {
  std::vector<Samples> refs(t.bands.size());
  for(U pass=0;pass<=(guided?1u:0u);pass++) {
    parallel(t.bands.size(),[&](U i){
      const auto& s=t.bands[i];
      bool use=guided && s.band && s.plane!=1;
      if(use!=pass)return;
      U w,h;dims(t,s,w,h);
      const int32_t* guide=nullptr;
      if(use) {
        const U stride=1+t.levels*3;
        const auto& ref=refs[i-s.plane*stride+stride];
        check(ref.size()==size_t(w)*h);
        guide=ref.data();
      }
      auto a=process(i,w,h,guide);
      if(guided && s.band && s.plane==1)refs[i]=std::move(a);
    });
  }
}

// Only the full-resolution primary track is registered to the camera JPEG.
// The smaller auxiliary track keeps its original independent predictor.
struct Reference {
  cr3jpeg::Image image;
  Crop crop;
  Reference(const ByteVec& b,U offset,U size,const Track& t):
    image(b,offset,size),crop(sensorCrop(b,t,image)) {}
};

inline ByteVec encode(const ByteVec& b,U offset,U jpeg,bool strong,bool useJPEG=true) {
  Layout l(b,offset,jpeg);
  const U fmt=l.format(strong);
  ByteVec shell,dir,body;
  size_t cursor=0;
  auto skip=[&](U pos,U n) {
    check(pos>=cursor);
    append(shell,b,cursor,pos-cursor);cursor=size_t(pos)+n;
  };
  for(auto [pos,n]:l.holes) {
    if(cursor<=offset && offset<pos)skip(offset,jpeg);
    skip(pos,n);put(dir,pos);put(dir,n);
  }
  if(cursor<=offset)skip(offset,jpeg);
  append(shell,b,cursor,b.size()-cursor);
  auto zip=deflateBytes(shell);
  for(U v:{fmt,offset,l.removed,l.tracks.back().width,l.tracks.back().height,
           U(l.tracks.size()),U(zip.size()),U(dir.size())})put(body,v);
  add(body,zip);add(body,dir);
  for(const auto& t:l.tracks) {
    std::optional<Reference> ref;
    if(strong && useJPEG && &t==&l.tracks.back()) {
      try {ref.emplace(b,offset,jpeg,t);}
      catch(const std::runtime_error&) {} // unsupported JPEG/crop: keep ID 9/23
    }
    if(!t.levels) {
      Pixels a(t.width*t.height);
      interleave<false>(t,a,b,nullptr);
      if(strong) {
        camera08::sensorNet::SensorLayout s;
        s.networks=true;s.width=t.width;s.height=t.height;
        if(ref) {
          BayerGuide filter(ref->image,ref->crop,t.width);
          bool selected=false;
          part(body,filter.encode(a,s,selected));
          if(selected)body[0]=BayerJPEGID;
        } else part(body,camera08::sensorNet::encodePixels(a,s,false));
      } else part(body,canon::encode(a,t.width,t.height,nullptr,true));
    } else {
      std::vector<ByteVec> blocks(t.bands.size());
      std::optional<WaveJPEG> wave;
      if(ref) {
        wave.emplace(ref->image,t,ref->crop.x,ref->crop.y,true);
        ref.reset();
      }
      std::vector<ByteVec> alternatives(wave?blocks.size():0);
      wavelet(t,fmt==Guided,[&](U i,U w,U h,const int32_t* guide){
        const auto& s=t.bands[i];
        auto a=read(s,w,h,b);
        neural::BlockWriter writer;
        coefficients(writer,a,w,h,!s.band,guide);writer.flush();
        blocks[i]=std::move(writer.out);
        if(wave) {
          neural::BlockWriter alt;
          coeffJPEG(alt,a,w,h,s,guide,*wave);alt.flush();
          if(alt.out.size()<blocks[i].size())alternatives[i]=std::move(alt.out);
        }
        return a;
      });
      // One bit per subband. Fall back to the old packet if that directory
      // would cost more than the savings, including on distorted previews.
      ByteVec flags((alternatives.size()+7)/8);
      size_t gain=0;
      for(size_t i=0;i<alternatives.size();i++)if(!alternatives[i].empty()) {
        flags[i/8]|=1u<<(i%8);
        gain+=blocks[i].size()-alternatives[i].size();
      }
      bool selected=gain>flags.size();
      if(selected){body[0]=PhaseJPEGID;add(body,flags);}
      for(size_t i=0;i<blocks.size();i++)
        part(body,selected && !alternatives[i].empty()?alternatives[i]:blocks[i]);
    }
  }
  return body;
}

inline ByteVec decode(const ByteVec& b,U prefix,U offset,U original) {
  check(prefix<=b.size());
  auto source=std::span<const uint8_t>(b).first(prefix);
  bool heic=cr3preview::isHeic(source);
  if(heic)source=cr3preview::original(source);
  check(!source.empty());
  U jpeg=U(source.size());
  size_t p=prefix;
  auto get=[&](){p+=4;return rd(b,p-4);};
  const U id=get(),fmt=baseFormat(id);
  check(packet(id) && (!heic || id==fmt) && get()==offset);
  const U removed=get(),width=get(),height=get(),count=get(),z=get(),d=get();
  check(uint64_t(removed)+jpeg<original && original<=MAXSIZE &&
        d>=8 && d%8==0 && d<=160*8 && p+z+d<b.size());
  auto shell=inflateBytes(b,p,z,original-removed-jpeg);
  p+=z;
  std::vector<Span> dir;
  ByteVec raw(original);
  size_t cursor=0,used=0;
  auto gap=[&](size_t pos,size_t n){
    check(cursor<=pos && pos+n<=original && used+pos-cursor<=shell.size());
    std::copy_n(shell.data()+used,pos-cursor,raw.data()+cursor);
    used+=pos-cursor;cursor=pos+n;
  };
  auto preview=[&](){gap(offset,jpeg);std::copy_n(source.data(),jpeg,raw.data()+offset);};
  for(U i=0;i<d/8;i++) {
    U pos=get(),n=get();
    if(cursor<=offset && offset<pos)preview();
    check(n && !(pos<=offset && size_t(pos)+n>offset));
    gap(pos,n);dir.emplace_back(pos,n);
  }
  if(cursor<=offset)preview();
  gap(original,0);check(used==shell.size());
  if(heic) {
    auto checkFrame=cr3preview::extract(raw);
    check(checkFrame && checkFrame->offset==offset && checkFrame->length==jpeg &&
          checkFrame->prefix.size()==prefix &&
          std::equal(checkFrame->prefix.begin(),checkFrame->prefix.end(),b.begin()),
          "HEIC metadata or preview track mismatch");
  }
  Layout l(raw,offset,jpeg);
  check(l.holes==dir && l.removed==removed && l.tracks.size()==count &&
        l.tracks.back().width==width && l.tracks.back().height==height &&
        l.format(fmt==BayerNN || fmt==Guided)==fmt);
  for(const auto& t:l.tracks) {
    if(!t.levels) {
      auto [begin,end]=next(b,p);
      Pixels a;
      if(fmt==BayerNN) {
        camera08::sensorNet::SensorLayout cfg;
        camera08::Strip s{BayerNN,0,0,t.width,t.height};
        if(id==BayerJPEGID && &t==&l.tracks.back()) {
          Reference ref(raw,offset,jpeg,t);
          a=BayerGuide(ref.image,ref.crop,t.width).decode(s,b,begin,end);
        } else a=camera08::sensorNet::decodePixels(s,b,begin,end,false,cfg);
      } else a=canon::decode(b,begin,end,t.width,t.height);
      interleave<true>(t,a,raw,&raw);
    } else {
      std::vector<Span> blocks;
      std::optional<WaveJPEG> wave;
      size_t flags=p;
      if((id==WaveJPEGID || id==PhaseJPEGID) && &t==&l.tracks.back()) {
        Reference ref(raw,offset,jpeg,t);
        wave.emplace(ref.image,t,ref.crop.x,ref.crop.y,id==PhaseJPEGID);
        p+=(t.bands.size()+7)/8;
        check(p<b.size());
      }
      for(size_t i=0;i<t.bands.size();i++)blocks.push_back(next(b,p));
      wavelet(t,fmt==Guided,[&](U i,U w,U h,const int32_t* guide){
        auto& s=t.bands[i];
        Samples a(w*h);
        neural::BlockReader reader{b,blocks[i].first,blocks[i].second};
        if(wave && (b[flags+i/8]&(1u<<(i%8))))coeffJPEG(reader,a,w,h,s,guide,*wave);
        else coefficients(reader,a,w,h,!s.band,guide);
        reader.validateBlock();check(reader.p==reader.end);
        emit(s,w,h,a,raw,&raw);
        return a;
      });
    }
  }
  check(p==b.size());
  return raw;
}
} // namespace cr3
