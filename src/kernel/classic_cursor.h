#pragma once

#include <array>
#include <cstdint>
#include <span>

struct ClassicMonochromeCursor {
  std::array<uint8_t, 1024> rgba{};
  int16_t h = 0, v = 0;
  bool inverse = false;
};

inline ClassicMonochromeCursor classic_monochrome_cursor(std::span<const uint8_t, 68> cursor) {
  ClassicMonochromeCursor result;
  for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 16; ++x) {
    const uint8_t bit = 0x80 >> (x & 7);
    const bool data = cursor[y * 2 + x / 8] & bit;
    const bool mask = cursor[32 + y * 2 + x / 8] & bit;
    result.inverse |= data && !mask;
    uint8_t* pixel = result.rgba.data() + (y * 16 + x) * 4;
    pixel[0] = pixel[1] = pixel[2] = !data && mask ? 255 : 0;
    pixel[3] = mask || data ? 255 : 0;
  }
  result.v = int16_t(uint16_t(cursor[64]) << 8 | cursor[65]);
  result.h = int16_t(uint16_t(cursor[66]) << 8 | cursor[67]);
  return result;
}
