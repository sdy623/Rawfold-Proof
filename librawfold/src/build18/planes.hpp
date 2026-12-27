#pragma once
#include "codec.hpp"

// Independent even-aligned bands. Within a band G1 -> G2 -> R -> B;
// no reference crosses the band, even when a guide looks down or right.
namespace planes {
using namespace canon;
constexpr int Wp=2960;
inline int wrap(int x){return ((x+16384)&32767)-16384;}
struct Band {
  int rows,area;
  std::vector<int16_t> a;
  explicit Band(int r):rows(r),area(Wp*r),a(area*4){}
  // The lifted variant codes average(G1,G2), G2-G1, R-average, B-average.
  void layout(Pixel *pix,bool lift,bool inverse) {
    for(int i=0;i<area;i++) {
      int j=i*2+(i/Wp)*2*Wp;
      int r,g,k,b;
      if(!inverse) {
        r=pix[j];g=pix[j+1];k=pix[j+2*Wp];b=pix[j+2*Wp+1];
        if(lift){k-=g;g+=k>>1;r-=g;b-=g;}
        a[i]=g;a[area+i]=k;a[2*area+i]=r;a[3*area+i]=b;
      } else {
        g=a[i];k=a[area+i];r=a[2*area+i];b=a[3*area+i];
        if(lift){r+=g;b+=g;g-=k>>1;k+=g;}
        check(U(r)<16384 && U(g)<16384 && U(k)<16384 && U(b)<16384);
        pix[j]=r;pix[j+1]=g;pix[j+2*Wp]=k;pix[j+2*Wp+1]=b;
      }
    }
  }
  int guide(int i,int c) const {
    int l,r,u,d;
    if(c==1) { l=a[i-1]; r=a[i+Wp]; u=a[i]; d=a[i+Wp-1]; }
    else if(c==2) { l=a[i-1];r=a[i];u=a[area+i-Wp];d=a[area+i]; }
    else { l=a[area+i];r=a[area+i+1];u=a[i];d=a[i+Wp]; }
    int h=std::abs(l-r),v=std::abs(u-d);
    return h>2*v+32 ? (u+d)/2 : v>2*h+32 ? (l+r)/2 : (l+r+u+d)/4;
  }
  template<bool Decode,class Symbol>
  void code(U mode,Symbol symbol) {
    for(int c=0;c<4;c++) {
      auto p=a.data()+area*c;
      bool guided=(mode==18 && c==1) || (mode>=19 && mode!=20 && c>0);
      std::vector<int> err(Wp);
      for(int y=0;y<rows;y++) {
        int prev=0,smooth=0;
        for(int x=0;x<Wp;x++) {
          int i=y*Wp+x;
          int l=x?p[i-1]:y?p[i-Wp]:0,u=y?p[i-Wp]:l,ul=(x&&y)?p[i-Wp-1]:l;
          int grad=std::abs(l-ul)+std::abs(u-ul);
          int pred=std::clamp(l+u-ul,std::min(l,u),std::max(l,u));
          if(guided && y>=2 && y+1<rows && x>=2 && x+1<Wp) {
            int g=guide(i,c),gw=guide(i-1,c),gn=guide(i-Wp,c);
            // Local colour-difference with slope bounded to [1/4, 2].
            int gain=c==1 ? 256 : std::clamp((std::max(0,l+u-4096)+256)*256/
                                             (std::max(0,gw+gn-4096)+256),64,512);
            int estimate=(l+u)/2+(2*g-gw-gn)*gain/512;
            if(g<14800 && std::max(l,u)<14800)
              pred=(pred+3*estimate)/4;
          }
          U ctx=std::min<int>(NC-1,bits(mode>=21 ?
                  (grad+2*(prev+err[x])+smooth)/3 : grad/2+prev+err[x]));
          int residual=symbol(ctx,Decode?0:wrap(int(p[i])-pred));
          if constexpr(Decode)p[i]=int16_t(wrap(pred+residual));
          prev=err[x]=std::abs(residual);smooth=(3*smooth+prev+2)>>2;
        }
      }
    }
  }
};
struct Low {
  U ones[NC][12]{},total[NC][12]{};
  void count(const Record &r){
    U k=lowBits(r.tok);
    if(k) {ones[r.ctx][k]+=r.low>>(k-1);++total[r.ctx][k];}
  }
  void write(ByteVec &v) {
    for(U c=0;c<NC;c++)for(U k=1;k<12;k++) {
      U &f=ones[c][k];
      f=U((uint64_t(f+1)*4096+(total[c][k]+2)/2)/(total[c][k]+2));
      f=std::clamp(f,1u,4095u);put(v,f,2);
    }
  }
  void read(const ByteVec &b,size_t &p,size_t end) {
    for(auto &row:ones)for(U k=1;k<12;k++){
      check(p+2<=end);row[k]=rd(b,p,2);p+=2;check(row[k]>0 && row[k]<4096);
    }
  }
  void push(RansWrite &out,const Record &r,const Model &m) const {
    U k=lowBits(r.tok);
    if(k) {
      U tail=k-1;
      if(tail) {out.shrink(SCALE>>tail);out.x=(out.x<<tail)+(r.low&((1u<<tail)-1));}
      U q=ones[r.ctx][k],start=(r.low>>tail)?SCALE-q:0,f=start?q:SCALE-q;
      out.shrink(f);out.x=out.x/f*SCALE+out.x%f+start;
    }
    U f=m.f[r.ctx][r.tok];out.shrink(f);out.x=out.x/f*SCALE+out.x%f+m.base[r.ctx][r.tok];
  }
  U pop(RansRead &in,U c,const Model &m) const {
    U rem=in.x&4095,t=m.sym[c][rem],k=lowBits(t);
    in.x=(in.x>>12)*m.f[c][t]+rem-m.base[c][t];in.refill();
    if(!k)return t;
    U q=ones[c][k],z=SCALE-q,r=in.x&4095,bit=r>=z;
    in.x=(in.x>>12)*(bit?q:z)+r-(bit?z:0);in.refill();
    U low=(bit<<(k-1))+(in.x&((1u<<(k-1))-1));
    in.x>>=k-1;in.refill();
    return ((t-8*k)<<k)+low;
  }
};
inline ByteVec encode(Pixels &pix,U mode) {
  std::future<ByteVec> jobs[BANDS];
  for(int k=0;k<BANDS;k++)jobs[k]=std::async(std::launch::async,[&,k]{
    int first=line(k,1975);
    Band band(line(k+1,1975)-first);band.layout(pix.data()+first*4*Wp,mode==20,false);
    Model m; Low low;std::vector<Record> rec;rec.reserve(band.a.size());
    band.code<false>(mode,[&](U c,int d){
      U l,t=split(d<0?-2*d-1:2*d,l);++m.f[c][t];
      rec.push_back({uint16_t(l),uint8_t(c),uint8_t(t)});
      if(mode==22)low.count(rec.back());
      return d;
    });
    ByteVec v;
    for(auto &row:m.f) {allocate(row,SCALE);for(U f:row)put(v,f,2);}
    m.build();
    if(mode==22)low.write(v);
    RansWrite out;
    for(size_t j=rec.size();j--;) {
      if(mode==22)low.push(out,rec[j],m);else out.push(rec[j],m);
    }
    add(v,out.finish());return v;
  });
  ByteVec result;
  for(auto &job:jobs){auto v=job.get();put(result,v.size());add(result,v);}
  return result;
}
inline Pixels decode(const ByteVec &b,size_t p,size_t end,U mode) {
  Pixels result(5920*3950);
  std::future<void> jobs[BANDS];
  for(int k=0;k<BANDS;k++){
    check(p+4<=end);U n=rd(b,p);p+=4;
    check(n>=NC*NS*2+4 && p+n<=end);
    jobs[k]=std::async(std::launch::async,[&,k,start=p,stop=p+n]{
      int first=line(k,1975);
      Band band(line(k+1,1975)-first);
      Model m;Low low;
      size_t q=start;
      for(auto &row:m.f)for(auto &f:row){f=rd(b,q,2);q+=2;}
      m.build();if(mode==22)low.read(b,q,stop);
      check(q+4<=stop);
      RansRead in(b,q,stop);
      band.code<true>(mode,[&](U c,int){
        int z=mode==22 ? low.pop(in,c,m) : in.pop(c,m);
        return (z>>1)^-(z&1);
      });
      check(in.x==LOW && in.p==q);
      band.layout(result.data()+first*4*Wp,mode==20,true);
    });
    p+=n;
  }
  check(p==end);for(auto &job:jobs)job.get();return result;
}
} // namespace planes
