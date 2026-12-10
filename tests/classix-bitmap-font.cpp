#include "kernel/classix_bitmap_font.h"
#include "kernel/classix_text_shim.h"

#include <CoreGraphics/CoreGraphics.h>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char* what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
  }
}

void put16(std::vector<uint8_t>& data, int value) {
  data.push_back(static_cast<uint8_t>(value >> 8));
  data.push_back(static_cast<uint8_t>(value));
}

// 'A' is a 2-pixel-wide column advancing 3, 'B' a 1-pixel dot with offset 1
// advancing 2; both in a 2-row strike with ascent 2.
std::vector<uint8_t> tiny_strike() {
  std::vector<uint8_t> data;
  const int first = 'A', last = 'B', rowWords = 1, height = 2;
  const int entries = last - first + 3;
  const int owTLoc = (26 + rowWords * 2 * height + entries * 2 - 16) / 2;
  for (int field : {0x9000, first, last, 3, 0, -2, 3, height, owTLoc, 2, 0, 1, rowWords})
    put16(data, field);
  data.push_back(0xe0);  // row 0: A A B
  data.push_back(0x00);
  data.push_back(0xc0);  // row 1: A A
  data.push_back(0x00);
  for (int location : {0, 2, 3, 3}) put16(data, location);
  for (int ow : {0x0003, 0x0102, 0xffff, 0xffff}) put16(data, ow);
  return data;
}

void parses_and_draws_strike() {
  const auto data = tiny_strike();
  const auto strike = classix_parse_bitmap_font(data.data(), data.size());
  check(strike != nullptr, "tiny strike parses");
  if (!strike) return;
  check(strike->ascent == 2 && strike->leading == 1 && strike->widMax == 3, "metrics");
  const uint8_t text[] = {'A', 'B', 'Z'};
  check(strike->width(text, 2) == 5, "advance of AB");
  check(strike->width('Z') == 0, "missing glyph has no width");
  std::vector<std::pair<int, int>> pixels;
  const int advance = strike->draw(text, 2, [&](int x, int row) { pixels.push_back({x, row}); });
  check(advance == 5, "draw returns the advance");
  const std::vector<std::pair<int, int>> expected = {{0, 0}, {1, 0}, {0, 1}, {1, 1}, {4, 0}};
  check(pixels == expected, "glyph pixels at pen plus offset");
  check(classix_parse_bitmap_font(data.data(), 30) == nullptr, "truncated strike is rejected");
}

// With a system root, Leopard's Geneva suitcase supplies a 9-point strike,
// and the CoreGraphics text shim draws it pixel-exact with integer advances.
void draws_system_strike_through_shim() {
  if (!std::getenv("COCAINE_SYSROOT")) return;
  const ClassixBitmapStrike* strike = classix_bitmap_strike("Geneva", 9);
  check(strike != nullptr, "Geneva 9 strike from the system root");
  if (!strike) return;
  check(classix_bitmap_strike("Geneva", 11) == nullptr, "no strike at an unlisted size");
  const char text[] = "Hello";
  const auto* bytes = reinterpret_cast<const uint8_t*>(text);
  int expected = 0;
  strike->draw(bytes, 5, [&](int, int) { ++expected; });
  const int width = 64, height = 16;
  std::vector<uint8_t> pixels(width * height, 0);
  CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
  CGContextRef context = CGBitmapContextCreate(pixels.data(), width, height, 8, width, gray,
                                               kCGImageAlphaNone);
  CGColorSpaceRelease(gray);
  CGContextSetShouldAntialias(context, false);
  CGContextSetGrayFillColor(context, 1, 1);
  CGContextSelectFont(context, "Geneva", 9, kCGEncodingMacRoman);
  CGContextSetTextPosition(context, 2, 4);
  CGContextShowText(context, text, 5);
  int lit = 0;
  for (uint8_t value : pixels) lit += value == 255;
  check(lit == expected, "every strike pixel and nothing else is filled");
  check(CGContextGetTextPosition(context).x == 2 + strike->width(bytes, 5), "integer advance");
  CGContextSaveGState(context);
  CGContextSetTextDrawingMode(context, kCGTextInvisible);
  CGContextSetTextPosition(context, 0, 0);
  CGContextShowText(context, text, 5);
  CGContextRestoreGState(context);
  int after = 0;
  for (uint8_t value : pixels) after += value == 255;
  check(after == lit, "invisible text draws nothing");
  CGContextRelease(context);

  // A y-down port (flipped CTM, text matrix d = -1) lands on the same pixels.
  std::vector<uint8_t> flipped(width * height, 0);
  gray = CGColorSpaceCreateDeviceGray();
  context = CGBitmapContextCreate(flipped.data(), width, height, 8, width, gray,
                                  kCGImageAlphaNone);
  CGColorSpaceRelease(gray);
  CGContextTranslateCTM(context, 0, height);
  CGContextScaleCTM(context, 1, -1);
  CGContextSetTextMatrix(context, CGAffineTransformMakeScale(1, -1));
  CGContextSetGrayFillColor(context, 1, 1);
  CGContextSelectFont(context, "Geneva", 9, kCGEncodingMacRoman);
  CGContextSetTextPosition(context, 2, height - 4);
  CGContextShowText(context, text, 5);
  check(flipped == pixels, "flipped port draws the same pixels");
  CGContextRelease(context);
}

}  // namespace

int main() {
  parses_and_draws_strike();
  draws_system_strike_through_shim();
  if (failures == 0) std::puts("classix-bitmap-font: ok");
  return failures == 0 ? 0 : 1;
}
