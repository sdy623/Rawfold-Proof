#pragma once
#include "codec.hpp"
#include <jxl/encode_cxx.h>
#include <jxl/decode_cxx.h>
#include <jxl/thread_parallel_runner_cxx.h>
namespace xl {
inline void encok(JxlEncoderStatus s) { check(s == JXL_ENC_SUCCESS, "libjxl encoder error"); }
inline void decok(JxlDecoderStatus s) { check(s == JXL_DEC_SUCCESS, "libjxl decoder error"); }
// JPEG bitstream reconstruction experiment, separate from Bayer JXL.
inline ByteVec jpeg(const ByteVec &in,bool reverse) {
  auto pool=JxlThreadParallelRunnerMake(nullptr,8);
  check(bool(pool));
  if(reverse) {
    auto decoder=JxlDecoderMake(nullptr);auto d=decoder.get();check(d);
    decok(JxlDecoderSetParallelRunner(d,JxlThreadParallelRunner,pool.get()));
    decok(JxlDecoderSubscribeEvents(d,JXL_DEC_JPEG_RECONSTRUCTION|JXL_DEC_FULL_IMAGE));
    decok(JxlDecoderSetInput(d,in.data(),in.size()));JxlDecoderCloseInput(d);
    check(JxlDecoderProcessInput(d)==JXL_DEC_JPEG_RECONSTRUCTION,"No JPEG reconstruction metadata");
    ByteVec result(16<<20);
    decok(JxlDecoderSetJPEGBuffer(d,result.data(),result.size()));
    check(JxlDecoderProcessInput(d)==JXL_DEC_FULL_IMAGE);
    result.resize(result.size()-JxlDecoderReleaseJPEGBuffer(d));
    decok(JxlDecoderProcessInput(d));
    return result;
  }
  auto encoder=JxlEncoderMake(nullptr);auto e=encoder.get();check(e);
  encok(JxlEncoderSetParallelRunner(e,JxlThreadParallelRunner,pool.get()));
  encok(JxlEncoderStoreJPEGMetadata(e,JXL_TRUE));
  auto frame=JxlEncoderFrameSettingsCreate(e,nullptr);check(frame);
  encok(JxlEncoderAddJPEGFrame(frame,in.data(),in.size()));
  JxlEncoderCloseInput(e);
  ByteVec result(16<<20);
  auto ptr=result.data();size_t room=result.size();
  encok(JxlEncoderProcessOutput(e,&ptr,&room));
  result.resize(result.size()-room);
  check(jpeg(result,true)==in,"JPEG round-trip mismatch");
  return result;
}
inline const JxlPixelFormat fmt = {1, JXL_TYPE_UINT16, JXL_NATIVE_ENDIAN, 0};
inline ByteVec compress(const Pixels &v, U w, U h, int effort) {
  check(size_t(w) * h == v.size());
  auto pool = JxlThreadParallelRunnerMake(nullptr, 8);
  auto enc = JxlEncoderMake(nullptr);
  auto e = enc.get();
  check(e && pool);
  encok(JxlEncoderSetParallelRunner(e, JxlThreadParallelRunner, pool.get()));
  JxlBasicInfo i;
  JxlEncoderInitBasicInfo(&i);
  i.xsize = w;
  i.ysize = h;
  i.bits_per_sample = 16;
  i.num_color_channels = 1;
  i.uses_original_profile = JXL_TRUE;
  encok(JxlEncoderSetBasicInfo(e, &i));
  JxlColorEncoding col;
  JxlColorEncodingSetToLinearSRGB(&col, JXL_TRUE);
  encok(JxlEncoderSetColorEncoding(e, &col));
  auto s = JxlEncoderFrameSettingsCreate(e, nullptr);
  check(s);
  encok(JxlEncoderSetFrameLossless(s, JXL_TRUE));
  encok(JxlEncoderFrameSettingsSetOption(s, JXL_ENC_FRAME_SETTING_EFFORT, effort));
  encok(JxlEncoderAddImageFrame(s, &fmt, v.data(), v.size() * 2));
  JxlEncoderCloseInput(e);
  ByteVec b(v.size() * 2);
  size_t used = 0;
  for (;;) {
    auto ptr = b.data() + used;
    size_t room = b.size() - used;
    auto st = JxlEncoderProcessOutput(e, &ptr, &room);
    used = ptr - b.data();
    if (st == JXL_ENC_SUCCESS)
      break;
    check(st == JXL_ENC_NEED_MORE_OUTPUT && b.size() < 120u * 1024 * 1024, "libjxl output error");
    b.resize(b.size() + (4 << 20));
  }
  b.resize(used);
  return b;
}
inline Pixels decompress(const uint8_t *p, size_t n, U w, U h) {
  check(w && h && uint64_t(w) * h <= 64000000);
  auto pool = JxlThreadParallelRunnerMake(nullptr, 8);
  auto dec = JxlDecoderMake(nullptr);
  auto d = dec.get();
  check(d && pool);
  decok(JxlDecoderSetParallelRunner(d, JxlThreadParallelRunner, pool.get()));
  decok(JxlDecoderSubscribeEvents(d, JXL_DEC_BASIC_INFO | JXL_DEC_FULL_IMAGE));
  decok(JxlDecoderSetInput(d, p, n));
  JxlDecoderCloseInput(d);
  check(JxlDecoderProcessInput(d) == JXL_DEC_BASIC_INFO, "Missing JXL header");
  JxlBasicInfo i;
  decok(JxlDecoderGetBasicInfo(d, &i));
  check(i.xsize == w && i.ysize == h && i.num_color_channels == 1 && i.bits_per_sample == 16 &&
            !i.exponent_bits_per_sample && !i.num_extra_channels && !i.have_animation &&
            i.uses_original_profile,
        "Invalid JXL mosaic");
  check(JxlDecoderProcessInput(d) == JXL_DEC_NEED_IMAGE_OUT_BUFFER);
  Pixels result(w * h);
  decok(JxlDecoderSetImageOutBuffer(d, &fmt, result.data(), result.size() * 2));
  check(JxlDecoderProcessInput(d) == JXL_DEC_FULL_IMAGE &&
            JxlDecoderProcessInput(d) == JXL_DEC_SUCCESS,
        "JXL decode failed");
  return result;
}
// Modes: intact mosaic, stacked Bayer planes, green-guided deltas, reversible local decorrelation.
inline Pixels layout(const Pixels &b, U w, U h, int mode, bool inverse) {
  if (!mode)
    return b;
  check(w % 2 == 0 && h % 2 == 0 && b.size() == w * h);
  Pixels z(b.size());
  U area = w * h / 4;
  for (U y = 0; y < h; y += 2)
    for (U x = 0; x < w; x += 2) {
      U p = y * w + x, j = y / 2 * (w / 2) + x / 2;
      int r, g, k, a;
      if (!inverse) {
        r = b[p];
        g = b[p + 1];
        k = b[p + w];
        a = b[p + w + 1];
        if (mode == 2) {
          r -= (g + k) / 2 - 16384;
          a -= (g + k) / 2 - 16384;
          k -= g - 16384;
        }
        if (mode == 3) {
          int avg = (g + k) / 2;
          r -= avg - 16384;
          a -= avg - 16384;
          k -= g - 16384;
          g = avg;
        }
        z[j] = r;
        z[j + area] = g;
        z[j + 2 * area] = k;
        z[j + 3 * area] = a;
      } else {
        r = b[j];
        g = b[j + area];
        k = b[j + 2 * area];
        a = b[j + 3 * area];
        if (mode == 2) {
          k += g - 16384;
          r += (g + k) / 2 - 16384;
          a += (g + k) / 2 - 16384;
        }
        if (mode == 3) {
          r += g - 16384;
          a += g - 16384;
          k -= 16384;
          g -= (k + 32768) / 2 - 16384;
          k += g;
        }
        z[p] = r;
        z[p + 1] = g;
        z[p + w] = k;
        z[p + w + 1] = a;
      }
    }
  return z;
}
} // namespace xl
