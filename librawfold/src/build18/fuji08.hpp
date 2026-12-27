#pragma once
// Fuji IS lossless, 14-bit X-Trans, 768-wide strips. We only translate
// the residual representation. The lattice, edge cells, unused final
// bits and all trailing alignment bytes must be reproduced literally.
namespace is14 {
struct Rice {
  U total=256,n=1;
  U width()const{return total?bits((total-1)/n):0;}
  void observe(U v){
    total+=(v+1)>>1;
    if(n==64){total/=2;n/=2;}
    n++;
  }
};
struct Source {
  const ByteVec &b;size_t at,end;
  U buffer=0,n=0;
  Stream ans;
  U read(U k){
    while(n<k){check(at<end,"RAF short strip");buffer=(buffer<<8)|b[at++];n+=8;}
    n-=k;return (buffer>>n)&((1u<<k)-1);
  }
  U transfer(U k,U ctx) {
    U q=0;
    while(!read(1))check(++q<=41,"RAF unary");
    U v=q==41?1+read(14):(q<<k)+read(k);
    check(v<16384 && ((v>>k)>=41)==(q==41),"RAF Rice range");
    ans.emit(ctx,v);return v;
  }
  ByteVec finish(){
    check(end-at<=256,"RAF unconsumed strip");
    ByteVec block;
    put(block,n,1);put(block,read(n),1);put(block,U(end-at),2);
    append(block,b,at,end-at);add(block,ans.finish());return block;
  }
};
struct Sink {
  Input ans;ByteVec b;
  U buffer=0,n=0;
  explicit Sink(const ByteVec &a,size_t at,size_t end):ans(a,at,end){}
  void write(U v,U k){
    buffer=(buffer<<k)|v;n+=k;
    while(n>=8){n-=8;b.push_back(uint8_t(buffer>>n));}
  }
  U transfer(U k,U ctx){
    U v=ans.get(ctx);check(v<16384);
    U q=v>>k,zeros=std::min(q,41u);
    while(zeros>15){write(0,16);zeros-=16;}
    write(1,zeros+1);
    if(q>=41)write(v-1,14);else write(v&((1u<<k)-1),k);
    return v;
  }
};
inline int bucket(int d){
  U x=std::abs(d);int m=(x>0)+(x>=18)+(x>=67)+(x>=276);
  return d<0?-m:m;
}
struct Channel {
  std::array<int,514> older{},prev{},row{};
  void advance(){
    older=prev;prev=row;
    row[0]=prev[1];row[513]=prev[512];
  }
};
template<class IO> void process(IO& io,U groups) {
  Rice state[3][2][41];
  Channel planes[3];
  // Each pair processes two colour lines. Two mask bits indicate
  // which alternating even positions are coded rather than inferred.
  constexpr U mask[6][2]={{0,3},{3,0},{2,0},{3,1},{1,3},{0,2}};
  for(U y=0;y<groups;y++)for(U j=0;j<6;j++){
    Channel* cs[]={&planes[j%2],&planes[j%2+1]};
    auto sample=[&](int side,int x){
      auto &c=*cs[side];int i=x+1;
      int a=c.prev[i-1],b=c.prev[i],d=c.prev[i+1],f=c.older[i],sign,pred;
      if(x&1){
        int l=c.row[i-1],r=c.row[i+1];
        sign=9*bucket(b-a)+bucket(a-l);
        pred=(b<std::min(a,d)||b>std::max(a,d))?(2*b+l+r)/4:(l+r)/2;
      } else {
        int A=std::abs(a-b),D=std::abs(d-b),F=std::abs(f-b);
        int pair=A>std::max(D,F)?f+d:D>std::max(A,F)?a+f:a+d;
        pred=(2*b+pair)/4;
        if(!(mask[j][side]&(1<<((x/2)&1)))){c.row[i]=pred;return;}
        sign=9*bucket(b-f)+bucket(a-b);
      }
      Rice &r=state[j%3][x&1][std::abs(sign)];
      U k=r.width();
      U v=io.transfer(k,std::min(k,13u));
      r.observe(v);
      c.row[i]=(pred+(sign<0?-1:1)*unzig(v))&16383;
    };
    for(int x=0;x<520;x+=2){
      if(x<512){sample(0,x);sample(1,x);}
      if(x>=8){sample(0,x-7);sample(1,x-7);}
    }
    cs[0]->advance();cs[1]->advance();
  }
}
inline U verify(const Strip&s,const ByteVec&b,size_t p) {
  check(be(b,p,4)==0x49530110 && b.at(p+4)==14 && be(b,p+5,2)==s.h && be(b,p+9,2)==s.w);
  U n=b.at(p+13);
  check(n==(s.w+767)/768 && n<=16 && be(b,p+7,2)==768*n && be(b,p+11,2)==768
        && be(b,p+14,2)*6==s.h);
  return n;
}
template<bool decode> ByteVec convert(const Strip&s,const ByteVec&b,size_t begin){
  const U n=verify(s,b,begin),head=16+((4*n+15)&~15);
  size_t at=begin+head,orig=head;
  std::vector<std::future<ByteVec>>jobs;
  for(U j=0;j<n;j++){
    U length=be(b,begin+16+4*j,4);orig+=length;
    check(length>0 && orig<=s.len);
    size_t stop=at+length;
    if(decode){U m=rd(b,at);at+=4;stop=at+m;}
    check(stop<=b.size() && stop>at);
    jobs.push_back(std::async(std::launch::async,[&b,at,stop,&s,length]{
      if constexpr(decode){
        U tail=rd(b,at+2,2);check(tail<=256 && at+4+tail+NC*NS*2+4<=stop);
        Sink sink(b,at+4+tail,stop);
        process(sink,s.h/6);sink.ans.finish();
        U pad=b[at];check(pad<=7 && b[at+1]<(1u<<pad));
        sink.write(b[at+1],pad);
        append(sink.b,b,at+4,tail);
        check(sink.n==0 && sink.b.size()==length);
        return std::move(sink.b);
      }else{
        Source src{b,at,stop};src.ans.seq.reserve(s.h*768);
        process(src,s.h/6);return src.finish();
      }
    }));
    at=stop;
  }
  check(orig==s.len && (!decode||at==b.size()));
  ByteVec out;append(out,b,begin,head);
  for(auto&job:jobs){
    auto data=job.get();if(!decode)put(out,U(data.size()));add(out,data);
  }
  return out;
}
} // namespace is14
