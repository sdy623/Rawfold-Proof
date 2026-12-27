#pragma once
#include "codec.hpp"
// Decodes and recreates Canon's interleaved SOF3 scans with predictor 1.
// All physical slice boundaries and JPEG prediction boundaries are independent.
namespace eos {
struct Code {
  U v = 0, len = 0;
};
struct Scan {
  U w = 0, h = 0, bitsPer = 0, ch = 0, row = 0, count = 0, header = 0, slices = 0, sw = 0, last = 0;
  Code enc[15]{}, lut[4096]{};
  Scan(const ByteVec &b, U q, U ns, U width, U tail) : slices(ns), sw(width), last(tail) {
    check(size_t(q) + 90 <= b.size() && rd(b, q) == 0xc4ffd8ff, "Unsupported Canon DHT");
    auto be = [&](U p) { return (rd(b, p, 1) << 8) | rd(b, p + 1, 1); };
    U f = q + 4 + be(q + 4);
    check(f >= q + 40 && size_t(f) + 28 <= b.size() && be(f) == 0xffc3);
    bitsPer = b[f + 4];
    ch = b[f + 9];
    check((bitsPer == 12 || bitsPer == 14) && (ch == 2 || ch == 4) && be(f + 2) == 8 + ch * 3,
          "Unsupported Canon SOF3");
    U z = f + 10 + ch * 3;
    check(size_t(z) + 8 + ch * 2 <= b.size() && be(z) == 0xffda && be(z + 2) == 6 + 2 * ch &&
          b[z + 4] == ch);
    for (U j = 0; j < ch; j++)
      check(b[f + 10 + j * 3] == j + 1 && b[f + 11 + j * 3] == 17 && b[f + 12 + j * 3] == 0 &&
            b[z + 5 + j * 2] == j + 1 && b[z + 6 + j * 2] == 16 * (j & 1));
    check(b[z + 5 + 2 * ch] == 1 && be(z + 6 + 2 * ch) == 0, "Only predictor 1 supported");
    header = z + 8 + 2 * ch - q;
    U p = q + 6;
    for (U id = 0; id < 2; id++) {
      check(p + 17 <= f && b[p++] == id);
      U t = p;
      p += 16;
      U v = 0;
      for (U n = 1; n <= 16; n++, v *= 2)
        for (U j = 0; j < b[t + n - 1]; j++, v++) {
          check(n <= 12 && p < f && v < (1u << n));
          U k = b[p++];
          check(k <= bitsPer);
          if (id == 0) {
            check(!enc[k].len);
            enc[k] = {v, n};
            for (U a = v << (12 - n); a < ((v + 1) << (12 - n)); a++)
              lut[a] = {k, n};
          } else
            check(enc[k].len == n && enc[k].v == v, "DHT tables differ");
        }
    }
    check(p == f);
    for (U j = 0; j <= bitsPer; j++)
      check(enc[j].len);
    row = be(f + 7) * ch;
    uint64_t total = uint64_t(row) * be(f + 5);
    // A zero count means no preceding strips, only the final full-width
    // slice (e.g. 6D Mark II: 0,6384,6384). Keep both width fields bounded.
    check(total > 0 && total <= 64000000 && (slices || sw == last) && slices <= 128 && sw > 0 && sw <= 18000 &&
          last > 0 && last <= 18000);
    count = total;
    w = sw * slices + last;
    h = count / w;
    check(w >= 32 && w <= 18000 && h >= 32 && h <= 18000 && w * h == count && w % 2 == 0 &&
              h % 2 == 0,
          "Bad slice geometry");
  }
  Pixels raster(const Pixels &scan, bool reverse) const {
    check(scan.size() == count);
    Pixels out(count);
    size_t p = 0;
    for (U s = 0; s <= slices; s++) {
      U n = s == slices ? last : sw;
      for (U y = 0; y < h; y++, p += n) {
        U at = y * w + s * sw;
        std::copy_n(scan.data() + (reverse ? at : p), n, out.data() + (reverse ? p : at));
      }
    }
    return out;
  }
  Pixels unpack(const ByteVec &b, size_t start, size_t end, U &pad) const {
    check(start < end && end <= b.size());
    Pixels a(count);
    uint64_t pool = 0;
    int left = 0;
    size_t p = start;
    U limit = 1u << bitsPer;
    for (U i = 0; i < count; i++) {
      while (left < 26) {
        U c = 0;
        if (p < end) {
          c = b[p++];
          if (c == 255) {
            check(p < end && b[p] == 0, "Bad SOF3 stuffing");
            ++p;
          }
        } else {
          check(p < end + 4);
          ++p;
        }
        pool = (pool << 8) | c;
        left += 8;
      }
      Code code = lut[(pool >> (left - 12)) & 4095];
      check(code.len > 0, "Invalid SOF3 Huffman symbol");
      int n = code.v;
      left -= code.len + n;
      int v = (pool >> left) & ((1u << n) - 1);
      int diff = (n && v < (1 << (n - 1))) ? v - ((1 << n) - 1) : v;
      int pred = (i % row >= ch) ? a[i - ch] : (i >= row ? a[i - row] : limit / 2);
      check(U(pred + diff) < limit, "SOF3 sample out of bounds");
      a[i] = Pixel(pred + diff);
    }
    check(p >= end);
    pool >>= (p - end) * 8;
    left -= int(p - end) * 8;
    check(left >= 0 && left < 8, "Unexpected SOF3 padding");
    pad = pool & ((1u << left) - 1);
    return raster(a, false);
  }
  ByteVec repack(const Pixels &pixels, U pad) const {
    auto a = raster(pixels, true);
    ByteVec out;
    out.reserve(2 * count);
    uint64_t pool = 0;
    int left = 0;
    U limit = 1u << bitsPer;
    auto emit = [&](U c) {
      out.push_back(uint8_t(c));
      if (uint8_t(c) == 255)
        out.push_back(0);
    };
    for (U i = 0; i < count; i++) {
      check(a[i] < limit);
      int pred = (i % row >= ch) ? a[i - ch] : (i >= row ? a[i - row] : limit / 2);
      int d = int(a[i]) - pred;
      int n = bits(std::abs(d));
      auto k = enc[n];
      pool = (pool << (k.len + n)) | (k.v << n) | (U(d - (d < 0)) & ((1u << n) - 1));
      left += k.len + n;
      while (left >= 8) {
        left -= 8;
        emit(pool >> left);
      }
    }
    if (left)
      emit((pool << (8 - left)) | pad);
    return out;
  }
};
} // namespace eos
