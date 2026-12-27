#pragma once
#include "cr3_layout.hpp"
#include "cr3_jpeg.hpp"
#include "cr3_coeff.hpp"

// JPEG luma is side information, already present in the file. None of these
// values are used as reconstructed sensor samples or as quantization steps.
namespace cr3 {
struct WaveJPEG {
  struct Tile {
    U pitch=0;
    std::vector<int16_t> image;
  };
  // Packet 10 samples a shared 2x2 cell. Packet 11 uses the physical
  // sample position of each of the four phases (not the RGB channel ID).
  bool phased;
  std::array<Tile,8> tiles;
  // Interleaved 5/3 decomposition. Even positions retain low pass samples,
  // odd positions retain details, so all three scales fit in a single plane.
  static void lift(int16_t* p,U n,U d) {
    for(U x=d;x<n;x+=2*d)
      p[x]-=(p[x-d]+p[x+d<n?x+d:x-d])>>1;
    for(U x=0;x<n;x+=2*d)
      p[x]+=(p[x?x-d:d]+p[x+d]+2)>>2;
  }
  WaveJPEG(const cr3jpeg::Image& im,const cr3layout::Track& t,int dx,int dy,bool phases):
      phased(phases) {
    check(t.levels==3 && t.width && t.height && t.tile_width && t.tile_width<=t.width &&
          t.height==t.tile_height && t.width<=2*t.tile_width && t.width<=16000 && t.height<=12000 &&
          uint64_t(t.width)*t.height<=50000000 && dx>=0 && dy>=0 &&
          int64_t(dx)+im.w<=t.width && int64_t(dy)+im.h<=t.height);
    neural::parallel([&](U slot){
      U k=slot%2,phase=slot/2;
      if(phase>=(phased?4u:1u) || k*t.tile_width>=t.width)return;
      Tile& tile=tiles[slot];
      // Horizontal boundaries overlap in v1; include real neighbouring luma
      // where possible, not a wrap or a discontinuity at the tile split.
      const U w=tile.pitch=(std::min(t.tile_width,t.width-k*t.tile_width)/2+39)&~7u;
      const U h=(t.height/2+7)&~7u;
      auto& a=tile.image;
      a.resize(w*h);
      for(U y=0;y<h;y++) {
        const int iy=int(2*y)-dy;
        for(U x=0;x<w;x++) {
          const int ix=int(k*t.tile_width+2*x)-32-dx;
          if(!phased) {
            a[y*w+x]=(im.at(ix,iy)+im.at(ix+1,iy)+im.at(ix,iy+1)+im.at(ix+1,iy+1)+1)/2;
          } else {
            // Separable [1 2 1] kernel, in twice-luma units like ID 10.
            int px=ix+int(phase&1),py=iy+int(phase>>1);
            auto row=[&](int r){return im.at(px-1,r)+2*im.at(px,r)+im.at(px+1,r);};
            a[y*w+x]=(row(py-1)+2*row(py)+row(py+1)+4)>>3;
          }
        }
      }
      for(U d:{1u,2u,4u}) {
        // Visit columns in contiguous spans, avoiding large strided loads.
        for(U y=d;y<h;y+=2*d) {
          auto r=a.data()+y*w;
          const auto up=r-d*w,down=y+d<h?r+d*w:up;
          for(U x=0;x<w;x+=d)r[x]-=(up[x]+down[x])>>1;
        }
        for(U y=0;y<h;y+=2*d) {
          auto r=a.data()+y*w;
          const auto down=r+d*w,up=y?r-d*w:down;
          for(U x=0;x<w;x+=d)r[x]+=(up[x]+down[x]+2)>>2;
        }
        for(U y=0;y<h;y+=d)lift(a.data()+y*w,w,d);
      }
    });
  }
};

struct WaveHint {
  const int16_t* p;
  U step,pitch;
  bool ll;
  U magnitude=0,polarity=0;
  U mode=3;
  std::vector<Counts> levels,signs;
  WaveHint(const WaveJPEG& image,const cr3layout::Band& band,U w,U h):
    ll(!band.band),levels(64*4*22*6),signs(27*3*4*11) {
    check(band.band<=9 && band.tile<2 && band.plane<4 && w && h);
    auto& tile=image.tiles[band.tile+(image.phased?2*band.plane:0)];
    U kind=ll?0:1+(band.band-1)%3;
    step=ll?8:8>>((band.band-1)/3);
    pitch=step*tile.pitch;
    bool high=kind==1 || kind==3;
    U x0=16+(high?step/2:0)-(high && band.tile?step:0);
    U start=x0+(kind>=2?pitch/2:0);
    check(x0+uint64_t(w-1)*step<tile.pitch &&
          start+uint64_t(h-1)*pitch+uint64_t(w-1)*step<tile.image.size());
    p=tile.image.data()+start;
  }
  void sample(U x,U y) {
    const auto cur=p+x*step+y*pitch;
    int j=*cur;
    if(ll) {
      int l=x?*(cur-step):0,t=y?*(cur-pitch):0;
      j-=x && y ? std::clamp(l+t-*(cur-pitch-step),std::min(l,t),std::max(l,t)) : (x?l:t);
    }
    magnitude=std::min(5,(bits(std::abs(j))+1)/2);
    polarity=5+side(j)*int(magnitude);
  }
  template<class C> U blend(C& io,Counts& base,Counts& fine,U v) {
    // Smooth each new context with its no-JPEG parent. Adapt both using
    // only past symbols; sparse contexts must not force a 50/50 estimate.
    U p=((fine.ones-1)*4096+16*base.probability()+(fine.total+14)/2)/(fine.total+14);
    U b=io.bit(v,std::clamp(p,1u,4095u));
    fine.observe(b);return base.observe(b);
  }
  template<class C> U length(C& io,Counts& base,U v,U scale,U rel,U n) {
    if(!(mode&2))return base.bit(io,v);
    auto& fine=levels[((scale*4+rel)*22+n)*6+magnitude];
    return blend(io,base,fine,v);
  }
  template<class C> U sign(C& io,Counts& base,U v,U ctx,U bucket,U strength) {
    if(!(mode&1))return base.bit(io,v);
    auto& fine=signs[((ctx*3+bucket)*4+strength)*11+polarity];
    return blend(io,base,fine,v);
  }
};
template<class C> void coeffJPEG(C& io,std::vector<int32_t>& a,U w,U h,
                                const cr3layout::Band& band,const int32_t* guide,const WaveJPEG& image) {
  WaveHint hint(image,band,w,h);
  coefficients(io,a,w,h,!band.band,guide,&hint);
}
} // namespace cr3
