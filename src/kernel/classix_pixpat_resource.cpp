#include "classix_pixpat.h"

#include <limits>
#include <stdexcept>

namespace {
uint16_t be16(const uint8_t* p) { return (uint16_t{p[0]} << 8) | p[1]; }
uint32_t be32(const uint8_t* p) {
  return (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) |
         (uint32_t{p[2]} << 8) | p[3];
}
void range(size_t offset, size_t count, size_t length) {
  if (offset > length || count > length - offset)
    throw std::invalid_argument("truncated ppat resource");
}
}

ClassixPixPatResource classix_decode_pixpat_resource(const uint8_t* bytes, size_t length) {
  if (!bytes) throw std::invalid_argument("null ppat resource");
  range(0, 28, length);
  ClassixPixPatResource result;
  result.pattern.assign(bytes, bytes + 28);
  const unsigned type = be16(bytes);
  if (type == 0) return result;
  if (type != 1) throw std::invalid_argument("unsupported ppat pattern type");
  const size_t map = be32(bytes + 2), data = be32(bytes + 6);
  if (map < 28 || data < map || data - map < 50)
    throw std::invalid_argument("overlapping ppat records");
  range(map, 50, length);
  const uint8_t* pm = bytes + map;
  const int width = int16_t(be16(pm + 12)) - int16_t(be16(pm + 8));
  const int height = int16_t(be16(pm + 10)) - int16_t(be16(pm + 6));
  const unsigned depth = be16(pm + 32);
  const unsigned stride = be16(pm + 4) & 0x3fff;
  if (width <= 0 || height <= 0 || (width & (width - 1)) ||
      (height & (height - 1)) || (depth != 1 && depth != 2 &&
      depth != 4 && depth != 8 && depth != 16 && depth != 32) ||
      stride < (size_t(width) * depth + 7) / 8 ||
      size_t(height) > std::numeric_limits<size_t>::max() / stride)
    throw std::invalid_argument("unsupported ppat pixel dimensions");
  if (be16(pm + 16) > 1 || be16(pm + 30) != (depth <= 8 ? 0 : 16) ||
      be16(pm + 34) != (depth <= 8 ? 1 : 3) ||
      be16(pm + 36) != (depth <= 8 ? depth : depth == 16 ? 5 : 8))
    throw std::invalid_argument("unsupported ppat pixel format");
  const size_t table = be32(pm + 42), pixelSize = size_t(stride) * height;
  range(data, pixelSize, length);
  if (table) {
    if (table < data || pixelSize > table - data)
      throw std::invalid_argument("overlapping ppat pixel and color data");
    range(table, 8, length);
    const unsigned count = be16(bytes + table + 6) + 1u;
    if (count > 256 || (depth <= 8 && count > (1u << depth)))
      throw std::invalid_argument("invalid ppat color table");
    range(table, 8 + count * 8, length);
    result.table.assign(bytes + table, bytes + table + 8 + count * 8);
  }
  result.map.assign(pm, pm + 50);
  const size_t dataSize = table ? table - data : pixelSize;
  range(data, dataSize, length);
  result.pixels.assign(bytes + data, bytes + data + dataSize);
  return result;
}
