#pragma once
// Canon HDR stills: rewrap the full-resolution 10-bit HEVC preview, never
// render the RAW or decode/recompress the tiles. The HEIF item locations
// skip Canon's outer length words so the CR3 sample stays contiguous.
#include "cr3_layout.hpp"
#include <optional>
#include <stdexcept>

namespace cr3preview {
using Bytes=std::span<const uint8_t>;
struct Frame {
  uint32_t width,height,offset,length;
  std::vector<uint8_t> prefix;
};

namespace detail {
using namespace cr3layout::detail;
using U=uint32_t;
constexpr U maxBytes=96u*1024*1024;
constexpr U maxCells=256;

struct Builder {
  std::vector<uint8_t> b;
  void num(U x,U n=4) {
    while(n)b.push_back(uint8_t(x>>(8*--n)));
  }
  void text(std::string_view s){b.insert(b.end(),s.begin(),s.end());}
  void copy(Bytes s){b.insert(b.end(),s.begin(),s.end());}
  void set(size_t p,U x) {
    for(U i=0;i<4;i++)b[p+i]=uint8_t(x>>(24-i*8));
  }
  template<class F> void box(std::string_view key,F contents) {
    size_t p=b.size();num(0);text(key);contents();set(p,U(b.size()-p));
  }
  template<class F> void full(std::string_view key,F contents) {
    box(key,[&]{num(0);contents();});
  }
};

// Grid payload is the compact HEIF form: version, flags, rows-1, cols-1,
// followed by two big-endian 16-bit dimensions.
struct Cell { U pos,len; };
inline bool split(Bytes grid,Bytes sample,std::vector<Cell>* cells) {
  if(grid.size()!=8 || be16(grid,0) || !be16(grid,4) || !be16(grid,6))return false;
  const U count=U(grid[2]+1)*U(grid[3]+1);
  if(count>maxCells || sample.size()>maxBytes)return false;
  size_t pos=0;
  for(U i=0;i<count;i++) {
    if(sample.size()-pos<4)return false;
    U len=be32(sample,pos);pos+=4;
    if(!len || len>sample.size()-pos)return false;
    if(cells)cells->push_back({U(pos),len});
    // Each cell comprises length-prefixed IDR slices, not Annex B NALs.
    const size_t end=pos+len;
    while(pos<end) {
      if(end-pos<4)return false;
      U n=be32(sample,pos);pos+=4;
      if(n<3 || n>end-pos || be16(sample,pos)!=0x2601)return false;
      pos+=n;
    }
  }
  return pos==sample.size();
}

inline bool config(Bytes cfg) {
  // The supported sample description carries VPS, SPS and PPS in hvcC.
  if(cfg.size()<23 || cfg.size()>65536 || cfg[0]!=1 || (cfg[21]&3)!=3 ||
     (cfg[16]&3)!=2 || (cfg[17]&7)!=2 || (cfg[18]&7)!=2)return false;
  size_t p=23;
  U found=0;
  for(U i=0;i<cfg[22];++i) {
    if(cfg.size()-p<3)return false;
    U type=cfg[p]&63,n=be16(cfg,p+1);p+=3;
    if(!n)return false;
    if(type>=32 && type<=34)found|=1u<<(type-32);
    for(U j=0;j<n;j++) {
      if(cfg.size()-p<2)return false;
      U size=be16(cfg,p);p+=2;
      if(size<3 || size>cfg.size()-p || ((cfg[p]>>1)&63)!=type)return false;
      p+=size;
    }
  }
  return p==cfg.size() && found==7;
}

inline std::optional<Frame> wrap(Bytes file,Bytes entry,Bytes stbl,Bytes mdat) {
  Bytes hv,descr,cisz,cfg,colr,pixi;
  if(!child(entry.subspan(82),"HEVC",hv) || hv.size()<4 || be32(hv,0)!=1)return {};
  auto props=hv.subspan(4);
  if(!child(props,"GRID",descr) || descr.size()!=16 || be32(descr,0) ||
     !child(props,"CISZ",cisz) || cisz.size()!=12 || be32(cisz,0) ||
     !child(props,"hvcC",cfg) || !config(cfg) ||
     !child(props,"colr",colr) || colr.size()!=11 || be32(colr,0)!=0x6e636c78 ||
     !child(props,"pixi",pixi) || pixi.size()!=8 || be32(pixi,0) || be32(pixi,4)!=0x030a0a0a)
    return {};
  Bytes grid=descr.subspan(8);
  const U w=be16(grid,4),h=be16(grid,6),tw=be32(cisz,4),th=be32(cisz,8);
  if(w!=be16(entry,24) || h!=be16(entry,26) || uint64_t(w)*h>64000000 ||
     (std::max)(w,h)<1024 || (std::min)(w,h)<640 || !tw || !th || tw>8192 || th>8192 ||
     grid[3]!=(w-1)/tw || grid[2]!=(h-1)/th || be32(descr,4)!=U(grid[2]+1)*U(grid[3]+1))
    return {};
  cr3layout::Track t{};
  t.header=4; // first cell length field
  if(!sample(file,stbl,mdat,t))return {};
  Bytes data=file.subspan(t.offset,t.size);
  std::vector<Cell> cells;
  if(!split(grid,data,&cells))return {};
  const U primary=U(cells.size())+1;
  Builder o;
  std::vector<size_t> patches;
  o.box("ftyp",[&]{o.text("heix");o.num(0);o.text("mif1heix");});
  o.full("meta",[&]{
    o.full("hdlr",[&]{o.num(0);o.text("pict");o.num(0);o.num(0);o.num(0);o.num(0,1);});
    o.full("pitm",[&]{o.num(primary,2);});
    o.full("iloc",[&]{
      o.num(0x4400,2);o.num(primary,2);
      for(U i=1;i<=primary;i++) {
        o.num(i,2);o.num(0,2);o.num(1,2);
        patches.push_back(o.b.size());o.num(0);o.num(i==primary?8:cells[i-1].len);
      }
    });
    o.full("iinf",[&]{
      o.num(primary,2);
      for(U i=1;i<=primary;i++)o.box("infe",[&]{
        o.num(0x02000000u+U(i!=primary));o.num(i,2);o.num(0,2);
        o.text(i==primary?"grid":"hvc1");o.num(0,1);
      });
    });
    o.full("iref",[&]{o.box("dimg",[&]{
      o.num(primary,2);o.num(primary-1,2);
      for(U i=1;i<primary;i++)o.num(i,2);
    });});
    o.box("iprp",[&]{
      o.box("ipco",[&]{
        o.box("hvcC",[&]{o.copy(cfg);});
        o.box("ispe",[&]{o.copy(cisz);});
        o.box("colr",[&]{o.copy(colr);});
        o.box("pixi",[&]{o.copy(pixi);});
        o.full("ispe",[&]{o.num(w);o.num(h);});
      });
      o.full("ipma",[&]{
        o.num(primary);
        for(U i=1;i<=primary;i++) {
          o.num(i,2);
          if(i==primary)o.num(0x03050304);
          else {o.num(4,1);o.num(0x81020304);}
        }
      });
    });
  });
  if(o.b.size()+24+data.size()>maxBytes)return {};
  o.b.reserve(o.b.size()+24+data.size());
  o.box("mdat",[&]{
    o.set(patches.back(),U(o.b.size()));
    o.copy(grid);
    for(size_t i=0;i<cells.size();i++)o.set(patches[i],U(o.b.size())+cells[i].pos);
    o.copy(data);
  });
  // size=0 extends to EOF. All private recovery bytes, including the RARC
  // trailer, belong to this ignorable box, even on a stand-alone export.
  o.num(0);o.text("free");
  return Frame{w,h,U(t.offset),U(t.size),std::move(o.b)};
}
} // namespace detail

inline bool isHeic(Bytes file) {
  return file.size()>=12 && cr3layout::detail::be32(file,4)==0x66747970 &&
         cr3layout::detail::be32(file,8)==0x68656978;
}

inline Bytes original(Bytes prefix) {
  using namespace cr3layout::detail;
  if(!isHeic(prefix) || prefix.size()>detail::maxBytes)return {};
  Box ft,meta,media;
  if(!next(prefix,ft) || ft.data.size()!=16 ||
     !next(prefix,meta) || meta.type!="meta" || meta.data.size()<4 || be32(meta.data,0) ||
     !next(prefix,media) || media.type!="mdat" || media.data.size()<8 ||
     prefix.size()!=8 || be32(prefix,0) || be32(prefix,4)!=0x66726565)return {};
  Bytes data=media.data.subspan(8);
  if(!detail::split(media.data.first(8),data,nullptr))return {};
  return data;
}

inline std::optional<Frame> extract(Bytes file) {
  using namespace cr3layout::detail;
  Bytes ft,moov,mdat;
  if(file.size()>detail::maxBytes || !child(file,"ftyp",ft) || ft.size()<8 ||
     be32(ft,0)!=0x63727820 || !child(file,"moov",moov) || !child(file,"mdat",mdat))
    return {};
  std::optional<Frame> result;
  while(!moov.empty()) {
    Box t;
    if(!next(moov,t))return {};
    if(t.type!="trak")continue;
    Bytes mdia,minf,stbl,stsd;
    if(!child(t.data,"mdia",mdia) || !child(mdia,"minf",minf) ||
       !child(minf,"stbl",stbl) || !child(stbl,"stsd",stsd) || stsd.size()<8 ||
       be32(stsd,0) || be32(stsd,4)!=1)return {};
    Box entry;
    stsd=stsd.subspan(8);
    if(!next(stsd,entry) || !stsd.empty())return {};
    if(entry.type!="CRAW" || entry.data.size()<80 || be16(entry.data,78)!=4)continue;
    // A known HDR primary track must never fall through to the JPEG scan.
    // A smaller JPEG could be present, but it would not be the same preview.
    if(result || entry.data.size()<82)throw std::runtime_error("Ambiguous Canon HDR preview");
    result=detail::wrap(file,entry.data,stbl,mdat);
    if(!result)throw std::runtime_error("Unsupported or damaged Canon HDR preview");
  }
  return result;
}
} // namespace cr3preview
