#include "kernel/classix_pixpat.h"

#include <cassert>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace {
void put16(std::vector<uint8_t>& b, size_t p, unsigned v) {
  b[p] = v >> 8; b[p + 1] = v;
}
void put32(std::vector<uint8_t>& b, size_t p, uint32_t v) {
  put16(b, p, v >> 16); put16(b, p + 2, v);
}
bool rejects(const std::vector<uint8_t>& b) {
  try { classix_decode_pixpat_resource(b.data(), b.size()); }
  catch (const std::invalid_argument&) { return true; }
  return false;
}
}

int main() {
  // Two 4-bit pixels in one byte; sparse palette entries 0 and 15.
  std::vector<uint8_t> b(103);
  put16(b, 0, 1); put32(b, 2, 28); put32(b, 6, 78);
  put16(b, 28 + 4, 0x8001);
  put16(b, 28 + 10, 1); put16(b, 28 + 12, 2);
  put16(b, 28 + 32, 4); put16(b, 28 + 34, 1);
  put16(b, 28 + 36, 4); put32(b, 28 + 42, 79);
  b[78] = 0x0f;
  put16(b, 79 + 6, 1);
  put16(b, 79 + 8, 0); put16(b, 79 + 10, 0xffff);
  put16(b, 79 + 16, 15); put16(b, 79 + 22, 0xffff);
  auto decoded = classix_decode_pixpat_resource(b.data(), b.size());
  assert(decoded.pattern.size() == 28 && decoded.map.size() == 50);
  assert(decoded.pixels.size() == 1 && decoded.pixels[0] == 0x0f);
  assert(decoded.table.size() == 24 && decoded.table[17] == 15);
  auto bad = b; bad.pop_back(); assert(rejects(bad));
  bad = b; put32(bad, 2, 0xfffffff0); assert(rejects(bad));
  bad = b; put32(bad, 28 + 42, 78); assert(rejects(bad));
  bad = b; put16(bad, 28 + 12, 3); assert(rejects(bad));
  bad = b; put16(bad, 28 + 32, 3); assert(rejects(bad));
  bad = b; put16(bad, 0, 2); assert(rejects(bad));
  bad = b; put16(bad, 0, 0); bad.resize(28);
  decoded = classix_decode_pixpat_resource(bad.data(), bad.size());
  assert(decoded.map.empty() && decoded.pixels.empty());
}
