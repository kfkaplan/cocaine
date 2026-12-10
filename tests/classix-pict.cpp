#include <CoreGraphics/CoreGraphics.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "kernel/classix_pict.h"

namespace {
void append_u16(std::vector<uint8_t>& bytes, uint16_t value)
{
  bytes.push_back(static_cast<uint8_t>(value >> 8));
  bytes.push_back(static_cast<uint8_t>(value));
}

void append_u32(std::vector<uint8_t>& bytes, uint32_t value)
{
  append_u16(bytes, static_cast<uint16_t>(value >> 16));
  append_u16(bytes, static_cast<uint16_t>(value));
}

void append_rect(std::vector<uint8_t>& bytes, int16_t top = 0, int16_t left = 0,
                 int16_t bottom = 1, int16_t right = 1)
{
  append_u16(bytes, top);
  append_u16(bytes, left);
  append_u16(bytes, bottom);
  append_u16(bytes, right);
}

void overwrite_rect(std::vector<uint8_t>& bytes, size_t offset, int16_t top,
                    int16_t left, int16_t bottom, int16_t right)
{
  std::vector<uint8_t> rect;
  append_rect(rect, top, left, bottom, right);
  std::copy(rect.begin(), rect.end(), bytes.begin() + offset);
}

std::vector<uint8_t> make_pict(bool with_region, bool shuffled_palette = false,
                               uint16_t pixel_size = 8, uint8_t pixel_index = 0,
                               uint16_t second_color_index = 0,
                               uint16_t color_table_flags = 0, bool full_palette = false)
{
  std::vector<uint8_t> bytes;
  append_u16(bytes, 0);
  append_rect(bytes);
  append_u16(bytes, with_region ? 0x0099 : 0x0098);
  append_u16(bytes, 0x8001);
  append_rect(bytes);
  append_u16(bytes, 0);
  append_u16(bytes, 0);
  append_u32(bytes, 0);
  append_u32(bytes, 72u << 16);
  append_u32(bytes, 72u << 16);
  append_u16(bytes, 0);
  append_u16(bytes, pixel_size);
  append_u16(bytes, 1);
  append_u16(bytes, pixel_size);
  append_u32(bytes, 0);
  append_u32(bytes, 0);
  append_u32(bytes, 0);
  append_u32(bytes, 0);
  append_u16(bytes, color_table_flags);
  const uint16_t last_color = full_palette ? 255 : (shuffled_palette ? 1 : 0);
  append_u16(bytes, last_color);
  if (full_palette) {
    for (uint16_t i = 0; i <= last_color; ++i) {
      append_u16(bytes, color_table_flags & 0x8000 ? 0 : i);
      append_u16(bytes, i == pixel_index ? 0xffff : 0);
      append_u16(bytes, 0);
      append_u16(bytes, 0);
    }
  } else if (shuffled_palette) {
    append_u16(bytes, color_table_flags & 0x8000 ? 0 : 1);
    append_u16(bytes, 0xffff);
    append_u16(bytes, 0);
    append_u16(bytes, 0);
    append_u16(bytes, second_color_index);
    append_u16(bytes, 0);
    append_u16(bytes, 0);
    append_u16(bytes, 0);
  } else {
    append_u16(bytes, 0);
    append_u16(bytes, 0xffff);
    append_u16(bytes, 0xffff);
    append_u16(bytes, 0xffff);
  }
  append_rect(bytes);
  append_rect(bytes);
  append_u16(bytes, 0);
  if (with_region) {
    append_u16(bytes, 10);
    append_rect(bytes);
  }
  bytes.push_back(2);
  bytes.push_back(0);
  bytes.push_back(pixel_index);
  const uint16_t size = static_cast<uint16_t>(bytes.size());
  bytes[0] = static_cast<uint8_t>(size >> 8);
  bytes[1] = static_cast<uint8_t>(size);
  return bytes;
}

bool decodes(bool with_region)
{
  const std::vector<uint8_t> picture = make_pict(with_region);
  CGImageRef image = ClassixCreateImageFromPICT(picture.data(), picture.size());
  if (image == nullptr) {
    std::fprintf(stderr, "PICT opcode 0x%04x did not decode\n",
                 with_region ? 0x0099 : 0x0098);
    return false;
  }
  const bool valid = CGImageGetWidth(image) == 1 && CGImageGetHeight(image) == 1;
  CGImageRelease(image);
  if (!valid)
    std::fprintf(stderr, "PICT opcode 0x%04x decoded with wrong dimensions\n",
                 with_region ? 0x0099 : 0x0098);
  return valid;
}

bool decodes_large_picture()
{
  std::vector<uint8_t> picture = make_pict(false);
  picture.resize(70000, 0);
  const uint16_t wrapped_size = static_cast<uint16_t>(picture.size());
  picture[0] = static_cast<uint8_t>(wrapped_size >> 8);
  picture[1] = static_cast<uint8_t>(wrapped_size);
  CGImageRef image = ClassixCreateImageFromPICT(picture.data(), picture.size());
  if (image == nullptr) {
    std::fprintf(stderr, "large PICT with a wrapped 16-bit size did not decode\n");
    return false;
  }
  const bool valid = CGImageGetWidth(image) == 1 && CGImageGetHeight(image) == 1;
  CGImageRelease(image);
  if (!valid)
    std::fprintf(stderr, "large PICT decoded with wrong dimensions\n");
  return valid;
}

bool respects_color_table_indices()
{
  const std::vector<uint8_t> picture = make_pict(false, true, 1);
  const std::vector<uint8_t> sparse_picture = make_pict(false, true, 8, 200, 200);
  CGImageRef image = ClassixCreateImageFromPICT(picture.data(), picture.size());
  CGImageRef sparse_image =
      ClassixCreateImageFromPICT(sparse_picture.data(), sparse_picture.size());
  if (image == nullptr || sparse_image == nullptr) {
    std::fprintf(stderr, "PICT with a shuffled color table did not decode\n");
    if (image != nullptr)
      CGImageRelease(image);
    if (sparse_image != nullptr)
      CGImageRelease(sparse_image);
    return false;
  }
  CFDataRef pixels = CGDataProviderCopyData(CGImageGetDataProvider(image));
  CFDataRef sparse_pixels =
      CGDataProviderCopyData(CGImageGetDataProvider(sparse_image));
  const bool valid = pixels != nullptr && CFDataGetLength(pixels) >= 4 &&
      CFDataGetBytePtr(pixels)[0] == 0 &&
      CFDataGetBytePtr(pixels)[1] == 0 &&
      CFDataGetBytePtr(pixels)[2] == 0 &&
      sparse_pixels != nullptr && CFDataGetLength(sparse_pixels) >= 4 &&
      CFDataGetBytePtr(sparse_pixels)[0] == 0 &&
      CFDataGetBytePtr(sparse_pixels)[1] == 0 &&
      CFDataGetBytePtr(sparse_pixels)[2] == 0;
  if (pixels != nullptr)
    CFRelease(pixels);
  if (sparse_pixels != nullptr)
    CFRelease(sparse_pixels);
  CGImageRelease(image);
  CGImageRelease(sparse_image);
  if (!valid)
    std::fprintf(stderr, "PICT pixel did not use its indexed black color\n");
  return valid;
}

bool respects_sequential_color_table_flag()
{
  const std::vector<uint8_t> picture =
      make_pict(false, true, 8, 200, 0, 0x8000, true);
  ClassixDecodedPICT decoded = ClassixDecodePICT(picture.data(), picture.size());
  if (decoded.image == nullptr) {
    std::fprintf(stderr, "PICT with a sequential color table did not decode\n");
    return false;
  }
  CFDataRef pixels = CGDataProviderCopyData(CGImageGetDataProvider(decoded.image));
  const bool valid = pixels != nullptr && CFDataGetLength(pixels) >= 4 &&
      CFDataGetBytePtr(pixels)[0] == 255 &&
      CFDataGetBytePtr(pixels)[1] == 0 &&
      CFDataGetBytePtr(pixels)[2] == 0 &&
      decoded.width == 1 && decoded.height == 1 &&
      decoded.indices.size() == 1 && decoded.indices[0] == 200 &&
      decoded.colors[200] == 0xff0000;
  if (pixels != nullptr)
    CFRelease(pixels);
  CGImageRelease(decoded.image);
  if (!valid)
    std::fprintf(stderr, "PICT did not preserve its sequential palette index\n");
  return valid;
}

std::vector<uint8_t> make_direct_pict(uint16_t pixel_size, uint16_t pack_type,
                                     size_t width, bool with_region = false)
{
  std::vector<uint8_t> bytes;
  const auto rect = [&] {
    append_u16(bytes, 0);
    append_u16(bytes, 0);
    append_u16(bytes, 2);
    append_u16(bytes, static_cast<uint16_t>(width));
  };
  append_u16(bytes, 0);
  rect();
  append_u16(bytes, with_region ? 0x009b : 0x009a);
  append_u32(bytes, 0x000000ff);
  const size_t row_bytes = width * (pixel_size / 8);
  append_u16(bytes, static_cast<uint16_t>(0x8000 | row_bytes));
  rect();
  append_u16(bytes, 0);
  append_u16(bytes, pack_type);
  append_u32(bytes, 0);
  append_u32(bytes, 72u << 16);
  append_u32(bytes, 72u << 16);
  append_u16(bytes, 16);
  append_u16(bytes, pixel_size);
  append_u16(bytes, 3);
  append_u16(bytes, pixel_size == 16 ? 5 : 8);
  append_u32(bytes, 0);
  append_u32(bytes, 0);
  append_u32(bytes, 0);
  rect();
  rect();
  append_u16(bytes, 64);
  if (with_region) {
    append_u16(bytes, 10);
    rect();
  }
  for (size_t y = 0; y < 2; ++y) {
    const bool unpacked = row_bytes < 8 || pack_type == 1;
    std::vector<uint8_t> row;
    if (pixel_size == 16) {
      for (size_t x = 0; x < width; ++x)
        append_u16(row, y == 0 ? 0x7c00 : 0x03e0);
    } else if (!unpacked && (pack_type == 0 || pack_type == 4)) {
      for (uint8_t component : {0x12, 0x80, 0xe7})
        row.insert(row.end(), width, static_cast<uint8_t>(component + y));
    } else {
      for (size_t x = 0; x < width; ++x) {
        if (unpacked)
          row.push_back(0);
        for (uint8_t component : {0x12, 0x80, 0xe7})
          row.push_back(static_cast<uint8_t>(component + y));
      }
    }
    if (unpacked || pack_type == 2) {
      bytes.insert(bytes.end(), row.begin(), row.end());
      continue;
    }
    std::vector<uint8_t> packed;
    const size_t unit = pixel_size == 16 ? 2 : 1;
    // Cover literal runs, repeated words/components, and the PackBits no-op.
    packed.push_back(0x80);
    if (y == 0) {
      for (size_t start = 0; start < row.size();) {
        const size_t count = std::min<size_t>(128, (row.size() - start) / unit);
        packed.push_back(static_cast<uint8_t>(count - 1));
        packed.insert(packed.end(), row.begin() + start, row.begin() + start + count * unit);
        start += count * unit;
      }
    } else {
      for (size_t start = 0; start < row.size(); start += width * unit) {
        packed.push_back(static_cast<uint8_t>(257 - width));
        packed.insert(packed.end(), row.begin() + start, row.begin() + start + unit);
      }
    }
    if (row_bytes > 250)
      append_u16(bytes, static_cast<uint16_t>(packed.size()));
    else
      bytes.push_back(static_cast<uint8_t>(packed.size()));
    bytes.insert(bytes.end(), packed.begin(), packed.end());
  }
  append_u16(bytes, 0x00ff);
  return bytes;
}

bool decodes_direct_pixels()
{
  for (uint16_t size : {16, 32}) {
    for (uint16_t pack : {0, 1, 2, 3, 4}) {
      if ((size == 16 && (pack == 2 || pack == 4)) || (size == 32 && pack == 3))
        continue;
      for (size_t width : {size_t{1}, size_t{4}, size_t{63}}) {
        for (bool region : {false, true}) {
          const auto picture = make_direct_pict(size, pack, width, region);
          ClassixDecodedPICT decoded = ClassixDecodePICT(picture.data(), picture.size());
          if (decoded.image == nullptr) {
            std::fprintf(stderr, "DirectBits size=%u pack=%u width=%zu region=%d failed\n",
                         size, pack, width, region);
            return false;
          }
          CFDataRef pixels = CGDataProviderCopyData(CGImageGetDataProvider(decoded.image));
          bool valid = pixels != nullptr && CFDataGetLength(pixels) == width * 2 * 4 &&
              decoded.width == width && decoded.height == 2 && decoded.indices.empty();
          if (valid) {
            const uint8_t* data = CFDataGetBytePtr(pixels);
            for (size_t y = 0; y < 2; ++y) {
              for (size_t x = 0; x < width; ++x) {
                const size_t at = (y * width + x) * 4;
                valid = valid && data[at] == (size == 16 ? (y == 0 ? 255 : 0) : 0x12 + y) &&
                    data[at + 1] == (size == 16 ? (y == 1 ? 255 : 0) : 0x80 + y) &&
                    data[at + 2] == (size == 16 ? 0 : 0xe7 + y) && data[at + 3] == 255;
              }
            }
          }
          if (pixels != nullptr)
            CFRelease(pixels);
          CGImageRelease(decoded.image);
          if (!valid) {
            std::fprintf(stderr, "DirectBits pixels or palette metadata are incorrect\n");
            return false;
          }
        }
      }
    }
  }
  return true;
}

bool rejects_malformed_direct_pixels()
{
  const auto rejects = [](const std::vector<uint8_t>& picture, size_t length) {
    CGImageRef image = ClassixCreateImageFromPICT(picture.data(), length);
    if (image == nullptr)
      return true;
    CGImageRelease(image);
    std::fprintf(stderr, "malformed DirectBits was accepted\n");
    return false;
  };
  for (uint16_t size : {16, 32}) {
    const auto picture = make_direct_pict(size, size == 16 ? 3 : 4, 4, true);
    for (size_t end = 0; end < picture.size() - 2; ++end) {
      if (!rejects(picture, end))
        return false;
    }
    for (const auto& change : std::vector<std::pair<size_t, uint16_t>>{
             {16, 0x8001}, {22, 4097}, {28, 5}, {46, 4}, {48, 6},
             {64, 1}, {78, 1}, {80, 12}, {88, 1}}) {
      auto invalid = picture;
      invalid[change.first] = static_cast<uint8_t>(change.second >> 8);
      invalid[change.first + 1] = static_cast<uint8_t>(change.second);
      if (!rejects(invalid, invalid.size()))
        return false;
    }
    auto overflow = picture;
    overflow[91] = 127;
    if (!rejects(overflow, overflow.size()))
      return false;
    auto unsupported = picture;
    unsupported[29] = 5;
    if (!rejects(unsupported, unsupported.size()))
      return false;
  }
  return true;
}

bool ignores_incidental_direct_opcodes()
{
  for (uint8_t opcode : {0x9a, 0x9b}) {
    auto picture = make_pict(false, true, 8, 200, 200);
    const std::vector<uint8_t> comment{0x00, 0xa1, 0x00, 0x00, 0x00, 0x02, 0x00, opcode};
    picture.insert(picture.begin() + 10, comment.begin(), comment.end());
    picture[0] = static_cast<uint8_t>(picture.size() >> 8);
    picture[1] = static_cast<uint8_t>(picture.size());
    ClassixDecodedPICT decoded = ClassixDecodePICT(picture.data(), picture.size());
    if (decoded.image == nullptr) {
      std::fprintf(stderr, "incidental DirectBits opcode blocked indexed PICT decoding\n");
      return false;
    }
    CFDataRef pixels = CGDataProviderCopyData(CGImageGetDataProvider(decoded.image));
    const bool valid = decoded.width == 1 && decoded.height == 1 &&
        CGImageGetWidth(decoded.image) == 1 && CGImageGetHeight(decoded.image) == 1 &&
        decoded.indices == std::vector<uint8_t>{200} && decoded.colors[200] == 0 &&
        decoded.colors[1] == 0xff0000 &&
        pixels != nullptr && CFDataGetLength(pixels) == 4 &&
        CFDataGetBytePtr(pixels)[0] == 0 && CFDataGetBytePtr(pixels)[1] == 0 &&
        CFDataGetBytePtr(pixels)[2] == 0 && CFDataGetBytePtr(pixels)[3] == 255;
    if (pixels != nullptr)
      CFRelease(pixels);
    CGImageRelease(decoded.image);
    if (!valid) {
      std::fprintf(stderr, "incidental DirectBits opcode changed indexed PICT pixels or palette\n");
      return false;
    }
  }
  return true;
}

std::vector<uint8_t> make_monochrome_pict(bool version_one, bool packed,
                                         bool region, size_t width,
                                         size_t* pixel_end = nullptr)
{
  std::vector<uint8_t> bytes;
  const auto rect = [&] {
    append_u16(bytes, 0xfffe);
    append_u16(bytes, 3);
    append_u16(bytes, 0);
    append_u16(bytes, static_cast<uint16_t>(width + 3));
  };
  append_u16(bytes, 0);
  rect();
  if (version_one) {
    bytes.push_back(0x11);
    bytes.push_back(0x01);
  } else {
    append_u16(bytes, 0x0011);
    append_u16(bytes, 0x02ff);
  }
  const uint8_t opcode = (packed ? 0x98 : 0x90) | (region ? 1 : 0);
  if (!version_one)
    bytes.push_back(0);
  bytes.push_back(opcode);
  const size_t row_bytes = (width + 7) / 8;
  append_u16(bytes, static_cast<uint16_t>(row_bytes));
  rect();
  rect();
  rect();
  append_u16(bytes, 0);
  if (region) {
    append_u16(bytes, 10);
    rect();
  }
  for (size_t y = 0; y < 2; ++y) {
    const uint8_t value = y == 0 ? 0xa5 : 0x5a;
    if (!packed || row_bytes < 8) {
      bytes.insert(bytes.end(), row_bytes, value);
      continue;
    }
    std::vector<uint8_t> row{0x80};
    for (size_t start = 0; start < row_bytes;) {
      const size_t count = std::min<size_t>(128, row_bytes - start);
      if (y == 0) {
        row.push_back(static_cast<uint8_t>(count - 1));
        row.insert(row.end(), count, value);
      } else {
        row.push_back(static_cast<uint8_t>(257 - count));
        row.push_back(value);
      }
      start += count;
    }
    if (row_bytes > 250)
      append_u16(bytes, static_cast<uint16_t>(row.size()));
    else
      bytes.push_back(static_cast<uint8_t>(row.size()));
    bytes.insert(bytes.end(), row.begin(), row.end());
  }
  if (pixel_end != nullptr)
    *pixel_end = bytes.size();
  if (!version_one) {
    if (bytes.size() % 2 != 0)
      bytes.push_back(0);
    bytes.push_back(0);
  }
  bytes.push_back(0xff);
  bytes[0] = static_cast<uint8_t>(bytes.size() >> 8);
  bytes[1] = static_cast<uint8_t>(bytes.size());
  return bytes;
}

bool decodes_monochrome_pictures()
{
  for (bool version_one : {false, true}) {
    for (bool packed : {false, true}) {
      for (bool region : {false, true}) {
        for (size_t width : {size_t{9}, size_t{65}, size_t{2001}}) {
          const auto picture = make_monochrome_pict(version_one, packed, region, width);
          ClassixDecodedPICT decoded = ClassixDecodePICT(picture.data(), picture.size());
          if (decoded.image == nullptr) {
            std::fprintf(stderr, "monochrome PICT version=%d packed=%d region=%d width=%zu failed\n",
                         version_one ? 1 : 2, packed, region, width);
            return false;
          }
          CFDataRef pixels = CGDataProviderCopyData(CGImageGetDataProvider(decoded.image));
          bool valid = pixels != nullptr && CFDataGetLength(pixels) == width * 2 * 4 &&
              decoded.width == width && decoded.height == 2 && decoded.indices.empty();
          if (valid) {
            const uint8_t* data = CFDataGetBytePtr(pixels);
            for (size_t y = 0; y < 2; ++y) {
              const uint8_t pattern = y == 0 ? 0xa5 : 0x5a;
              for (size_t x = 0; x < width; ++x) {
                const uint8_t expected = (pattern & (0x80 >> (x % 8))) != 0 ? 0 : 255;
                const size_t at = (y * width + x) * 4;
                valid = valid && data[at] == expected && data[at + 1] == expected &&
                    data[at + 2] == expected && data[at + 3] == 255;
              }
            }
          }
          if (pixels != nullptr)
            CFRelease(pixels);
          CGImageRelease(decoded.image);
          if (!valid) {
            std::fprintf(stderr, "monochrome PICT bit order, colors, or dimensions incorrect\n");
            return false;
          }
        }
      }
    }
  }
  return true;
}

bool rejects_malformed_monochrome_pictures()
{
  const auto rejects = [](const std::vector<uint8_t>& picture, size_t length) {
    CGImageRef image = ClassixCreateImageFromPICT(picture.data(), length);
    if (image == nullptr)
      return true;
    CGImageRelease(image);
    std::fprintf(stderr, "malformed monochrome PICT was accepted\n");
    return false;
  };
  for (bool version_one : {false, true}) {
    size_t pixel_end;
    const auto picture = make_monochrome_pict(version_one, true, true, 65, &pixel_end);
    for (size_t end = 0; end < pixel_end; ++end) {
      if (!rejects(picture, end))
        return false;
    }
    const size_t row_offset = version_one ? 13 : 16;
    for (const auto& change : std::vector<std::pair<size_t, uint16_t>>{
             {0, 0}, {0, 0x400a}, {6, 4096}, {12, 4}, {26, 1}, {28, 12}, {36, 4}}) {
      auto invalid = picture;
      invalid[row_offset + change.first] = static_cast<uint8_t>(change.second >> 8);
      invalid[row_offset + change.first + 1] = static_cast<uint8_t>(change.second);
      if (!rejects(invalid, invalid.size()))
        return false;
    }
    auto overflow = picture;
    overflow[row_offset + 39] = 127;
    if (!rejects(overflow, overflow.size()))
      return false;
  }
  return true;
}

bool composites_picture_strips()
{
  // Version 1 pictures split large bitmaps into strips, each placed at its
  // own destination inside the picture frame.
  std::vector<uint8_t> bytes;
  append_u16(bytes, 0);
  append_rect(bytes, 0, 0, 4, 8);
  bytes.push_back(0x11);
  bytes.push_back(0x01);
  for (int strip = 0; strip < 2; ++strip) {
    const int16_t top = static_cast<int16_t>(strip * 2);
    bytes.push_back(0x90);
    append_u16(bytes, 2);
    append_rect(bytes, top, 0, top + 2, 8);
    append_rect(bytes, top, 0, top + 2, 8);
    append_rect(bytes, top, 0, top + 2, 8);
    append_u16(bytes, 0);
    for (int y = 0; y < 2; ++y) {
      bytes.push_back(strip == 0 ? 0xf0 : 0x0f);
      bytes.push_back(0);
    }
  }
  bytes.push_back(0xff);
  bytes[1] = static_cast<uint8_t>(bytes.size());
  ClassixDecodedPICT decoded = ClassixDecodePICT(bytes.data(), bytes.size());
  if (decoded.image == nullptr) {
    std::fprintf(stderr, "striped PICT failed to decode\n");
    return false;
  }
  CFDataRef pixels = CGDataProviderCopyData(CGImageGetDataProvider(decoded.image));
  bool valid = pixels != nullptr && decoded.width == 8 && decoded.height == 4 &&
      CGImageGetWidth(decoded.image) == 8 && CGImageGetHeight(decoded.image) == 4 &&
      CGImageGetBytesPerRow(decoded.image) == 32;
  if (valid) {
    const uint8_t* data = CFDataGetBytePtr(pixels);
    for (size_t y = 0; y < 4; ++y)
      for (size_t x = 0; x < 8; ++x) {
        const bool black = y < 2 ? x < 4 : x >= 4;
        const size_t at = (y * 8 + x) * 4;
        valid = valid && data[at] == (black ? 0 : 255) && data[at + 3] == 255;
      }
  }
  if (pixels != nullptr)
    CFRelease(pixels);
  CGImageRelease(decoded.image);
  if (!valid)
    std::fprintf(stderr, "striped PICT strips were not placed in the picture frame\n");
  return valid;
}

std::vector<uint8_t> make_cropped_indexed_pict(size_t* source_offset = nullptr)
{
  std::vector<uint8_t> bytes;
  append_u16(bytes, 0);
  append_rect(bytes, 20, 30, 22, 34);
  append_u16(bytes, 0x0098);
  append_u16(bytes, 0x8008);
  append_rect(bytes, -4, 10, 0, 17);
  append_u16(bytes, 0);
  append_u16(bytes, 0);
  append_u32(bytes, 0);
  append_u32(bytes, 72u << 16);
  append_u32(bytes, 72u << 16);
  append_u16(bytes, 0);
  append_u16(bytes, 2);
  append_u16(bytes, 1);
  append_u16(bytes, 2);
  append_u32(bytes, 0);
  append_u32(bytes, 0);
  append_u32(bytes, 0);
  append_u32(bytes, 0);
  append_u16(bytes, 0);
  append_u16(bytes, 3);
  const uint32_t colors[] = {0, 0xff0000, 0x00ff00, 0x0000ff};
  for (uint16_t i = 0; i < 4; ++i) {
    append_u16(bytes, i);
    append_u16(bytes, ((colors[i] >> 16) & 255) * 257);
    append_u16(bytes, ((colors[i] >> 8) & 255) * 257);
    append_u16(bytes, (colors[i] & 255) * 257);
  }
  if (source_offset != nullptr)
    *source_offset = bytes.size();
  append_rect(bytes, -3, 11, -1, 15);
  append_rect(bytes, 20, 30, 22, 34);
  append_u16(bytes, 0);
  for (size_t y = 0; y < 4; ++y) {
    std::array<uint8_t, 8> row{};
    for (size_t x = 0; x < 7; ++x)
      row[x / 4] |= static_cast<uint8_t>(((x + 2 * y) % 4) << (6 - 2 * (x % 4)));
    bytes.push_back(9);
    bytes.push_back(7);
    bytes.insert(bytes.end(), row.begin(), row.end());
  }
  append_u16(bytes, 0x00ff);
  bytes[0] = static_cast<uint8_t>(bytes.size() >> 8);
  bytes[1] = static_cast<uint8_t>(bytes.size());
  return bytes;
}

bool crops_indexed_source_rectangles()
{
  const auto picture = make_cropped_indexed_pict();
  ClassixDecodedPICT decoded = ClassixDecodePICT(picture.data(), picture.size());
  if (decoded.image == nullptr)
    return false;
  CFDataRef pixels = CGDataProviderCopyData(CGImageGetDataProvider(decoded.image));
  const std::array<uint32_t, 4> colors{0, 0xff0000, 0x00ff00, 0x0000ff};
  bool valid = pixels != nullptr && CFDataGetLength(pixels) == 32 &&
      decoded.width == 4 && decoded.height == 2 && decoded.indices.size() == 8 &&
      CGImageGetWidth(decoded.image) == 4 && CGImageGetHeight(decoded.image) == 2;
  if (valid) {
    const uint8_t* data = CFDataGetBytePtr(pixels);
    for (size_t y = 0; y < 2; ++y) {
      for (size_t x = 0; x < 4; ++x) {
        const uint8_t index = (x + 1 + 2 * (y + 1)) % 4;
        const size_t at = y * 4 + x;
        const uint32_t color = colors[index];
        valid = valid && decoded.indices[at] == index && decoded.colors[index] == color &&
            data[at * 4] == ((color >> 16) & 255) &&
            data[at * 4 + 1] == ((color >> 8) & 255) &&
            data[at * 4 + 2] == (color & 255) && data[at * 4 + 3] == 255;
      }
    }
  }
  if (pixels != nullptr)
    CFRelease(pixels);
  CGImageRelease(decoded.image);
  if (!valid)
    std::fprintf(stderr, "indexed source crop lost its pixels, palette, or dimensions\n");
  return valid;
}

bool rejects_invalid_source_crops()
{
  const auto rejects = [](const std::vector<uint8_t>& picture, size_t length) {
    CGImageRef image = ClassixCreateImageFromPICT(picture.data(), length);
    if (image == nullptr)
      return true;
    CGImageRelease(image);
    std::fprintf(stderr, "invalid source crop was accepted\n");
    return false;
  };
  size_t source_offset;
  const auto picture = make_cropped_indexed_pict(&source_offset);
  for (const auto& rect : std::vector<std::array<int16_t, 4>>{
           {-3, 9, -1, 13}, {-3, 14, -1, 18}, {-5, 11, -3, 15},
           {-1, 11, 1, 15}, {-1, 11, -1, 15}, {-3, 15, -1, 11}}) {
    auto invalid = picture;
    overwrite_rect(invalid, source_offset, rect[0], rect[1], rect[2], rect[3]);
    overwrite_rect(invalid, source_offset + 8, 20, 30,
                   20 + rect[2] - rect[0], 30 + rect[3] - rect[1]);
    if (!rejects(invalid, invalid.size()))
      return false;
  }
  // Rows beyond the crop still must be present and correctly encoded.
  return rejects(picture, picture.size() - 12);
}

bool crops_direct_and_monochrome_sources()
{
  for (uint16_t size : {16, 32}) {
    auto picture = make_direct_pict(size, size == 16 ? 3 : 4, 4, true);
    overwrite_rect(picture, 62, 1, 1, 2, 3);
    overwrite_rect(picture, 70, 0, 0, 1, 2);
    ClassixDecodedPICT decoded = ClassixDecodePICT(picture.data(), picture.size());
    if (decoded.image == nullptr)
      return false;
    CFDataRef pixels = CGDataProviderCopyData(CGImageGetDataProvider(decoded.image));
    bool valid = pixels != nullptr && CFDataGetLength(pixels) == 8 &&
        decoded.width == 2 && decoded.height == 1 && decoded.indices.empty();
    if (valid) {
      const uint8_t* data = CFDataGetBytePtr(pixels);
      for (size_t x = 0; x < 2; ++x)
        valid = valid && data[x * 4] == (size == 16 ? 0 : 0x13) &&
            data[x * 4 + 1] == (size == 16 ? 255 : 0x81) &&
            data[x * 4 + 2] == (size == 16 ? 0 : 0xe8) && data[x * 4 + 3] == 255;
    }
    if (pixels != nullptr)
      CFRelease(pixels);
    CGImageRelease(decoded.image);
    if (!valid)
      return false;
  }
  for (bool version_one : {false, true}) {
    auto picture = make_monochrome_pict(version_one, true, false, 65);
    const size_t row_offset = version_one ? 13 : 16;
    overwrite_rect(picture, row_offset + 10, -1, 4, 0, 13);
    overwrite_rect(picture, row_offset + 18, 0, 0, 1, 9);
    ClassixDecodedPICT decoded = ClassixDecodePICT(picture.data(), picture.size());
    if (decoded.image == nullptr)
      return false;
    CFDataRef pixels = CGDataProviderCopyData(CGImageGetDataProvider(decoded.image));
    bool valid = pixels != nullptr && CFDataGetLength(pixels) == 36 &&
        decoded.width == 9 && decoded.height == 1 && decoded.indices.empty();
    if (valid) {
      const uint8_t* data = CFDataGetBytePtr(pixels);
      for (size_t x = 0; x < 9; ++x) {
        const uint8_t expected = (0x5a & (0x80 >> ((x + 1) % 8))) != 0 ? 0 : 255;
        valid = valid && data[x * 4] == expected && data[x * 4 + 1] == expected &&
            data[x * 4 + 2] == expected && data[x * 4 + 3] == 255;
      }
    }
    if (pixels != nullptr)
      CFRelease(pixels);
    CGImageRelease(decoded.image);
    if (!valid)
      return false;
  }
  return true;
}

bool direct_pixels_invalidate_palette_indices()
{
  ClassixDecodedPICT indexed;
  indexed.width = 2;
  indexed.height = 1;
  indexed.indices = {10, 10};
  indexed.colors[10] = 0x112233;
  std::array<uint8_t, 8> pixels{0, 0x11, 0x22, 0x33, 0, 0x11, 0x22, 0x33};
  CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
  CGContextRef context = CGBitmapContextCreate(pixels.data(), 2, 1, 8, 8, space,
      static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(space);
  if (context == nullptr)
    return false;
  ClassixDecodedPICT direct;
  direct.width = direct.height = 1;
  bool valid = ClassixTrackPictPalettePixels(context, 1, CGRectMake(0, 0, 1, 1), direct) == 0;
  ClassixTrackPictPalettePixels(context, 1, CGRectMake(0, 0, 2, 1), indexed);
  valid = valid &&
      ClassixTrackPictPalettePixels(context, 1, CGRectMake(0, 0, 1, 1), direct) == 0;
  const uint32_t replacement = 0xaabbcc;
  valid = valid && ClassixApplyPictPalettePixels(10, &replacement, 1) == 1 &&
      pixels[1] == 0x11 && pixels[5] == 0xaa;
  ClassixForgetPictPalettePixels(context);
  CGContextRelease(context);
  if (!valid)
    std::fprintf(stderr, "direct PICT pixels retained stale palette indices\n");
  return valid;
}

bool applies_palette_updates_by_index()
{
  std::vector<uint8_t> pixels(32, 0xee);
  const std::array<uint32_t, 256> old_palette = [] {
    std::array<uint32_t, 256> palette{};
    palette[179] = 0x102030;
    palette[180] = 0x102030;
    return palette;
  }();
  std::array<uint32_t, 256> current_palette = old_palette;
  std::vector<uint16_t> indices = {
      179, 180, 0xffff,
      180, 179, 0xffff,
  };
  for (size_t offset : {size_t{0}, size_t{4}, size_t{16}, size_t{20}}) {
    pixels[offset] = 0xff;
    pixels[offset + 1] = 0x10;
    pixels[offset + 2] = 0x20;
    pixels[offset + 3] = 0x30;
  }
  const uint32_t first_update[] = {0x405060, 0x708090};
  const size_t recolored = ClassixApplyPaletteToIndexedPixels(
      pixels.data(), 3, 2, 16, indices.data(), current_palette, 179,
      first_update, 2);
  const uint32_t second_update[] = {0x0a0b0c, 0x0d0e0f};
  const size_t recolored_again = ClassixApplyPaletteToIndexedPixels(
      pixels.data(), 3, 2, 16, indices.data(), current_palette, 179,
      second_update, 2);
  const bool valid = recolored == 4 && recolored_again == 4 &&
      pixels[0] == 0xff && pixels[4] == 0xff &&
      pixels[1] == 0x0a && pixels[2] == 0x0b && pixels[3] == 0x0c &&
      pixels[5] == 0x0d && pixels[6] == 0x0e && pixels[7] == 0x0f &&
      pixels[17] == 0x0d && pixels[18] == 0x0e && pixels[19] == 0x0f &&
      pixels[21] == 0x0a && pixels[22] == 0x0b && pixels[23] == 0x0c &&
      pixels[8] == 0xee && pixels[12] == 0xee && pixels[24] == 0xee;
  if (!valid)
    std::fprintf(stderr, "palette updates did not follow retained pixel indices\n");
  return valid;
}

bool palette_updates_invalidate_the_full_surface()
{
  ClassixDecodedPICT picture;
  picture.width = 4;
  picture.height = 4;
  picture.indices.assign(16, 180);
  picture.indices[5] = 179;
  picture.colors[179] = 0x102030;
  picture.colors[180] = 0x405060;

  std::vector<uint8_t> pixels(4 * 4 * 4);
  for (size_t i = 0; i < picture.indices.size(); ++i) {
    const uint32_t color = picture.colors[picture.indices[i]];
    pixels[i * 4] = 0xff;
    pixels[i * 4 + 1] = static_cast<uint8_t>(color >> 16);
    pixels[i * 4 + 2] = static_cast<uint8_t>(color >> 8);
    pixels[i * 4 + 3] = static_cast<uint8_t>(color);
  }
  CGColorSpaceRef color_space = CGColorSpaceCreateDeviceRGB();
  const CGBitmapInfo bitmap_info =
      static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) |
      kCGBitmapByteOrder32Big;
  CGContextRef context = CGBitmapContextCreate(
      pixels.data(), 4, 4, 8, 4 * 4, color_space, bitmap_info);
  CGColorSpaceRelease(color_space);
  if (context == nullptr) {
    std::fprintf(stderr, "palette dirty-region test could not create a bitmap\n");
    return false;
  }

  ClassixTrackPictPalettePixels(context, 1, CGRectMake(0, 0, 4, 4), picture);
  const uint32_t new_color = 0xaabbcc;
  std::vector<ClassixPaletteSurfaceUpdate> updates;
  const size_t recolored =
      ClassixApplyPictPalettePixels(179, &new_color, 1, &updates);
  const bool valid = recolored == 1 && updates.size() == 1 &&
      updates[0].pixelCount == 1 &&
      CGRectGetWidth(updates[0].dirtyRect) == 4 &&
      CGRectGetHeight(updates[0].dirtyRect) == 4;
  ClassixForgetPictPalettePixels(context);
  CGContextRelease(context);
  if (!valid)
    std::fprintf(stderr,
                 "sparse palette update did not invalidate the full surface\n");
  return valid;
}

bool tracks_full_size_and_mirrored_palette_indices()
{
  ClassixDecodedPICT picture;
  picture.width = 640;
  picture.height = 480;
  picture.indices.resize(picture.width * picture.height);
  for (size_t y = 0; y < picture.height; ++y)
    for (size_t x = 0; x < picture.width; ++x)
      picture.indices[y * picture.width + x] = (x + 3 * y) % 256;
  CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
  CGContextRef context = CGBitmapContextCreate(nullptr, picture.width, picture.height,
      8, picture.width * 4, space,
      static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(space);
  if (!context) return false;
  const CGRect bounds = CGRectMake(0, 0, picture.width, picture.height);
  std::array<uint32_t, 256> colors{};
  std::vector<uint16_t> indices;
  bool valid = ClassixTrackPictPalettePixels(context, 1, bounds, picture) ==
          picture.indices.size() &&
      ClassixGetPictPalettePixels(context, colors, indices) &&
      indices.size() == picture.indices.size() &&
      std::equal(indices.begin(), indices.end(), picture.indices.begin());
  CGContextTranslateCTM(context, picture.width, 0);
  CGContextScaleCTM(context, -1, 1);
  valid = valid && ClassixTrackPictPalettePixels(context, 1, bounds, picture) ==
          picture.indices.size() &&
      ClassixGetPictPalettePixels(context, colors, indices);
  for (size_t y = 0; valid && y < picture.height; ++y)
    for (size_t x = 0; valid && x < picture.width; ++x)
      valid = indices[y * picture.width + x] ==
          picture.indices[y * picture.width + picture.width - 1 - x];
  ClassixForgetPictPalettePixels(context);
  CGContextRelease(context);
  if (!valid)
    std::fprintf(stderr, "full-size or mirrored palette indices were incorrect\n");
  return valid;
}

bool copies_palette_indices_between_contexts()
{
  ClassixDecodedPICT decoded;
  decoded.width = 2;
  decoded.height = 2;
  decoded.indices = {179, 180, 181, 182};
  decoded.colors[179] = 0x100000;
  decoded.colors[180] = 0x200000;
  decoded.colors[181] = 0x300000;
  decoded.colors[182] = 0x400000;
  const uint32_t new_colors[] = {0xa00000, 0xb00000, 0xc00000, 0xd00000};

  std::vector<uint8_t> source_pixels(2 * 2 * 4);
  std::vector<uint8_t> destination_pixels(4 * 4 * 4);
  const auto set_pixel = [](std::vector<uint8_t>& pixels, size_t width,
                            size_t x, size_t y, uint32_t color) {
    uint8_t* pixel = pixels.data() + (y * width + x) * 4;
    pixel[0] = 0xff;
    pixel[1] = static_cast<uint8_t>(color >> 16);
    pixel[2] = static_cast<uint8_t>(color >> 8);
    pixel[3] = static_cast<uint8_t>(color);
  };
  const auto color_for_index = [&decoded](uint16_t index) {
    return decoded.colors[index];
  };
  for (size_t y = 0; y < 2; ++y) {
    for (size_t x = 0; x < 2; ++x)
      set_pixel(source_pixels, 2, x, y,
                color_for_index(decoded.indices[y * 2 + x]));
  }
  for (size_t y = 0; y < 4; ++y) {
    for (size_t x = 0; x < 4; ++x) {
      const uint16_t index = decoded.indices[(y / 2) * 2 + x / 2];
      set_pixel(destination_pixels, 4, x, y, color_for_index(index));
    }
  }
  CGColorSpaceRef color_space = CGColorSpaceCreateDeviceRGB();
  const CGBitmapInfo bitmap_info =
      static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) |
      kCGBitmapByteOrder32Big;
  CGContextRef source = CGBitmapContextCreate(
      source_pixels.data(), 2, 2, 8, 2 * 4, color_space,
      bitmap_info);
  CGContextRef destination = CGBitmapContextCreate(
      destination_pixels.data(), 4, 4, 8, 4 * 4, color_space,
      bitmap_info);
  CGColorSpaceRelease(color_space);
  if (source == nullptr || destination == nullptr) {
    if (source != nullptr)
      CGContextRelease(source);
    if (destination != nullptr)
      CGContextRelease(destination);
    return false;
  }

  uint8_t* source_data =
      static_cast<uint8_t*>(CGBitmapContextGetData(source));
  uint8_t* destination_data =
      static_cast<uint8_t*>(CGBitmapContextGetData(destination));

  const CGRect source_rect = CGRectMake(0, 0, 2, 2);
  const CGRect destination_rect = CGRectMake(0, 0, 4, 4);
  ClassixTrackPictPalettePixels(source, 1, source_rect, decoded);
  const size_t copied = ClassixCopyPictPalettePixels(
      source, 1, destination, 2, destination_rect, destination_rect);
  std::vector<ClassixPaletteSurfaceUpdate> updates;
  const size_t recolored =
      ClassixApplyPictPalettePixels(179, new_colors, 4, &updates);
  bool source_valid = true;
  for (size_t y = 0; y < 2; ++y) {
    for (size_t x = 0; x < 2; ++x) {
      const uint16_t index = decoded.indices[y * 2 + x];
      const uint8_t* pixel = source_data + (y * 2 + x) * 4;
      const uint32_t expected = new_colors[index - 179];
      source_valid = source_valid && pixel[1] == (expected >> 16) &&
          pixel[2] == ((expected >> 8) & 0xff) &&
          pixel[3] == (expected & 0xff);
    }
  }
  bool destination_valid = true;
  for (size_t y = 0; y < 4; ++y) {
    for (size_t x = 0; x < 4; ++x) {
      const uint16_t index = decoded.indices[(y / 2) * 2 + x / 2];
      const uint8_t* pixel = destination_data + (y * 4 + x) * 4;
      const uint32_t expected = new_colors[index - 179];
      destination_valid = destination_valid && pixel[1] == (expected >> 16) &&
          pixel[2] == ((expected >> 8) & 0xff) &&
          pixel[3] == (expected & 0xff);
    }
  }
  bool updates_valid = updates.size() == 2;
  for (const ClassixPaletteSurfaceUpdate& update : updates) {
    const bool is_source = update.portAddress == 1;
    const bool is_destination = update.portAddress == 2;
    updates_valid = updates_valid && (is_source || is_destination) &&
        update.pixelCount == (is_source ? 4 : 16) &&
        CGRectGetWidth(update.dirtyRect) == (is_source ? 2 : 4) &&
        CGRectGetHeight(update.dirtyRect) == (is_source ? 2 : 4);
  }
  bool valid = copied == 16 && recolored == 20 &&
      source_valid && destination_valid && updates_valid;
  ClassixForgetPictPalettePixels(destination);
  for (size_t y = 0; y < 4; ++y)
    for (size_t x = 0; x < 4; ++x)
      set_pixel(destination_pixels, 4, x, y, 0xffffff);
  set_pixel(destination_pixels, 4, 0, 0, new_colors[0]);
  const size_t clipped = ClassixCopyPictPalettePixels(
      source, 1, destination, 2, CGRectMake(0, 3, 1, 1), destination_rect);
  const uint32_t clipped_color = 0xabcdef;
  const size_t clipped_recolored =
      ClassixApplyPictPalettePixels(179, &clipped_color, 1);
  valid = valid && clipped == 1 && clipped_recolored == 2 &&
      destination_data[1] == 0xab && destination_data[2] == 0xcd &&
      destination_data[3] == 0xef && destination_data[4 * 4 * 3 + 1] == 0xff;
  ClassixForgetPictPalettePixels(source);
  ClassixForgetPictPalettePixels(destination);
  CGContextRelease(source);
  CGContextRelease(destination);
  if (!valid) {
    std::fprintf(stderr,
                 "scaled CopyBits failure: copied=%zu recolored=%zu "
                 "source=%d destination=%d updates=%zu validUpdates=%d\n",
                 copied, recolored, source_valid, destination_valid,
                 updates.size(), updates_valid);
    for (const ClassixPaletteSurfaceUpdate& update : updates)
      std::fprintf(stderr,
                   "port=%u pixels=%zu dirty=(%.2f,%.2f,%.2f,%.2f)\n",
                   update.portAddress, update.pixelCount,
                   update.dirtyRect.origin.x, update.dirtyRect.origin.y,
                   update.dirtyRect.size.width, update.dirtyRect.size.height);
  }
  return valid;
}

bool direct_indexed_screen_pixels()
{
  std::array<uint32_t, 256> palette{};
  palette[10] = palette[11] = 0x112233;
  palette[12] = 0x445566;
  std::vector<uint8_t> back(4 * 3 * 4, 0);
  std::vector<uint8_t> front(2 * 2 * 4, 0);
  for (auto* buffer : {&back, &front}) {
    for (size_t i = 0; i < buffer->size(); i += 4) {
      (*buffer)[i + 1] = 0x11;
      (*buffer)[i + 2] = 0x22;
      (*buffer)[i + 3] = 0x33;
    }
  }
  std::vector<ClassixIndexedWindow> windows{
      {1, {2, 0, 4, 2}, {2, 0, 4, 2}, front.data(), 2, 2, 8,
       palette, std::vector<uint16_t>(4, 10)},
      {2, {-1, 0, 3, 3}, {-1, 0, 3, 3}, back.data(), 4, 3, 16,
       palette, std::vector<uint16_t>(12, 11)}};
  std::array<uint8_t, 12> screen{};
  ClassixIndexedScreen snapshot;
  snapshot.capture(4, 3, screen.data(), windows);
  if (screen[0] != 11 || screen[2] != 10 || screen[8] != 11)
    return false;
  screen[0] = 12;
  screen[2] = 12;
  const auto changes = snapshot.publish(screen.data(), windows);
  if (changes[0].size() != 1 || changes[1].size() != 1 ||
      back[5] != 0x44 || front[1] != 0x44 || back[13] != 0x11)
    return false;
  // A direct write wins over QuickDraw drawing to the same pixel.
  screen[1] = 12;
  screen[3] = 12;
  back[9] = 0x99;
  snapshot.publish(screen.data(), windows);
  if (back[9] != 0x44 || front[5] != 0x44)
    return false;
  // QuickDraw drawing is pulled back into the screen buffer.
  back[21] = 0x44; back[22] = 0x55; back[23] = 0x66;
  if (!snapshot.publish(screen.data(), windows)[1].empty() || screen[4] != 12)
    return false;
  // Writes outside every window are kept rather than rejected.
  screen[11] = 7;
  if (!snapshot.changed(screen.data()) ||
      !snapshot.publish(screen.data(), windows)[0].empty() || screen[11] != 7 ||
      snapshot.changed(screen.data()))
    return false;
  // A palette change recolors pixels showing the changed entry.
  auto recolored = windows;
  for (auto& window : recolored) window.colors[12] = 0x778899;
  const auto palette_changes = snapshot.publish(screen.data(), recolored);
  if (palette_changes[1].size() != 3 || back[5] != 0x77 || back[21] != 0x77 ||
      front[1] != 0x77 || back[13] != 0x11)
    return false;
  // Closing the front window hands its pixels to the window behind, keeping
  // writes made since the last sync.
  std::vector<ClassixIndexedWindow> behind{recolored[1]};
  screen[6] = 12;
  const auto relaid = snapshot.publish(screen.data(), behind);
  if (relaid.size() != 1 || relaid[0].size() != 1 || back[29] != 0x77 ||
      screen[2] != 11 || screen[0] != 12)
    return false;
  return true;
}

bool direct_pixels_preserve_palette_tracking()
{
  ClassixDecodedPICT picture;
  picture.width = 2;
  picture.height = 1;
  picture.indices = {10, 11};
  picture.colors[10] = picture.colors[11] = 0x112233;
  picture.colors[12] = 0x445566;
  std::array<uint8_t, 8> pixels{0, 0x11, 0x22, 0x33, 0, 0x11, 0x22, 0x33};
  CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
  CGContextRef context = CGBitmapContextCreate(pixels.data(), 2, 1, 8, 8, space,
      static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(space);
  if (!context) return false;
  ClassixTrackPictPalettePixels(context, 1, CGRectMake(0, 0, 2, 1), picture);
  ClassixIndexedWindow window{1, {0, 0, 2, 1}, {0, 0, 2, 1},
      pixels.data(), 2, 1, 8, {}, {}};
  bool valid = ClassixGetPictPalettePixels(context, window.colors, window.indices);
  ClassixIndexedScreen snapshot;
  std::array<uint8_t, 2> screen{};
  snapshot.capture(2, 1, screen.data(), {window});
  valid = valid && screen[0] == 10 && screen[1] == 11;
  screen[1] = 12;
  const auto changes = snapshot.publish(screen.data(), {window});
  ClassixSetPictPalettePixels(context, changes[0]);
  const uint32_t replacement = 0xaabbcc;
  valid = valid && ClassixApplyPictPalettePixels(12, &replacement, 1) == 1 &&
      pixels[5] == 0xaa && pixels[6] == 0xbb && pixels[7] == 0xcc &&
      pixels[1] == 0x11;
  ClassixForgetPictPalettePixels(context);
  CGContextRelease(context);
  return valid;
}

bool direct_indexed_screen_blocks()
{
  constexpr size_t width = 96;
  std::vector<uint8_t> screen(width), pixels(width * 4);
  std::array<uint32_t, 256> colors{};
  colors[1] = 0x112233;
  colors[2] = 0xaabbcc;
  std::vector<ClassixIndexedWindow> windows{
      {1, {0, 0, width, 1}, {0, 0, width, 1}, pixels.data(), width, 1,
       width * 4, colors, {}}};
  ClassixIndexedScreen snapshot;
  snapshot.capture(width, 1, screen.data(), windows);
  screen[33] = 1;
  pixels[70 * 4 + 1] = 0xaa;
  pixels[70 * 4 + 2] = 0xbb;
  pixels[70 * 4 + 3] = 0xcc;
  const auto changes = snapshot.publish(screen.data(), windows);
  if (changes[0].size() != 1 || changes[0][0].x != 33 ||
      pixels[33 * 4 + 1] != 0x11 || screen[70] != 2)
    return false;
  screen[31] = 1;
  pixels[32 * 4 + 1] = 0xaa;
  pixels[32 * 4 + 2] = 0xbb;
  pixels[32 * 4 + 3] = 0xcc;
  const auto boundary = snapshot.publish(screen.data(), windows);
  if (boundary[0].size() != 1 || boundary[0][0].x != 31 || screen[32] != 2)
    return false;
  windows[0].colors[1] = 0x445566;
  const auto recolored = snapshot.publish(screen.data(), windows);
  if (recolored[0].size() != 2 || pixels[31 * 4 + 1] != 0x44 ||
      pixels[33 * 4 + 1] != 0x44 || screen[32] != 2 || screen[70] != 2)
    return false;
  std::vector<uint8_t> front(20 * 4);
  windows.insert(windows.begin(),
      {2, {40, 0, 60, 1}, {40, 0, 60, 1}, front.data(), 20, 1,
       20 * 4, colors, {}});
  snapshot.publish(screen.data(), windows);
  for (size_t x : {39, 40, 59, 60}) screen[x] = 1;
  const auto overlap = snapshot.publish(screen.data(), windows);
  return overlap[0].size() == 2 && overlap[1].size() == 2 &&
      front[1] == 0x11 && front[19 * 4 + 1] == 0x11 &&
      pixels[39 * 4 + 1] == 0x44 && pixels[60 * 4 + 1] == 0x44;
}

bool quickdraw_drawing_is_ordered_before_direct_writes()
{
  constexpr size_t width = 8;
  std::vector<uint8_t> screen(width), pixels(width * 4);
  std::array<uint32_t, 256> colors{};
  colors[1] = 0xffffff;
  std::vector<ClassixIndexedWindow> windows{
      {1, {0, 0, width, 1}, {0, 0, width, 1}, pixels.data(), width, 1,
       width * 4, colors, {}}};
  ClassixIndexedScreen snapshot;
  snapshot.capture(width, 1, screen.data(), windows);
  screen[3] = 1;
  snapshot.publish(screen.data(), windows);
  if (pixels[3 * 4 + 1] != 0xff) return false;
  // QuickDraw erases the window, then the guest writes the same index again.
  std::fill(pixels.begin(), pixels.end(), 0);
  pixels[6 * 4 + 1] = 0xff;
  pixels[6 * 4 + 2] = 0xff;
  pixels[6 * 4 + 3] = 0xff;
  if (!snapshot.pull(screen.data(), windows[0], {0, 0, 5, 1}, nullptr) ||
      screen[3] != 0 || screen[6] != 0)
    return false;
  screen[3] = 1;
  const auto changes = snapshot.publish(screen.data(), windows);
  return changes[0].size() == 1 && pixels[3 * 4 + 1] == 0xff && screen[6] == 1;
}

bool picture_colors_follow_the_destination_palette()
{
  for (uint32_t red : {0xff0000u, 0xfe0000u}) {
    const auto bytes = make_pict(false, true, 8, 1);
    auto picture = ClassixDecodePICT(bytes.data(), bytes.size());
    std::array<uint32_t, 256> colors{};
    std::array<bool, 256> present{};
    colors[1] = 0x0000ff;
    colors[5] = red;
    present[1] = present[5] = true;
    ClassixRemapPictPalette(picture, colors, present);
    if (picture.indices != std::vector<uint8_t>{5} || picture.colors != colors) {
      CGImageRelease(picture.image);
      std::fprintf(stderr, "PICT retained its source palette instead of mapping destination colors\n");
      return false;
    }
    std::array<uint8_t, 4> pixels{};
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef context = CGBitmapContextCreate(pixels.data(), 1, 1, 8, 4, space,
        static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!context) { CGImageRelease(picture.image); return false; }
    CGContextDrawImage(context, CGRectMake(0, 0, 1, 1), picture.image);
    ClassixTrackPictPalettePixels(context, 1, CGRectMake(0, 0, 1, 1), picture);
    const uint32_t green = 0x00ff00;
    const bool valid = pixels[1] == (red >> 16) && pixels[2] == 0 && pixels[3] == 0 &&
        ClassixApplyPictPalettePixels(1, &green, 1) == 0 &&
        ClassixApplyPictPalettePixels(5, &green, 1) == 1 &&
        pixels[1] == 0 && pixels[2] == 255 && pixels[3] == 0;
    ClassixForgetPictPalettePixels(context);
    CGContextRelease(context);
    CGImageRelease(picture.image);
    if (!valid) {
      std::fprintf(stderr, "PICT palette animation recolored source indices rather than destination indices\n");
      return false;
    }
  }
  return true;
}

bool repeated_indexed_copies_keep_animated_colors()
{
  std::array<uint8_t, 4> sourcePixels{0xff, 0x10, 0x20, 0x30};
  std::array<uint8_t, 4> destinationPixels = sourcePixels;
  CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
  const CGBitmapInfo info =
      static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | kCGBitmapByteOrder32Big;
  CGContextRef source = CGBitmapContextCreate(sourcePixels.data(), 1, 1, 8, 4, space, info);
  CGContextRef destination = CGBitmapContextCreate(destinationPixels.data(), 1, 1, 8, 4, space, info);
  CGColorSpaceRelease(space);
  if (!source || !destination) {
    if (source) CGContextRelease(source);
    if (destination) CGContextRelease(destination);
    return false;
  }
  ClassixDecodedPICT picture;
  picture.width = picture.height = 1;
  picture.indices = {17};
  picture.colors[17] = 0x102030;
  const CGRect rect = CGRectMake(0, 0, 1, 1);
  ClassixTrackPictPalettePixels(source, 1, rect, picture);
  bool valid = ClassixCopyPictPalettePixels(source, 1, destination, 2, rect, rect) == 1;
  const uint32_t first = 0x405060;
  valid = valid && ClassixApplyPictPalettePixels(17, &first, 1) == 2;
  ClassixForgetPictPalettePixels(source);
  sourcePixels = {0xff, 0x10, 0x20, 0x30};
  destinationPixels = sourcePixels;
  ClassixTrackPictPalettePixels(source, 1, rect, picture);
  valid = valid && ClassixCopyPictPalettePixels(source, 1, destination, 2, rect, rect) == 1 &&
      destinationPixels[1] == 0x40 && destinationPixels[2] == 0x50 && destinationPixels[3] == 0x60;
  const uint32_t second = 0x708090;
  valid = valid && ClassixApplyPictPalettePixels(17, &second, 1) == 2 &&
      destinationPixels[1] == 0x70 && destinationPixels[2] == 0x80 && destinationPixels[3] == 0x90;
  ClassixForgetPictPalettePixels(source);
  ClassixForgetPictPalettePixels(destination);
  CGContextRelease(source);
  CGContextRelease(destination);
  if (!valid)
    std::fprintf(stderr, "repeated indexed copies lost the animated destination palette\n");
  return valid;
}
}  // namespace

int main()
{
  return decodes(false) && decodes(true) && decodes_large_picture() &&
          respects_color_table_indices() && respects_sequential_color_table_flag() &&
          decodes_direct_pixels() && rejects_malformed_direct_pixels() &&
          ignores_incidental_direct_opcodes() &&
          decodes_monochrome_pictures() && rejects_malformed_monochrome_pictures() &&
          composites_picture_strips() &&
          crops_indexed_source_rectangles() && rejects_invalid_source_crops() &&
          crops_direct_and_monochrome_sources() &&
          direct_pixels_invalidate_palette_indices() &&
          applies_palette_updates_by_index() &&
          palette_updates_invalidate_the_full_surface() &&
          tracks_full_size_and_mirrored_palette_indices() &&
          copies_palette_indices_between_contexts() &&
          direct_indexed_screen_pixels() &&
          direct_pixels_preserve_palette_tracking() &&
          direct_indexed_screen_blocks() &&
          quickdraw_drawing_is_ordered_before_direct_writes() &&
          picture_colors_follow_the_destination_palette() &&
          repeated_indexed_copies_keep_animated_colors() ? 0 : 1;
}
