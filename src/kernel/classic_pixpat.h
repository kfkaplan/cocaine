#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace classic_pixpat {
struct Layout {
  size_t map = 0, data = 0, pixels = 0, table = 0, table_size = 0;
};

inline bool layout(std::span<const uint8_t> b, Layout& out) {
  out = {};
  auto fits = [&](size_t p, size_t n) { return p <= b.size() && n <= b.size() - p; };
  auto u16 = [&](size_t p) { return unsigned(b[p]) * 256 + b[p + 1]; };
  auto u32 = [&](size_t p) {
    return (uint32_t(u16(p)) << 16) | u16(p + 2);
  };
  if (!fits(0, 28)) return false;
  const unsigned type = u16(0);
  if (!type) return true;
  if (type != 1 && type != 2) return false;
  const size_t map = u32(2), data = u32(6);
  if (map < 28 || !fits(map, 50) || data < map || data - map < 50) return false;
  const int width = int16_t(u16(map + 12)) - int16_t(u16(map + 8));
  const int height = int16_t(u16(map + 10)) - int16_t(u16(map + 6));
  const unsigned depth = u16(map + 32), stride = u16(map + 4) & 0x3fff;
  if (width <= 0 || height <= 0 || (width & (width - 1)) ||
      (height & (height - 1)) || (depth != 1 && depth != 2 &&
      depth != 4 && depth != 8 && depth != 16 && depth != 32) ||
      stride < (size_t(width) * depth + 7) / 8 ||
      u16(map + 16) > 1 || u16(map + 30) != (depth <= 8 ? 0u : 16u) ||
      u16(map + 34) != (depth <= 8 ? 1u : 3u) ||
      u16(map + 36) != (depth <= 8 ? depth : depth == 16 ? 5u : 8u))
    return false;
  const size_t pixels = size_t(stride) * height, table = u32(map + 42);
  if (!fits(data, pixels)) return false;
  size_t table_size = 0;
  if (table) {
    if (table < data || pixels > table - data || !fits(table, 8)) return false;
    const unsigned count = u16(table + 6) + 1;
    // RGB patterns keep the requested color after their dithering palette.
    if (count > 256 || (depth <= 8 && count > (1u << depth) + (type == 2))) return false;
    table_size = 8 + count * 8;
    if (!fits(table, table_size)) return false;
  }
  out = {map, data, table ? table - data : pixels, table, table_size};
  return true;
}
}
