#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace classic_cicon {

struct Layout {
  size_t mask, mono, table, pixels;
};

inline bool layout(std::span<const uint8_t> bytes, Layout& result) {
  constexpr size_t header_size = 82;
  if (bytes.size() < header_size) return false;
  auto word = [&](size_t offset) {
    return uint16_t(uint16_t(bytes[offset]) << 8 | bytes[offset + 1]);
  };
  auto bitmap_size = [&](size_t offset, unsigned depth, bool allow_empty, size_t& size) {
    const int width = int16_t(word(offset + 12)) - int16_t(word(offset + 8));
    const int height = int16_t(word(offset + 10)) - int16_t(word(offset + 6));
    const unsigned stride = word(offset + 4) & 0x3fff;
    if (allow_empty && !stride && width >= 0 && height >= 0) {
      size = 0;
      return true;
    }
    if (width <= 0 || height <= 0 || stride < (size_t(width) * depth + 7) / 8) return false;
    size = size_t(stride) * height;
    return true;
  };
  const unsigned depth = word(32);
  if ((depth != 1 && depth != 2 && depth != 4 && depth != 8 &&
       depth != 16 && depth != 32) || !(word(4) & 0x8000) ||
      word(16) > 1 || word(30) != (depth <= 8 ? 0 : 16) ||
      word(34) != (depth <= 8 ? 1 : 3) ||
      word(36) != (depth <= 8 ? depth : depth == 16 ? 5 : 8) ||
      !bitmap_size(50, 1, false, result.mask) ||
      !bitmap_size(64, 1, true, result.mono) ||
      !bitmap_size(0, depth, false, result.pixels)) return false;
  if (result.mask > bytes.size() - header_size ||
      result.mono > bytes.size() - header_size - result.mask) return false;
  const size_t table_offset = header_size + result.mask + result.mono;
  if (bytes.size() - table_offset < 8) return false;
  const uint16_t flags = word(table_offset + 4);
  const int count = int16_t(word(table_offset + 6));
  if ((flags & 0x4000) || count < -1 || count >= 256 ||
      (depth <= 8 && (count < 0 || count >= (1 << depth)))) return false;
  result.table = 8 + size_t(count + 1) * 8;
  return result.table <= bytes.size() - table_offset &&
         result.pixels <= bytes.size() - table_offset - result.table;
}

}  // namespace classic_cicon
