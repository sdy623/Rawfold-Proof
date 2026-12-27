// CR2C v1. All multibyte container integers are little endian.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <future>
#include <stdexcept>
#include <vector>
#include <zlib.h>

using ByteVec = std::vector<uint8_t>;
using Pixel = uint16_t;
using Pixels = std::vector<Pixel>;
using U = uint32_t;
inline void check(bool ok, const char *msg = "Malformed or damaged data") {
  if (!ok)
    throw std::runtime_error(msg);
}
inline U rd(const ByteVec &b, size_t p, int n = 4) {
  check(p <= b.size() && b.size() - p >= size_t(n));
  U v = 0;
  for (int i = 0; i < n; i++)
    v |= U(b[p + i]) << (8 * i);
  return v;
}
inline void put(ByteVec &b, U v, int n = 4) {
  for (int i = 0; i < n; i++)
    b.push_back(uint8_t(v >> (8 * i)));
}
inline void append(ByteVec &b, const ByteVec &x, size_t p, size_t len) {
  check(p <= x.size() && len <= x.size() - p);
  b.insert(b.end(), x.begin() + p, x.begin() + p + len);
}
inline void add(ByteVec &b, const ByteVec &x) { append(b, x, 0, x.size()); }
inline int bits(U x) { return x ? 32 - __builtin_clz(x) : 0; }
inline ByteVec deflateBytes(const ByteVec &b) {
  uLongf n = compressBound(b.size());
  ByteVec dst(n);
  check(compress2(dst.data(), &n, b.data(), b.size(), 6) == Z_OK, "deflate error");
  dst.resize(n);
  return dst;
}
inline ByteVec inflateBytes(const ByteVec &b, size_t p, size_t len, U n) {
  check(p <= b.size() && len <= b.size() - p && n <= 96u * 1024 * 1024);
  ByteVec dst(n);
  uLongf out = n;
  uLong src = len;
  check(uncompress2(dst.data(), &out, b.data() + p, &src) == Z_OK && out == n && src == len,
        "deflate data damaged");
  return dst;
}
#include "noise.hpp"
namespace canon {
// v1 legacy path for the two-component 14-bit 5D III stream.
// SOF3 2960 pairs x 3950. Prediction uses the JPEG frame width, while
// neighbouring samples for the secondary codec use Canon's half-width slices.
constexpr int W = 2960, H = 3950, N = W * 2 * H, BANDS = 8;
constexpr uint8_t hdr[] = {0xff, 0xd8, 0xff, 0xc4, 0,  0x42, 0,    0,    1,    4,  2,  3,  1,  1,
                           1,    1,    1,    0,    0,  0,    0,    0,    0,    6,  4,  8,  5,  7,
                           3,    9,    0,    10,   2,  1,    12,   11,   13,   14, 1,  0,  1,  4,
                           2,    3,    1,    1,    1,  1,    1,    0,    0,    0,  0,  0,  0,  6,
                           4,    8,    5,    7,    3,  9,    0,    10,   2,    1,  12, 11, 13, 14,
                           0xff, 0xc3, 0,    14,   14, 0x0f, 0x6e, 0x0b, 0x90, 2,  1,  17, 0,  2,
                           17,   0,    0xff, 0xda, 0,  10,   2,    1,    0,    2,  16, 1,  0,  0};
static_assert(sizeof(hdr) == 98);
struct Huff {
  struct Code {
    U val, len;
  };
  std::array<Code, 15> enc{};
  std::array<Code, 1024> dec{};
  Huff() {
    int p = 23;
    U v = 0;
    for (U n = 1; n <= 10; n++, v <<= 1)
      for (int i = 0; i < hdr[6 + n]; i++, v++) {
        U k = hdr[p++];
        enc[k] = {v, n};
        for (U j = v << (10 - n); j < ((v + 1) << (10 - n)); j++)
          dec[j] = {k, n};
      }
  }
};
inline const Huff table{};
inline Pixels unpack(const ByteVec &b, size_t start, size_t end, U &pad) {
  check(start < end && end <= b.size());
  Pixels a(N);
  U pool = 0;
  int left = 0;
  size_t p = start;
  for (int i = 0; i < N; i++) {
    while (left < 24) {
      U c = 0;
      if (p < end) {
        c = b[p++];
        if (c == 255) {
          check(p < end && b[p] == 0, "Bad JPEG stuffing");
          ++p;
        }
      } else {
        check(p < end + 3);
        ++p;
      }
      pool = (pool << 8) | c;
      left += 8;
    }
    auto code = table.dec[(pool >> (left - 10)) & 1023];
    check(code.len != 0, "Invalid Huffman code");
    left -= code.len;
    int n = code.val;
    left -= n;
    int v = (pool >> left) & ((1u << n) - 1);
    int diff = (n && v < (1 << (n - 1))) ? v - ((1 << n) - 1) : v;
    int pred = (i % (W * 2) >= 2) ? a[i - 2] : (i >= 2 * W ? a[i - 2 * W] : 8192);
    int sample = pred + diff;
    check(unsigned(sample) < 16384, "Unexpected 14-bit sample");
    a[i] = Pixel(sample);
  }
  check(p >= end);
  pool >>= int(p - end) * 8;
  left -= int(p - end) * 8;
  check(p >= end && left >= 0 && left < 8, "Unexpected raw scan length");
  pad = pool & ((1u << left) - 1);
  return a;
}
inline ByteVec repack(const Pixels &a, U pad) {
  ByteVec dst;
  dst.reserve(36 << 20);
  U pool = 0;
  int left = 0;
  auto emit = [&](U c) {
    dst.push_back(uint8_t(c));
    if (uint8_t(c) == 255)
      dst.push_back(0);
  };
  for (int i = 0; i < N; i++) {
    int pred = (i % (W * 2) >= 2) ? a[i - 2] : (i >= 2 * W ? a[i - 2 * W] : 8192);
    int d = int(a[i]) - pred;
    int n = bits(std::abs(d));
    auto h = table.enc[n];
    pool = (pool << (h.len + n)) | (h.val << n) | (U(d - (d < 0)) & ((1u << n) - 1));
    left += h.len + n;
    while (left >= 8) {
      left -= 8;
      emit(pool >> left);
    }
  }
  if (left)
    emit((pool << (8 - left)) | pad);
  return dst;
}

// Static context models. Split a residual into a small token and equiprobable
// low bits. The same rANS state stores both, in reverse symbol order.
constexpr U SCALE = 4096, LOW = 1 << 23, NS = 104, NC = 14;
struct Model {
  U f[NC][NS]{}, base[NC][NS]{};
  uint8_t sym[NC][SCALE]{};
  void normalize() {
    for (auto &row : f) {
      U total = 0, used = 0;
      for (U v : row) {
        total += v;
        used += v != 0;
      }
      if (!total) {
        row[0] = SCALE;
        continue;
      }
      U acc = 0, last = 0;
      for (U &v : row)
        if (v) {
          acc += v;
          U next = uint64_t(acc) * (SCALE - used) / total;
          v = next - last + 1;
          last = next;
        }
    }
  }
  void build() {
    for (U i = 0; i < NC; i++) {
      U sum = 0;
      for (U j = 0; j < NS; j++) {
        base[i][j] = sum;
        check(f[i][j] <= SCALE - sum);
        std::memset(sym[i] + sum, j, f[i][j]);
        sum += f[i][j];
      }
      check(sum == SCALE);
    }
  }
};
struct Record {
  uint16_t low;
  uint8_t ctx, tok;
};
inline U lowBits(U t) { return t < 16 ? 0 : (t >> 3) - 1; }
inline U split(U v, U &low) {
  int k = std::max(0, bits(v) - 4);
  low = v & ((1u << k) - 1);
  return (v >> k) + 8 * k;
}
struct RansWrite {
  ByteVec b;
  U x = LOW;
  inline void shrink(U f) {
    while (x >= f * (LOW / SCALE * 256)) {
      b.push_back(uint8_t(x));
      x >>= 8;
    }
  }
  void push(const Record &r, const Model &m) {
    U t = r.tok, k = lowBits(t);
    if (k) {
      shrink(SCALE >> k);
      x = (x << k) + r.low;
    }
    U f = m.f[r.ctx][t];
    shrink(f);
    x = (x / f) * SCALE + x % f + m.base[r.ctx][t];
  }
  ByteVec finish() {
    put(b, x);
    return std::move(b);
  }
};
struct RansRead {
  const ByteVec &b;
  size_t p, minp;
  U x;
  RansRead(const ByteVec &bb, size_t start, size_t end)
      : b(bb), p(end - 4), minp(start), x(rd(b, p)) {
    check(end >= start + 4 && x >= LOW && x < (LOW << 8));
  }
  inline void refill() {
    while (x < LOW) {
      check(p > minp);
      x = (x << 8) | b[--p];
    }
  }
  U pop(U c, const Model &m) {
    U rem = x & (SCALE - 1), t = m.sym[c][rem];
    x = (x >> 12) * m.f[c][t] + rem - m.base[c][t];
    refill();
    U k = lowBits(t), v = ((t - k * 8) << k) | (x & ((1u << k) - 1));
    x >>= k;
    refill();
    return v;
  }
};
// Fit per-band linear predictors on a subsample. Only the encoder uses
// floating point. Transmitted Q10 weights make decoding platform independent.
constexpr int K = 12, CL = 16;
struct Predictor {
  int W;
  const Noise *noise;
  int first;
  explicit Predictor(int width, const Noise *profile=nullptr,int row=0) : W(width),noise(profile),first(row) {}
  int w[CL][K]{};
  int features(const Pixel *a, int phase, int *f, int &grad, int x,int y) const {
    int l = a[-2], u = a[-2 * W], ul = a[-2 * W - 2], ur = a[-2 * W + 2], m = a[-W - 1];
    int west = a[-1], north = a[-W];
    f[0] = l - u;
    f[1] = ul - u;
    f[2] = ur - u;
    f[3] = a[-4] - l;
    f[4] = a[-4 * W] - u;
    f[5] = west - a[-3];
    f[6] = west - a[-2 * W - 1];
    f[7] = north - a[-W - 2];
    f[8] = north - a[-3 * W];
    f[9] = m - a[-W + 1];
    f[10] = m - a[-3 * W - 1];
    f[11] = m - a[-W - 3];
    grad = std::abs(l - ul) + std::abs(u - ul) + std::abs(u - ur) + std::abs(f[5]) + std::abs(f[8]);
    if(noise && x>=122 && x<5918 && y+first>=80 && std::max(l,u)<14800) {
      int s=noise->scale(phase^((first&1)*2),(l+u)/2);
      if(s) return phase*4+(grad>=6*s)+(grad>=12*s)+(grad>=36*s);
    }
    return phase * 4 + (grad >= 75) + (grad >= 250) + (grad >= 900);
  }
  void learn(const Pixel *a, int rows) {
    double stats[CL][K][K + 1]{};
    for (int y = 4; y < rows; y++)
      for (int x = 4 + (y * 13 % 23); x < W - 2; x += 23) {
        auto p = a + y * W + x;
        int f[K + 1], grad;
        int c = features(p, 2 * (y & 1) + (x & 1), f, grad,x,y);
        f[K] = p[0] - p[-2 * W];
        for (int j = 0; j < K; j++)
          for (int k = 0; k <= K; k++)
            stats[c][j][k] += double(f[j]) * f[k];
      }
    for (int c = 0; c < CL; c++) {
      auto &m = stats[c];
      for (int j = 0; j < K; j++)
        m[j][j] += 10000;
      for (int j = 0; j < K; j++) {
        double d = m[j][j];
        for (int k = j; k <= K; k++)
          m[j][k] /= d;
        for (int i = 0; i < K; i++)
          if (i != j) {
            double z = m[i][j];
            for (int k = j; k <= K; k++)
              m[i][k] -= z * m[j][k];
          }
      }
      for (int j = 0; j < K; j++)
        w[c][j] = std::clamp(int(1024 * m[j][K]), -4096, 4096);
    }
  }
  int predict(const Pixel *a, int x, int y, int &grad) const {
    if (x < 4 || y < 4 || x >= W - 2) {
      grad = 600;
      return x >= 2 ? a[-2] : y >= 2 ? a[-2 * W] : 8192;
    }
    int f[K];
    int i = features(a, 2 * (y & 1) + (x & 1), f, grad,x,y), sum = 0;
    for (int j = 0; j < K; j++)
      sum += w[i][j] * f[j];
    return std::clamp(int(a[-2 * W]) + sum / 1024, 0, 16383);
  }
};

// Pixels stay in Canon scan order. Each independent band starts with a
// restart of the predictor. No optical black or masked columns are dropped.
template <bool Decode>
inline void predict(Pixel *a, int rows, Model &m, Record *rec, RansRead *in, const Predictor &pr) {
  int W = pr.W;
  std::vector<uint16_t> error(W);
  U prev = 0;
  for (int y = 0; y < rows; y++)
    for (int x = 0; x < W; x++, a++) {
      int grad = 0;
      int pred = pr.predict(a, x, y, grad);
      U c = std::min<int>(NC - 1, bits(grad / 4 + prev + error[x]));
      if constexpr (Decode) {
        int v = in->pop(c, m);
        int z = pred + ((v >> 1) ^ -(v & 1));
        check(unsigned(z) < 16384, "Invalid sensor sample");
        *a = Pixel(z);
      } else {
        int d = int(*a) - pred;
        U v = U(d < 0 ? -2 * d - 1 : 2 * d), low, t = split(v, low);
        ++m.f[c][t];
        *rec++ = {uint16_t(low), uint8_t(c), uint8_t(t)};
      }
      prev = error[x] = std::abs(int(*a) - pred);
    }
}
inline int line(int k, int rows) { return k * rows / BANDS; }
inline ByteVec packBand(Pixel *a, int rows, int W,const Noise *profile,int first,bool optimal) {
  Model m;
  std::vector<Record> seq(rows * W);
  Predictor pr(W,profile,first);
  pr.learn(a, rows);
  predict<false>(a, rows, m, seq.data(), nullptr, pr);
  if(optimal) {for(auto &row:m.f) allocate(row,SCALE);}
  else m.normalize();
  m.build();
  RansWrite out;
  out.b.reserve(seq.size() * 2);
  for (size_t j = seq.size(); j--;)
    out.push(seq[j], m);
  ByteVec blob;
  for (auto &row : pr.w)
    for (int v : row)
      put(blob, v + 4096, 2);
  for (auto &row : m.f)
    for (U f : row)
      put(blob, f, 2);
  add(blob, out.finish());
  return blob;
}
inline void openBand(Pixel *a, int rows, const ByteVec &b, size_t p, size_t n, int W,const Noise *profile,int first) {
  Model m;
  size_t end = p + n;
  check(end <= b.size() && n >= NC * NS * 2 + 4 + CL * K * 2);
  Predictor pr(W,profile,first);
  for (auto &row : pr.w)
    for (int &v : row) {
      v = int(rd(b, p, 2)) - 4096;
      check(v <= 4096);
      p += 2;
    }
  for (auto &row : m.f)
    for (U &f : row) {
      f = rd(b, p, 2);
      p += 2;
    }
  m.build();
  RansRead in(b, p, end);
  predict<true>(a, rows, m, nullptr, &in, pr);
  check(in.x == LOW && in.p == p, "Unexpected entropy stream end");
}
inline ByteVec encode(Pixels &a, int W = 2960, int rows = 7900,const Noise *profile=nullptr,bool optimal=false) {
  check(a.size() == size_t(W) * rows);
  std::future<ByteVec> jobs[BANDS];
  for (int k = 0; k < BANDS; k++)
    jobs[k] = std::async(std::launch::async, packBand, a.data() + line(k, rows) * W,
                         line(k + 1, rows) - line(k, rows), W, profile,line(k,rows),optimal);
  ByteVec out;
  out.reserve(32 << 20);
  if(profile) for(auto [s,b]:profile->fit) {put(out,s);put(out,b);}
  for (auto &j : jobs) {
    auto b = j.get();
    put(out, b.size());
    add(out, b);
  }
  return out;
}
inline Pixels decode(const ByteVec &b, size_t p, size_t end, int W = 2960, int rows = 7900,bool adaptive=false) {
  Noise profile;
  if(adaptive) {
    check(p+32<=end && W==5920 && rows==3950);
    for(auto &v:profile.fit) {v={rd(b,p),rd(b,p+4)};p+=8;}
    profile.init();
  }
  Pixels a(size_t(W) * rows);
  std::future<void> jobs[BANDS];
  for (int k = 0; k < BANDS; k++) {
    U n = rd(b, p);
    p += 4;
    check(p + n <= end);
    jobs[k] = std::async(std::launch::async, openBand, a.data() + line(k, rows) * W,
                         line(k + 1, rows) - line(k, rows), std::cref(b), p, n, W,
                         adaptive?&profile:nullptr,line(k,rows));
    p += n;
  }
  check(p == end);
  for (auto &j : jobs)
    j.get();
  return a;
}
} // namespace canon
