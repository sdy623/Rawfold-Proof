#pragma once
#include "guide.hpp"

// Luma in JPEG storage coordinates. This predictor never mutates or
// re-encodes the camera preview. No EXIF rotation or colour management.
namespace cr3jpeg {
struct Image {
  int w,h;
  ByteVec y;
  Image(const ByteVec& source,size_t offset,size_t length) {
    check(length<=96u*1024*1024);
    ByteVec jpg;
    append(jpg,source,offset,length);
    camera::Frame frame(jpg,camera::Frame::Geometry::Aligned422);
    w=frame.width;h=frame.height;
    y.resize(size_t(w)*h);
    const int across=w/16;
    int dc=0;
    frame.walk<false,true>(nullptr,nullptr,[&](int m,int i,int* v) {
      if(i>=2)return;
      dc+=v[0];check(dc>=-2048 && dc<=2048);
      v[0]=dc;
      const int row=(m/across)*8,col=(m%across)*16+i*8;
      guide::idct(v,jpg.data()+7,y.data()+row*w+col,w);
    });
  }
  int at(int x,int row) const {
    return y[std::clamp(row,0,h-1)*w+std::clamp(x,0,w-1)];
  }
};
} // namespace cr3jpeg
