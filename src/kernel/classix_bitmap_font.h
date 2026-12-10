#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

// A Classic 1-bit bitmap font strike ('NFNT'/'FONT'), as QuickDraw drew text.
struct ClassixBitmapStrike {
  int firstChar = 0;
  int lastChar = 0;
  int widMax = 0;
  int kernMax = 0;
  int fRectHeight = 0;
  int ascent = 0;
  int descent = 0;
  int leading = 0;
  size_t rowBytes = 0;
  std::vector<uint8_t> image;
  std::vector<uint16_t> locations;
  std::vector<uint16_t> offsetWidths;

  // Integer advance of one character, as QuickDraw's CharWidth.
  int width(uint8_t character) const;
  int width(const uint8_t* text, size_t length) const;
  // Calls pixel(x, row) for each set pixel; x is relative to the pen and row
  // counts down from the top of the font rectangle (row ascent-1 sits on the
  // baseline). Returns the advance.
  template <typename Pixel>
  int draw(const uint8_t* text, size_t length, Pixel&& pixel) const {
    int pen = 0;
    for (size_t i = 0; i < length; ++i) {
      const size_t glyph = index(text[i]);
      const uint16_t ow = offsetWidths[glyph];
      if (ow == 0xffff) continue;
      const int left = locations[glyph];
      const int right = locations[glyph + 1];
      const int origin = pen + kernMax + (ow >> 8);
      for (int row = 0; row < fRectHeight; ++row) {
        const uint8_t* bits = image.data() + static_cast<size_t>(row) * rowBytes;
        for (int column = left; column < right; ++column)
          if (bits[column >> 3] & (0x80 >> (column & 7)))
            pixel(origin + column - left, row);
      }
      pen += ow & 0xff;
    }
    return pen;
  }

 private:
  size_t index(uint8_t character) const;
};

std::unique_ptr<ClassixBitmapStrike> classix_parse_bitmap_font(const uint8_t* data,
                                                               size_t length);

// The plain strike of a family at exactly this size from the system root's
// font suitcases (Leopard keeps the Classic strikes in its .dfont files), or
// null when only outlines exist.
const ClassixBitmapStrike* classix_bitmap_strike(std::string_view family, int size);
