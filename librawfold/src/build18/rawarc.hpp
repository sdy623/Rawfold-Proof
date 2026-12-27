#pragma once
// RARC1: versioned outer record. The JPEG or HEIC prefix remains visible to galleries.
// No paths from untrusted metadata are used to open files.
#include <cctype>
namespace rawarc {
using Tick=uint64_t;
constexpr U FIXED=120, ATTR=0x2023;
const ByteVec marker={'R','A','R','C',1,13,10,26};
const ByteVec withSides={'R','A','R','C',2,13,10,26};
const std::string formats=" CR2 CR3 ARW NEF RAF RW2 ORF DNG PEF SRW NRW ";
inline std::string type(const std::string &name) {
  auto dot=name.rfind('.');
  check(dot!=std::string::npos && dot+4==name.size(),"Expected camera RAW extension");
  auto ext=name.substr(dot+1);
  for(char &c:ext) c=char(std::toupper(static_cast<unsigned char>(c)));
  check(formats.find(" "+ext+" ")!=std::string::npos,"Unsupported camera format");
  return ext;
}
struct Stamp {
  Tick created=0,modified=0,accessed=0;
  U attrs=0;
  bool equivalent(const Stamp &s) const {
    // Access time is volatile: even verification reads can update it.
    return created==s.created && modified==s.modified && attrs==s.attrs;
  }
};
// Walk JPEG markers (including stuffed FF and restart codes); never mistake
// a tiny Exif thumbnail, split TIFF tiles or SOF3 sensor data for the preview.
struct Picture {U pos=0,size=0,width=0,height=0;};
inline Picture frame(const ByteVec &b,size_t off,size_t &budget) {
  size_t p=off+2; U w=0,h=0;
  bool scan=false,seen=false;
  while(p+1<b.size() && budget) {
    --budget;
    if(b[p++]!=255) {if(!scan)return {}; continue;}
    while(p<b.size() && b[p]==255 && budget) {++p;--budget;}
    if(p>=b.size())return {};
    U m=b[p++];
    if(scan && (!m || (m>=208 && m<=215)))continue;
    if(m==217 && w && h && seen)return {U(off),U(p-off),w,h};
    if(!m || m==216 || m==217 || p+2>b.size())return {};
    U n=U(b[p])*256+b[p+1];
    if(n<2 || p+n>b.size())return {};
    if(m>=192 && m<=207 && m!=196 && m!=204){
      if((m!=192 && m!=193 && m!=194)||n<11||b[p+2]!=8 || b[p+7]!=3 || w)return {};
      h=U(b[p+3])*256+b[p+4];w=U(b[p+5])*256+b[p+6];
      if(n!=17 || Tick(w)*h>64000000)return {};
    }
    scan=m==218;
    if(scan){if(!w||n<8)return {};seen=true;}
    p+=n;
  }
  return {};
}
inline Picture largest(const ByteVec &b,const std::string &ext) {
  check(b.size()>128,"Truncated camera RAW");
  bool tiff=rd(b,0)==0x002a4949 || rd(b,0)==0x2a004d4d;
  check(ext=="RAF" ? !std::memcmp(b.data(),"FUJIFILMCCD-RAW",15) :
        ext=="CR3" ? !std::memcmp(b.data()+4,"ftypcrx ",8) :
        ext=="ORF" ? (rd(b,0)==0x4f524949 || rd(b,0)==0x53524949) :
        ext=="RW2" ? rd(b,0)==0x00554949 : tiff,"Unexpected RAW container signature");
  Picture best;
  size_t budget=b.size()*3;
  for(size_t i=8;i+4<b.size();i++) {
    if(b[i]!=255||b[i+1]!=216||b[i+2]!=255)continue;
    auto pic=frame(b,i,budget);
    check(budget>0,"Ambiguous JPEG layout");
    if(Tick(pic.width)*pic.height>Tick(best.width)*best.height)best=pic;
  }
  check(std::max(best.width,best.height)>=1024 && std::min(best.width,best.height)>=640,
        "No suitable embedded camera JPEG; original retained");
  return best;
}

#include "companions.hpp"
struct Entry {
  Sides sides;
  U extension=0;
  U kind=0,original=0,prefix=0,offset=0;
  Stamp stamp;
  std::string name;
  Hash source{};
  void seal(ByteVec &body,const ByteVec &raw) {
    check(!name.empty() && name.size()<=1024);
    if(!sides.empty() || (stamp.attrs&~33u))extension=sealSides(body,sides);
    body.insert(body.end(),name.begin(),name.end());
    for(U v:{kind,U(raw.size()),prefix,offset,U(name.size()),stamp.attrs})put(body,v);
    for(Tick t:{stamp.created,stamp.modified,stamp.accessed}){put(body,U(t));put(body,U(t>>32));}
    digest(body,sha(raw,raw.size()));
    add(body,extension?withSides:marker);
    digest(body,sha(body,body.size()));
    check(body.size()<=MAXSIZE,"Archive too large");
  }
  void open(ByteVec &b) {
    size_t p=b.size()-FIXED;
    validate(b,b.size()-32,sha(b,b.size()-32),"Archive or file-time record changed");
    kind=rd(b,p);original=rd(b,p+4);prefix=rd(b,p+8);offset=rd(b,p+12);
    U n=rd(b,p+16);stamp.attrs=rd(b,p+20);
    check(n>0 && n<=1024 && n<p && kind<=3 && original>0 && original<=MAXSIZE && !(stamp.attrs&~ATTR));
    auto get=[&](size_t q){return Tick(rd(b,p+q))|(Tick(rd(b,p+q+4))<<32);};
    stamp.created=get(24);stamp.modified=get(32);stamp.accessed=get(40);
    for(Tick t:{stamp.created,stamp.modified,stamp.accessed})check(t>0 && t<(Tick(1)<<63));
    std::copy_n(b.begin()+p+48,32,source.begin());
    name.assign(b.begin()+p-n,b.begin()+p);
    check(name.find_first_of("/\\:")==std::string::npos && name.find('\0')==std::string::npos);
    check((type(name)=="CR2")==(kind==0));
    bool extended=std::equal(withSides.begin(),withSides.end(),b.end()-40);
    b.resize(p-n);
    if(extended){sides=openSides(b);extension=U(p-n-b.size());}
    else check(!(stamp.attrs&~33u));
    check(prefix>=4 && prefix<=b.size());
    if(cr3preview::isHeic(b)) {
      check(kind==3 && type(name)=="CR3" && offset>0 && cr3::packet(rd(b,prefix)));
      auto media=cr3preview::original(std::span<const uint8_t>(b).first(prefix));
      check(!media.empty() && Tick(offset)+media.size()<=original);
      return;
    }
    check(rd(b,0,2)==0xd8ff && rd(b,prefix-2,2)==0xd9ff);
    if(!kind) {
      auto h=info(b);
      check(h.orig==original && h.app+h.jlen==prefix && !offset);
    } else check(offset>0 && Tick(offset)+prefix<=original && prefix<b.size());
  }
  ByteVec generic(const ByteVec &b,bool strong,bool longFuji) {
    if(type(name)=="CR3") {
      if(auto hdr=cr3preview::extract(b)) {
        prefix=U(hdr->prefix.size());offset=hdr->offset;kind=3;
        auto out=std::move(hdr->prefix);
        add(out,cr3::encode(b,offset,hdr->length,strong,false));
        return out;
      }
    }
    auto jpg=largest(b,type(name));
    prefix=jpg.size;offset=jpg.pos;
    ByteVec out,rest;
    append(out,b,offset,prefix);
    append(rest,b,0,offset);
    append(rest,b,offset+prefix,b.size()-offset-prefix);
    if(type(name)=="CR3"){
      auto baseline=std::async(std::launch::async,deflateBytes,std::cref(rest));
      ByteVec packet;
      try {
        packet=cr3::encode(b,offset,prefix,strong);
      } catch(const std::runtime_error &err) {
      }
      auto zip=baseline.get();
      kind=zip.size()<rest.size()?1:2;
      if(!packet.empty() && packet.size()<std::min(zip.size(),rest.size()))kind=3;
      add(out,kind==3?packet:kind==1?zip:rest);
      return out;
    }
    if(type(name)=="ARW" || type(name)=="NEF" || type(name)=="RAF"){
      try{
        auto coded=camera08::compress(b,type(name),offset,prefix,strong,longFuji);
        if(coded.size()<rest.size()){
          kind=3;add(out,coded);return out;
        }
      }catch(const std::runtime_error &err){
      }
    }
    auto compressed=deflateBytes(rest);
    kind=compressed.size()<rest.size()?1:2;
    add(out,kind==1?compressed:rest);
    return out;
  }
  ByteVec expand(const ByteVec &b) const {
    if(!kind)return restore(b);
    if(kind==3 && cr3::packet(rd(b,prefix))){
      check(type(name)=="CR3");
      return cr3::decode(b,prefix,offset,original);
    }
    ByteVec rest;
    if(kind==3)rest=camera08::expand(b,prefix,offset,original);
    else if(kind==1)rest=inflateBytes(b,prefix,b.size()-prefix,original-prefix);
    else {check(b.size()==original);append(rest,b,prefix,original-prefix);}
    ByteVec raw;
    append(raw,rest,0,offset);append(raw,b,0,prefix);append(raw,rest,offset,rest.size()-offset);
    return raw;
  }
};
inline bool wrapped(const ByteVec &b) {
  return b.size()>FIXED && (std::equal(marker.begin(),marker.end(),b.end()-40) ||
         std::equal(withSides.begin(),withSides.end(),b.end()-40));
}
} // namespace rawarc
