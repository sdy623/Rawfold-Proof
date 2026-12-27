#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

// Canon CR3 stills: one sample/chunk per track. Unknown layouts are not
// candidates for a transform. No entropy decoding and no signature search.
namespace cr3layout {
using std::size_t;
using std::uint32_t;
using std::uint8_t;

struct Band {
  uint32_t tile, plane, band;
  uint32_t width, height; // cropped tile PLANE dimensions, before wavelet decomposition
  size_t offset, size, stored; // absolute start, entropy bytes, bytes including padding
  bool partial; // plane coding flag, distinct from the subband QP flag
  uint32_t rounded;
  bool partial_qp;
  uint32_t qparam, qbase, qmult;
};

struct Track {
  uint32_t width, height, tile_width, tile_height, version, bits, planes, cfa, encoding, levels;
  size_t offset, size, header; // absolute sample start, sample size, leading header bytes
  std::vector<Band> bands;
};

namespace detail {
using Bytes = std::span<const uint8_t>;
inline uint32_t be16(Bytes b, size_t p) {
  return (uint32_t(b[p]) << 8) | b[p + 1];
}
inline uint32_t be32(Bytes b, size_t p) {
  return (be16(b, p) << 16) | be16(b, p + 2);
}
inline std::uint64_t be64(Bytes b, size_t p) {
  return (std::uint64_t(be32(b, p)) << 32) | be32(b, p + 4);
}

// Return the box payload only. Child offsets are always bounded by the parent.
struct Box {
  std::string_view type;
  Bytes data;
};
inline bool next(Bytes &parent, Box &box) {
  if (parent.size() < 8)
    return false;
  std::uint64_t n = be32(parent, 0);
  size_t head = 8;
  if (n == 1) {
    if (parent.size() < 16)
      return false;
    n = be64(parent, 8);
    head = 16;
  } else if (!n) {
    n = parent.size();
  }
  if (n < head || n > parent.size())
    return false;
  box.type = {reinterpret_cast<const char *>(parent.data() + 4), 4};
  box.data = parent.subspan(head, size_t(n) - head);
  parent = parent.subspan(size_t(n));
  return true;
}

inline bool child(Bytes parent, std::string_view name, Bytes &result) {
  bool found = false;
  while (!parent.empty()) {
    Box b;
    if (!next(parent, b))
      return false;
    if (b.type == name) {
      if (found)
        return false;
      found = true;
      result = b.data;
    }
  }
  return found;
}

// The three nested size fields count data only. Markers live in a separate
// prefix and a v2 tile can carry an extra QP stream before plane zero.
inline bool marker(Bytes &prefix, uint32_t signature, size_t length, Bytes &row) {
  if (prefix.size() < length + 4 || be16(prefix, 0) != signature || be16(prefix, 2) != length)
    return false;
  row = prefix.first(length + 4);
  prefix = prefix.subspan(length + 4);
  return true;
}

inline bool bands(Bytes file, Track &t) {
  const uint32_t nx = 1 + (t.width - 1) / t.tile_width, ny = 1 + (t.height - 1) / t.tile_height;
  if (nx * ny > 256)
    return false;
  const bool v2 = t.version == 0x200;
  Bytes head = file.subspan(t.offset, t.header), row;
  size_t pos = t.offset + t.header;
  for (uint32_t tile = 0; tile < nx * ny; ++tile) {
    const uint32_t w = (std::min)(t.tile_width, t.width - (tile % nx) * t.tile_width) / 2;
    const uint32_t h = (std::min)(t.tile_height, t.height - (tile / nx) * t.tile_height) / 2;
    const bool qp = v2 && head.size() >= 4 && be16(head, 2) == 16;
    if (!marker(head, v2 ? 0xff11 : 0xff01, qp ? 16 : 8, row) ||
        be16(row, 8) != tile || be16(row, 10) != (qp ? 0x4000u : 0u))
      return false;
    const size_t tile_bytes = be32(row, 4);
    if (tile_bytes > t.offset + t.size - pos)
      return false;
    const size_t tile_end = pos + tile_bytes;
    if (qp) {
      const size_t stream = be32(row, 12), extra = be16(row, 16);
      if (be16(row, 18) || stream > tile_bytes || extra > tile_bytes - stream)
        return false;
      pos += stream + extra;
    }
    for (uint32_t plane = 0; plane < t.planes; ++plane) {
      if (!marker(head, v2 ? 0xff12 : 0xff02, 8, row) || (row[8] >> 4) != plane ||
          (be32(row, 8) & 0x1ffffff) || be32(row, 4) > tile_end - pos)
        return false;
      const size_t plane_end = pos + be32(row, 4);
      const uint32_t rounded = (row[8] >> 1) & 3;
      const bool partial = (row[8] & 8) != 0;
      if (rounded && (!partial || t.levels))
        return false;
      for (uint32_t band = 0; band <= t.levels * 3; ++band) {
        if (!marker(head, v2 ? 0xff13 : 0xff03, v2 ? 16 : 8, row) || (row[8] >> 4) != band)
          return false;
        const uint32_t flags = be32(row, 8);
        if (v2 && ((flags & 0x0fff0000) || be16(row, 18)))
          return false;
        const size_t stored = be32(row, 4), pad = v2 ? be16(row, 16) : flags & 0x7ffff;
        if (stored > plane_end - pos || pad > stored)
          return false;
        t.bands.push_back({tile, plane, band, w, h, pos, stored - pad, stored, partial, rounded,
                           bool(flags & 0x08000000), (flags >> 19) & 255,
                           v2 ? be32(row, 12) : 0, v2 ? flags & 65535 : 0});
        pos += stored;
      }
      if (pos != plane_end)
        return false;
    }
    if (pos != tile_end)
      return false;
  }
  return pos == t.offset + t.size && head.size() < 8 &&
         std::all_of(head.begin(), head.end(), [](uint8_t x) { return !x; });
}

inline bool sample(Bytes file, Bytes stbl, Bytes mdat, Track &t) {
  Bytes sc, sz, co;
  if (!child(stbl, "stsc", sc) || sc.size() != 20 || be32(sc, 0) || be32(sc, 4) != 1 ||
      be32(sc, 8) != 1 || be32(sc, 12) != 1 || be32(sc, 16) != 1)
    return false;
  if (!child(stbl, "stsz", sz) || sz.size() < 12 || be32(sz, 0) || be32(sz, 8) != 1)
    return false;
  t.size = be32(sz, 4);
  if (sz.size() != (t.size ? 12 : 16))
    return false;
  if (!t.size)
    t.size = be32(sz, 12);
  // CR3 cameras use co64; don't guess offsets from the order of tracks.
  if (!child(stbl, "co64", co) || co.size() != 16 || be32(co, 0) || be32(co, 4) != 1)
    return false;
  const auto off = be64(co, 8);
  const size_t first = size_t(mdat.data() - file.data());
  if (off < first || off - first > mdat.size() || t.size > mdat.size() - (off - first) ||
      !t.header || t.header >= t.size)
    return false;
  t.offset = size_t(off);
  return true;
}

inline bool track(Bytes file, Bytes trak, Bytes mdat, std::vector<Track> &out) {
  Bytes mdia, minf, stbl, stsd;
  if (!child(trak, "mdia", mdia) || !child(mdia, "minf", minf) || !child(minf, "stbl", stbl) ||
      !child(stbl, "stsd", stsd) || stsd.size() < 8 || be32(stsd, 0) || be32(stsd, 4) != 1)
    return false;
  Box entry;
  stsd = stsd.subspan(8);
  if (!next(stsd, entry) || !stsd.empty())
    return false;
  if (entry.type != "CRAW")
    return true;
  // VisualSampleEntry (78 bytes) + four Canon bytes. JPEG/HEVC previews
  // share the CRAW type but are not CRX data.
  if (entry.data.size() < 82)
    return false;
  if (be16(entry.data, 78) != 1)
    return true;
  Bytes cmp;
  if (!child(entry.data.subspan(82), "CMP1", cmp) || cmp.size() < 32)
    return false;
  Track t{};
  t.version = be16(cmp, 4);
  t.width = be32(cmp, 8);
  t.height = be32(cmp, 12);
  t.tile_width = be32(cmp, 16);
  t.tile_height = be32(cmp, 20);
  t.bits = cmp[24];
  t.planes = cmp[25] >> 4;
  t.cfa = cmp[25] & 15;
  t.encoding = cmp[26] >> 4;
  t.levels = cmp[26] & 15;
  t.header = be32(cmp, 28);
  // CRAW may report the cropped image, CMP1 describes all coded margins.
  if ((t.version != 0x100 && t.version != 0x200) || t.planes != 4 || t.cfa > 3 ||
      t.bits < 9 || t.bits > (t.encoding == 1 ? 15u : 14u) || t.levels > 3 ||
      t.encoding == 2 || t.encoding > 3 || t.width > 65535 || t.height > 65535 ||
      !t.tile_width || !t.tile_height || t.tile_width > t.width || t.tile_height > t.height ||
      ((t.tile_width | t.tile_height | t.width | t.height) & 1) ||
      t.width < be16(entry.data, 24) || t.height < be16(entry.data, 26) ||
      !sample(file, stbl, mdat, t))
    return false;
  for (const auto &prior : out)
    if (t.offset < prior.offset + prior.size && prior.offset < t.offset + t.size)
      return false;
  if (out.size() >= 16 || !bands(file, t))
    return false;
  out.push_back(std::move(t));
  return true;
}
} // namespace detail

// Returns all CMP1 tracks, in movie order, or none for unsupported/invalid input.
inline std::vector<Track> parse(std::span<const uint8_t> file) {
  using namespace detail;
  Bytes ftyp, moov, mdat;
  if (!child(file, "ftyp", ftyp) || ftyp.size() < 8 || be32(ftyp, 0) != 0x63727820 || // "crx "
      !child(file, "moov", moov) || !child(file, "mdat", mdat))
    return {};
  std::vector<Track> out;
  while (!moov.empty()) {
    Box box;
    if (!next(moov, box) || (box.type == "trak" && !track(file, box.data, mdat, out)))
      return {};
  }
  return out;
}
} // namespace cr3layout
