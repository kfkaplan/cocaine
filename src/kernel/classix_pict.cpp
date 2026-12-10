#include "classix_pict.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace {

bool read_u16(const uint8_t* bytes, size_t length, size_t& offset, uint16_t& value)
{
  if (offset > length || length - offset < 2)
    return false;
  value = (static_cast<uint16_t>(bytes[offset]) << 8) | bytes[offset + 1];
  offset += 2;
  return true;
}

bool read_u32(const uint8_t* bytes, size_t length, size_t& offset)
{
  if (offset > length || length - offset < 4)
    return false;
  offset += 4;
  return true;
}

int16_t signed_word(uint16_t value)
{
  return static_cast<int16_t>(value);
}

struct PictureRect {
  int16_t top;
  int16_t left;
  int16_t bottom;
  int16_t right;
};

bool read_rect(const uint8_t* bytes, size_t length, size_t& offset, PictureRect& rect)
{
  uint16_t top;
  uint16_t left;
  uint16_t bottom;
  uint16_t right;
  if (!read_u16(bytes, length, offset, top) || !read_u16(bytes, length, offset, left) ||
      !read_u16(bytes, length, offset, bottom) || !read_u16(bytes, length, offset, right))
    return false;
  rect = {signed_word(top), signed_word(left), signed_word(bottom), signed_word(right)};
  return true;
}

bool valid_copy_rectangles(const PictureRect& bounds, const PictureRect& source,
                           const PictureRect& destination)
{
  return source.top >= bounds.top && source.left >= bounds.left &&
      source.bottom <= bounds.bottom && source.right <= bounds.right &&
      source.bottom > source.top && source.right > source.left &&
      destination.right - destination.left == source.right - source.left &&
      destination.bottom - destination.top == source.bottom - source.top;
}

void crop_pixel_rows(std::vector<uint8_t>& pixels, size_t bytes_per_pixel,
                     const PictureRect& bounds, const PictureRect& source)
{
  const size_t bitmap_width = bounds.right - bounds.left;
  const size_t width = source.right - source.left;
  const size_t height = source.bottom - source.top;
  const size_t left = source.left - bounds.left;
  const size_t top = source.top - bounds.top;
  // The destination is never after the source, so rows can be cropped in place.
  for (size_t y = 0; y < height; ++y)
    std::memmove(pixels.data() + y * width * bytes_per_pixel,
                 pixels.data() + ((top + y) * bitmap_width + left) * bytes_per_pixel,
                 width * bytes_per_pixel);
  pixels.resize(width * height * bytes_per_pixel);
}

bool decode_packbits(const uint8_t* bytes, size_t length, size_t& offset, size_t row_bytes,
                     std::vector<uint8_t>& row, size_t decoded_bytes = 0,
                     size_t unit_bytes = 1)
{
  if (decoded_bytes == 0)
    decoded_bytes = row_bytes;
  uint16_t encoded_size;
  if (row_bytes <= 250) {
    if (offset >= length)
      return false;
    encoded_size = bytes[offset++];
  } else if (!read_u16(bytes, length, offset, encoded_size)) {
    return false;
  }
  if (offset > length || encoded_size > length - offset)
    return false;

  const size_t end = offset + encoded_size;
  row.clear();
  row.reserve(decoded_bytes);
  while (offset < end) {
    const int8_t control = static_cast<int8_t>(bytes[offset++]);
    if (control >= 0) {
      const size_t count = (static_cast<size_t>(control) + 1) * unit_bytes;
      if (count > end - offset || count > decoded_bytes - row.size())
        return false;
      row.insert(row.end(), bytes + offset, bytes + offset + count);
      offset += count;
    } else if (control != -128) {
      const size_t count = static_cast<size_t>(1 - control) * unit_bytes;
      if (unit_bytes > end - offset || count > decoded_bytes - row.size())
        return false;
      for (size_t i = 0; i < count; i += unit_bytes)
        row.insert(row.end(), bytes + offset, bytes + offset + unit_bytes);
      offset += unit_bytes;
    }
  }
  return row.size() == decoded_bytes;
}

CGImageRef create_rgba_image(const std::vector<uint8_t>& pixels, size_t width, size_t height)
{
  CFDataRef image_data = CFDataCreate(kCFAllocatorDefault, pixels.data(), pixels.size());
  if (image_data == nullptr)
    return nullptr;
  CGDataProviderRef provider = CGDataProviderCreateWithCFData(image_data);
  CFRelease(image_data);
  if (provider == nullptr)
    return nullptr;
  CGColorSpaceRef color_space = CGColorSpaceCreateDeviceRGB();
  if (color_space == nullptr) {
    CGDataProviderRelease(provider);
    return nullptr;
  }
  CGImageRef image = CGImageCreate(width, height, 8, 32, width * 4,
      color_space, static_cast<CGBitmapInfo>(kCGImageAlphaLast) |
          kCGBitmapByteOrder32Big, provider, nullptr, false,
      kCGRenderingIntentDefault);
  CGColorSpaceRelease(color_space);
  CGDataProviderRelease(provider);
  return image;
}

CGImageRef decode_packbits_rect(const uint8_t* bytes, size_t length, size_t opcode_offset,
                                bool has_region, std::vector<uint8_t>* decoded_indices,
                                std::array<uint32_t, 256>* decoded_colors,
                                size_t* decoded_width, size_t* decoded_height,
                                PictureRect& placed, size_t& end_offset)
{
  size_t offset = opcode_offset + 2;
  uint16_t row_bytes_field;
  if (!read_u16(bytes, length, offset, row_bytes_field) || (row_bytes_field & 0x8000) == 0)
    return nullptr;
  const size_t row_bytes = row_bytes_field & 0x3fff;

  PictureRect bounds;
  if (!read_rect(bytes, length, offset, bounds))
    return nullptr;
  const int width = bounds.right - bounds.left;
  const int height = bounds.bottom - bounds.top;
  if (width <= 0 || height <= 0 || width > 4096 || height > 4096 ||
      static_cast<uint64_t>(width) * height > (64 * 1024 * 1024) / 4)
    return nullptr;

  uint16_t pm_version;
  uint16_t pack_type;
  if (!read_u16(bytes, length, offset, pm_version) || !read_u16(bytes, length, offset, pack_type) ||
      !read_u32(bytes, length, offset) || !read_u32(bytes, length, offset) ||
      !read_u32(bytes, length, offset))
    return nullptr;
  uint16_t pixel_type;
  uint16_t pixel_size;
  uint16_t component_count;
  uint16_t component_size;
  if (!read_u16(bytes, length, offset, pixel_type) ||
      !read_u16(bytes, length, offset, pixel_size) ||
      !read_u16(bytes, length, offset, component_count) ||
      !read_u16(bytes, length, offset, component_size) ||
      !read_u32(bytes, length, offset) || !read_u32(bytes, length, offset) ||
      !read_u32(bytes, length, offset))
    return nullptr;
  if ((pixel_size != 1 && pixel_size != 2 && pixel_size != 4 && pixel_size != 8) ||
      row_bytes < (static_cast<size_t>(width) * pixel_size + 7) / 8 ||
      pm_version != 0 || pack_type != 0 || pixel_type != 0 ||
      component_count != 1 || component_size != pixel_size)
    return nullptr;

  if (offset > length || length - offset < 8)
    return nullptr;
  offset += 4;
  uint16_t color_table_flags;
  uint16_t last_color;
  if (!read_u16(bytes, length, offset, color_table_flags) ||
      !read_u16(bytes, length, offset, last_color))
    return nullptr;
  const size_t color_count = static_cast<size_t>(last_color) + 1;
  if (color_count > 256 || color_count > (length - offset) / 8)
    return nullptr;
  const size_t palette_size = size_t{1} << pixel_size;
  const bool sequential_color_table = (color_table_flags & 0x8000) != 0;
  std::vector<std::array<uint8_t, 3>> colors(palette_size);
  std::vector<bool> has_color(palette_size, false);
  for (size_t i = 0; i < color_count; ++i) {
    uint16_t index;
    uint16_t red;
    uint16_t green;
    uint16_t blue;
    if (!read_u16(bytes, length, offset, index) || !read_u16(bytes, length, offset, red) ||
        !read_u16(bytes, length, offset, green) || !read_u16(bytes, length, offset, blue))
      return nullptr;
    const size_t palette_index = sequential_color_table ? i : index;
    if (palette_index >= palette_size)
      return nullptr;
    colors[palette_index] = {static_cast<uint8_t>(red >> 8), static_cast<uint8_t>(green >> 8),
                             static_cast<uint8_t>(blue >> 8)};
    has_color[palette_index] = true;
  }
  std::array<uint32_t, 256> palette_colors{};
  for (size_t i = 0; i < palette_size; ++i) {
    if (has_color[i]) {
      palette_colors[i] = (static_cast<uint32_t>(colors[i][0]) << 16) |
          (static_cast<uint32_t>(colors[i][1]) << 8) | colors[i][2];
    }
  }

  PictureRect source;
  PictureRect destination;
  uint16_t transfer_mode;
  if (!read_rect(bytes, length, offset, source) || !read_rect(bytes, length, offset, destination) ||
      !read_u16(bytes, length, offset, transfer_mode))
    return nullptr;
  if (has_region) {
    const size_t region_offset = offset;
    uint16_t region_size;
    if (!read_u16(bytes, length, offset, region_size) || region_size < 10 ||
        region_size > length - region_offset)
      return nullptr;
    offset = region_offset + region_size;
  }
  if (!valid_copy_rectangles(bounds, source, destination))
    return nullptr;

  std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
  std::vector<uint8_t> indices(static_cast<size_t>(width) * height);
  std::vector<uint8_t> row;
  for (int y = 0; y < height; ++y) {
    if (!decode_packbits(bytes, length, offset, row_bytes, row))
      return nullptr;
    for (int x = 0; x < width; ++x) {
      const size_t bit_offset = static_cast<size_t>(x) * pixel_size;
      const int shift = 8 - pixel_size - static_cast<int>(bit_offset % 8);
      const size_t color_index =
          (row[bit_offset / 8] >> shift) & ((1u << pixel_size) - 1);
      if (color_index >= colors.size() || !has_color[color_index])
        return nullptr;
      indices[static_cast<size_t>(y) * width + x] =
          static_cast<uint8_t>(color_index);
      const size_t pixel_offset = (static_cast<size_t>(y) * width + x) * 4;
      pixels[pixel_offset] = colors[color_index][0];
      pixels[pixel_offset + 1] = colors[color_index][1];
      pixels[pixel_offset + 2] = colors[color_index][2];
      pixels[pixel_offset + 3] = 0xff;
    }
  }

  crop_pixel_rows(pixels, 4, bounds, source);
  crop_pixel_rows(indices, 1, bounds, source);
  const size_t source_width = source.right - source.left;
  const size_t source_height = source.bottom - source.top;
  CGImageRef image = create_rgba_image(pixels, source_width, source_height);
  if (image != nullptr) {
    if (decoded_indices != nullptr)
      *decoded_indices = std::move(indices);
    if (decoded_colors != nullptr)
      *decoded_colors = palette_colors;
    if (decoded_width != nullptr)
      *decoded_width = source_width;
    if (decoded_height != nullptr)
      *decoded_height = source_height;
    placed = destination;
    end_offset = offset;
  }
  return image;
}

CGImageRef decode_direct_bits(const uint8_t* bytes, size_t length, size_t opcode_offset,
                             bool has_region, size_t& decoded_width, size_t& decoded_height,
                             PictureRect& placed, size_t& end_offset)
{
  size_t offset = opcode_offset + 2;
  uint16_t row_field, version, pack_type, pixel_type, pixel_size, components, component_size;
  PictureRect bounds, source, destination;
  if (!read_u32(bytes, length, offset) ||
      !read_u16(bytes, length, offset, row_field) || (row_field & 0x8000) == 0 ||
      !read_rect(bytes, length, offset, bounds) ||
      !read_u16(bytes, length, offset, version) ||
      !read_u16(bytes, length, offset, pack_type) ||
      !read_u32(bytes, length, offset) || !read_u32(bytes, length, offset) ||
      !read_u32(bytes, length, offset) ||
      !read_u16(bytes, length, offset, pixel_type) ||
      !read_u16(bytes, length, offset, pixel_size) ||
      !read_u16(bytes, length, offset, components) ||
      !read_u16(bytes, length, offset, component_size) ||
      !read_u32(bytes, length, offset) || !read_u32(bytes, length, offset) ||
      !read_u32(bytes, length, offset))
    return nullptr;
  const int width = bounds.right - bounds.left;
  const int height = bounds.bottom - bounds.top;
  const size_t row_bytes = row_field & 0x3fff;
  if (width <= 0 || height <= 0 || width > 4096 || height > 4096 ||
      version != 0 || pixel_type != 16 || components != 3 ||
      (pixel_size != 16 && pixel_size != 32) ||
      component_size != (pixel_size == 16 ? 5 : 8) ||
      row_bytes < static_cast<size_t>(width) * (pixel_size / 8) ||
      row_bytes % (pixel_size / 8) != 0)
    return nullptr;
  if (pack_type == 0)
    pack_type = pixel_size == 16 ? 3 : 4;
  if (pack_type != 1 && !(pixel_size == 16 && pack_type == 3) &&
      !(pixel_size == 32 && (pack_type == 2 || pack_type == 4)))
    return nullptr;
  uint16_t mode;
  if (!read_rect(bytes, length, offset, source) ||
      !read_rect(bytes, length, offset, destination) ||
      !read_u16(bytes, length, offset, mode) || (mode != 0 && mode != 64) ||
      !valid_copy_rectangles(bounds, source, destination))
    return nullptr;
  if (has_region) {
    uint16_t region_size;
    PictureRect region;
    // Nonrectangular clipping needs a picture renderer, not an image decoder.
    if (!read_u16(bytes, length, offset, region_size) || region_size != 10 ||
        !read_rect(bytes, length, offset, region) ||
        region.top > destination.top || region.left > destination.left ||
        region.bottom < destination.bottom || region.right < destination.right)
      return nullptr;
  }

  std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
  std::vector<uint8_t> row;
  const bool unpacked = row_bytes < 8 || pack_type == 1;
  const size_t decoded_bytes = !unpacked && (pack_type == 2 || pack_type == 4)
      ? row_bytes / 4 * 3 : row_bytes;
  for (int y = 0; y < height; ++y) {
    if (unpacked || pack_type == 2) {
      if (offset > length || decoded_bytes > length - offset)
        return nullptr;
      row.assign(bytes + offset, bytes + offset + decoded_bytes);
      offset += decoded_bytes;
    } else if (!decode_packbits(bytes, length, offset, row_bytes, row,
                               decoded_bytes, pack_type == 3 ? 2 : 1)) {
      return nullptr;
    }
    for (int x = 0; x < width; ++x) {
      const size_t out = (static_cast<size_t>(y) * width + x) * 4;
      if (pixel_size == 16) {
        const uint16_t color = (uint16_t{row[x * 2]} << 8) | row[x * 2 + 1];
        for (size_t c = 0; c < 3; ++c) {
          const uint8_t value = (color >> (10 - c * 5)) & 31;
          pixels[out + c] = (value << 3) | (value >> 2);
        }
      } else {
        for (size_t c = 0; c < 3; ++c)
          pixels[out + c] = !unpacked && pack_type == 4
              ? row[c * (row_bytes / 4) + x]
              : row[x * (unpacked ? 4 : 3) + c + (unpacked ? 1 : 0)];
      }
      pixels[out + 3] = 0xff;
    }
  }
  crop_pixel_rows(pixels, 4, bounds, source);
  const size_t source_width = source.right - source.left;
  const size_t source_height = source.bottom - source.top;
  CGImageRef image = create_rgba_image(pixels, source_width, source_height);
  if (image != nullptr) {
    decoded_width = source_width;
    decoded_height = source_height;
    placed = destination;
    end_offset = offset;
  }
  return image;
}

CGImageRef decode_monochrome_bits(const uint8_t* bytes, size_t length, size_t opcode_offset,
                                 size_t opcode_size, bool has_region, bool packed,
                                 size_t& decoded_width, size_t& decoded_height,
                                 PictureRect& placed, size_t& end_offset)
{
  size_t offset = opcode_offset + opcode_size;
  uint16_t row_field, mode;
  PictureRect bounds, source, destination;
  if (!read_u16(bytes, length, offset, row_field) || (row_field & 0xc000) != 0 ||
      !read_rect(bytes, length, offset, bounds) ||
      !read_rect(bytes, length, offset, source) ||
      !read_rect(bytes, length, offset, destination) ||
      !read_u16(bytes, length, offset, mode))
    return nullptr;
  const int width = bounds.right - bounds.left;
  const int height = bounds.bottom - bounds.top;
  const size_t row_bytes = row_field;
  if (width <= 0 || height <= 0 || width > 4096 || height > 4096 ||
      row_bytes < (static_cast<size_t>(width) + 7) / 8 ||
      (mode != 0 && mode != 64) ||
      !valid_copy_rectangles(bounds, source, destination))
    return nullptr;
  if (has_region) {
    uint16_t region_size;
    PictureRect region;
    if (!read_u16(bytes, length, offset, region_size) || region_size != 10 ||
        !read_rect(bytes, length, offset, region) ||
        region.top > destination.top || region.left > destination.left ||
        region.bottom < destination.bottom || region.right < destination.right)
      return nullptr;
  }
  std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
  std::vector<uint8_t> row;
  for (int y = 0; y < height; ++y) {
    if (!packed || row_bytes < 8) {
      if (offset > length || row_bytes > length - offset)
        return nullptr;
      row.assign(bytes + offset, bytes + offset + row_bytes);
      offset += row_bytes;
    } else if (!decode_packbits(bytes, length, offset, row_bytes, row)) {
      return nullptr;
    }
    for (int x = 0; x < width; ++x) {
      const uint8_t value = (row[x / 8] & (0x80 >> (x % 8))) != 0 ? 0 : 255;
      const size_t out = (static_cast<size_t>(y) * width + x) * 4;
      pixels[out] = pixels[out + 1] = pixels[out + 2] = value;
      pixels[out + 3] = 255;
    }
  }
  crop_pixel_rows(pixels, 4, bounds, source);
  const size_t source_width = source.right - source.left;
  const size_t source_height = source.bottom - source.top;
  CGImageRef image = create_rgba_image(pixels, source_width, source_height);
  if (image != nullptr) {
    decoded_width = source_width;
    decoded_height = source_height;
    placed = destination;
    end_offset = offset;
  }
  return image;
}

constexpr uint16_t kNoPaletteIndex = 0xffff;

struct PaletteSurface {
  CGContextRef context = nullptr;
  uint32_t portAddress = 0;
  uint8_t* pixels = nullptr;
  size_t width = 0;
  size_t height = 0;
  size_t bytesPerRow = 0;
  std::vector<uint16_t> indices;
  std::array<uint32_t, 256> colors{};
  std::array<uint32_t, 256> referenceColors{};
  bool hasPalette = false;
};

std::mutex g_palette_surfaces_mutex;
std::unordered_map<CGContextRef, PaletteSurface> g_palette_surfaces;

PaletteSurface& palette_surface(CGContextRef context, uint32_t port_address)
{
  if (context == nullptr)
    throw std::invalid_argument("palette tracking requires a bitmap context");
  const size_t width = CGBitmapContextGetWidth(context);
  const size_t height = CGBitmapContextGetHeight(context);
  const size_t bytes_per_row = CGBitmapContextGetBytesPerRow(context);
  const CGBitmapInfo bitmap_info = CGBitmapContextGetBitmapInfo(context);
  const CGBitmapInfo byte_order = bitmap_info & kCGBitmapByteOrderMask;
  if (width == 0 || height == 0 || width > std::numeric_limits<size_t>::max() / 4 ||
      height > std::numeric_limits<size_t>::max() / width ||
      bytes_per_row < width * 4 ||
      CGBitmapContextGetBitsPerPixel(context) != 32 ||
      (bitmap_info & kCGBitmapAlphaInfoMask) != kCGImageAlphaNoneSkipFirst ||
      (byte_order != kCGBitmapByteOrderDefault &&
       byte_order != kCGBitmapByteOrder32Big))
    throw std::runtime_error("palette tracking requires an ARGB bitmap context");
  uint8_t* pixels = static_cast<uint8_t*>(CGBitmapContextGetData(context));
  if (pixels == nullptr)
    throw std::runtime_error("palette tracking has no bitmap pixels");

  PaletteSurface& surface = g_palette_surfaces[context];
  if (surface.width != width || surface.height != height ||
      surface.indices.size() != width * height) {
    surface = {};
    surface.indices.assign(width * height, kNoPaletteIndex);
  }
  surface.context = context;
  if (port_address != 0)
    surface.portAddress = port_address;
  surface.pixels = pixels;
  surface.width = width;
  surface.height = height;
  surface.bytesPerRow = bytes_per_row;
  return surface;
}

bool device_bounds(
    CGContextRef context, CGRect rect, size_t width, size_t height,
    size_t& left, size_t& top, size_t& right, size_t& bottom)
{
  rect = CGRectStandardize(rect);
  if (CGRectIsNull(rect) || CGRectIsEmpty(rect))
    return false;
  const CGPoint corners[] = {
      CGPointMake(CGRectGetMinX(rect), CGRectGetMinY(rect)),
      CGPointMake(CGRectGetMinX(rect), CGRectGetMaxY(rect)),
      CGPointMake(CGRectGetMaxX(rect), CGRectGetMinY(rect)),
      CGPointMake(CGRectGetMaxX(rect), CGRectGetMaxY(rect)),
  };
  CGFloat min_x = std::numeric_limits<CGFloat>::max();
  CGFloat min_y = std::numeric_limits<CGFloat>::max();
  CGFloat max_x = std::numeric_limits<CGFloat>::lowest();
  CGFloat max_y = std::numeric_limits<CGFloat>::lowest();
  for (const CGPoint corner : corners) {
    const CGPoint device = CGContextConvertPointToDeviceSpace(context, corner);
    if (!std::isfinite(device.x) || !std::isfinite(device.y))
      return false;
    min_x = std::min(min_x, device.x);
    min_y = std::min(min_y, device.y);
    max_x = std::max(max_x, device.x);
    max_y = std::max(max_y, device.y);
  }
  const CGFloat clipped_left = std::max<CGFloat>(0, std::floor(min_x));
  const CGFloat clipped_top = std::max<CGFloat>(0, std::floor(min_y));
  const CGFloat clipped_right =
      std::min<CGFloat>(static_cast<CGFloat>(width), std::ceil(max_x));
  const CGFloat clipped_bottom =
      std::min<CGFloat>(static_cast<CGFloat>(height), std::ceil(max_y));
  if (clipped_left >= clipped_right || clipped_top >= clipped_bottom)
    return false;
  left = static_cast<size_t>(clipped_left);
  top = static_cast<size_t>(clipped_top);
  right = static_cast<size_t>(clipped_right);
  bottom = static_cast<size_t>(clipped_bottom);
  return true;
}

}  // namespace

namespace {

struct PictureBitmap {
  ClassixDecodedPICT picture;
  PictureRect destination;
};

void release_bitmaps(std::vector<PictureBitmap>& bitmaps)
{
  for (PictureBitmap& bitmap : bitmaps)
    if (bitmap.picture.image != nullptr)
      CGImageRelease(bitmap.picture.image);
  bitmaps.clear();
}

// Large pictures are recorded as several bitmap opcodes (strips), each placed
// at its own destination inside the picture frame; draw them all in order.
ClassixDecodedPICT composite_bitmaps(std::vector<PictureBitmap>& bitmaps,
                                     const PictureRect& frame)
{
  const int width = frame.right - frame.left;
  const int height = frame.bottom - frame.top;
  if (width <= 0 || height <= 0 || width > 4096 || height > 4096)
    return {};
  for (const PictureBitmap& bitmap : bitmaps) {
    const PictureRect& d = bitmap.destination;
    if (d.left < frame.left || d.top < frame.top || d.right > frame.right ||
        d.bottom > frame.bottom)
      return {};
  }

  CGColorSpaceRef color_space = CGColorSpaceCreateDeviceRGB();
  if (color_space == nullptr)
    return {};
  CGContextRef context = CGBitmapContextCreate(
      nullptr, width, height, 8, static_cast<size_t>(width) * 4, color_space,
      static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) |
          kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(color_space);
  if (context == nullptr)
    return {};
  CGContextClearRect(context, CGRectMake(0, 0, width, height));
  CGContextSetInterpolationQuality(context, kCGInterpolationNone);
  CGContextSetBlendMode(context, kCGBlendModeCopy);

  // Palette indices survive only when every strip shares one color table and
  // together the strips cover the frame.
  bool keep_indices = true;
  std::vector<uint8_t> indices(static_cast<size_t>(width) * height);
  std::vector<bool> covered(indices.size(), false);
  for (const PictureBitmap& bitmap : bitmaps) {
    const PictureRect& d = bitmap.destination;
    const int w = d.right - d.left;
    const int h = d.bottom - d.top;
    CGContextDrawImage(context,
        CGRectMake(d.left - frame.left, frame.bottom - d.bottom, w, h),
        bitmap.picture.image);
    if (bitmap.picture.indices.size() != static_cast<size_t>(w) * h ||
        bitmap.picture.colors != bitmaps.front().picture.colors) {
      keep_indices = false;
      continue;
    }
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t at = static_cast<size_t>(d.top - frame.top + y) * width +
            (d.left - frame.left + x);
        indices[at] = bitmap.picture.indices[static_cast<size_t>(y) * w + x];
        covered[at] = true;
      }
  }
  if (keep_indices)
    keep_indices = std::all_of(covered.begin(), covered.end(),
                               [](bool value) { return value; });

  ClassixDecodedPICT decoded;
  decoded.image = CGBitmapContextCreateImage(context);
  CGContextRelease(context);
  if (decoded.image == nullptr)
    return {};
  decoded.width = width;
  decoded.height = height;
  if (keep_indices) {
    decoded.indices = std::move(indices);
    decoded.colors = bitmaps.front().picture.colors;
  }
  return decoded;
}

}  // namespace

ClassixDecodedPICT ClassixDecodePICT(const void* data, size_t length)
{
  if (data == nullptr || length < 12)
    return {};
  const auto* bytes = static_cast<const uint8_t*>(data);
  const bool version_one = bytes[10] == 0x11 && bytes[11] == 0x01;
  PictureRect frame;
  size_t frame_offset = 2;
  if (!read_rect(bytes, length, frame_offset, frame))
    return {};
  std::vector<PictureBitmap> bitmaps;
  for (size_t offset = 10; offset + 2 <= length;) {
    PictureBitmap bitmap;
    size_t end = offset;
    const uint8_t opcode = bytes[offset + (version_one ? 0 : 1)];
    if ((version_one || bytes[offset] == 0) &&
        (opcode == 0x90 || opcode == 0x91 || opcode == 0x98 || opcode == 0x99)) {
      bitmap.picture.image = decode_monochrome_bits(
          bytes, length, offset, version_one ? 1 : 2, (opcode & 1) != 0,
          (opcode & 8) != 0, bitmap.picture.width, bitmap.picture.height,
          bitmap.destination, end);
    }
    if (bitmap.picture.image == nullptr && !version_one && bytes[offset] == 0 &&
        (bytes[offset + 1] == 0x9a || bytes[offset + 1] == 0x9b)) {
      bitmap.picture.image = decode_direct_bits(
          bytes, length, offset, bytes[offset + 1] == 0x9b, bitmap.picture.width,
          bitmap.picture.height, bitmap.destination, end);
    }
    if (bitmap.picture.image == nullptr && !version_one && bytes[offset] == 0 &&
        (bytes[offset + 1] == 0x98 || bytes[offset + 1] == 0x99)) {
      bitmap.picture.image = decode_packbits_rect(
          bytes, length, offset, bytes[offset + 1] == 0x99, &bitmap.picture.indices,
          &bitmap.picture.colors, &bitmap.picture.width, &bitmap.picture.height,
          bitmap.destination, end);
    }
    if (bitmap.picture.image == nullptr) {
      ++offset;
      continue;
    }
    bitmaps.push_back(std::move(bitmap));
    offset = end > offset ? end : offset + 1;
  }
  if (bitmaps.empty())
    return {};
  if (bitmaps.size() == 1) {
    ClassixDecodedPICT decoded = std::move(bitmaps.front().picture);
    bitmaps.clear();
    return decoded;
  }
  ClassixDecodedPICT decoded = composite_bitmaps(bitmaps, frame);
  if (decoded.image == nullptr) {
    // Fall back to the first strip, as before compositing existed.
    decoded = std::move(bitmaps.front().picture);
    bitmaps.front().picture.image = nullptr;
  }
  release_bitmaps(bitmaps);
  return decoded;
}

extern "C" CGImageRef ClassixCreateImageFromPICT(const void* data, size_t length)
{
  return ClassixDecodePICT(data, length).image;
}

void ClassixRemapPictPalette(
    ClassixDecodedPICT& picture, const std::array<uint32_t, 256>& colors,
    const std::array<bool, 256>& present)
{
  if (picture.indices.empty()) return;
  if (picture.image == nullptr || picture.width == 0 || picture.height == 0 ||
      picture.height > std::numeric_limits<size_t>::max() / picture.width ||
      picture.indices.size() != picture.width * picture.height ||
      picture.indices.size() > std::numeric_limits<size_t>::max() / 4 ||
      std::none_of(present.begin(), present.end(), [](bool value) { return value; }))
    throw std::invalid_argument("PICT palette mapping requires valid indexed pixels and colors");

  std::array<bool, 256> used{};
  for (uint8_t index : picture.indices) used[index] = true;
  std::array<uint8_t, 256> mapping{};
  bool changed = false;
  for (size_t source = 0; source < mapping.size(); ++source) {
    if (!used[source]) continue;
    mapping[source] = static_cast<uint8_t>(source);
    if (present[source] && picture.colors[source] == colors[source]) continue;
    uint32_t best = std::numeric_limits<uint32_t>::max();
    for (size_t destination = 0; destination < colors.size(); ++destination) {
      if (!present[destination]) continue;
      const auto difference = [&](unsigned shift) {
        return int((picture.colors[source] >> shift) & 255) -
            int((colors[destination] >> shift) & 255);
      };
      const int red = difference(16), green = difference(8), blue = difference(0);
      const uint32_t distance = red * red + green * green + blue * blue;
      if (distance < best) {
        best = distance;
        mapping[source] = static_cast<uint8_t>(destination);
        if (distance == 0) break;
      }
    }
    changed |= mapping[source] != source || picture.colors[source] != colors[mapping[source]];
  }
  if (changed) {
    std::vector<uint8_t> indices(picture.indices.size());
    std::vector<uint8_t> pixels(indices.size() * 4);
    for (size_t i = 0; i < indices.size(); ++i) {
      indices[i] = mapping[picture.indices[i]];
      const uint32_t color = colors[indices[i]];
      pixels[i * 4] = static_cast<uint8_t>(color >> 16);
      pixels[i * 4 + 1] = static_cast<uint8_t>(color >> 8);
      pixels[i * 4 + 2] = static_cast<uint8_t>(color);
      pixels[i * 4 + 3] = 255;
    }
    CGImageRef image = create_rgba_image(pixels, picture.width, picture.height);
    if (image == nullptr) throw std::runtime_error("Could not map PICT to the destination palette");
    CGImageRelease(picture.image);
    picture.image = image;
    picture.indices.swap(indices);
  }
  picture.colors = colors;
}

size_t ClassixApplyPaletteToIndexedPixels(
    uint8_t* pixels, size_t width, size_t height, size_t bytes_per_row,
    uint16_t* indices, std::array<uint32_t, 256>& current_colors,
    int16_t destination_index, const uint32_t* new_colors, size_t count,
    CGRect* changed_bounds)
{
  if (changed_bounds != nullptr)
    *changed_bounds = CGRectNull;
  if (width == 0 || height == 0 || count == 0)
    return 0;
  if (pixels == nullptr || indices == nullptr || new_colors == nullptr)
    throw std::invalid_argument("palette updates require pixels, indices, and colors");
  if (width > std::numeric_limits<size_t>::max() / 4 ||
      bytes_per_row < width * 4 ||
      height > std::numeric_limits<size_t>::max() / bytes_per_row ||
      height > std::numeric_limits<size_t>::max() / width ||
      destination_index < 0 ||
      count > current_colors.size() - static_cast<size_t>(destination_index))
    throw std::length_error("palette update dimensions or range are invalid");

  const size_t first_index = static_cast<size_t>(destination_index);
  const size_t end_index = first_index + count;
  size_t recolored = 0;
  size_t min_x = width;
  size_t min_y = height;
  size_t max_x = 0;
  size_t max_y = 0;
  for (size_t y = 0; y < height; ++y) {
    uint8_t* pixel_row = pixels + y * bytes_per_row;
    uint16_t* index_row = indices + y * width;
    for (size_t x = 0; x < width; ++x) {
      uint16_t& index = index_row[x];
      if (index == kNoPaletteIndex || index < first_index || index >= end_index)
        continue;
      uint8_t* pixel = pixel_row + x * 4;
      const uint32_t actual = (static_cast<uint32_t>(pixel[1]) << 16) |
          (static_cast<uint32_t>(pixel[2]) << 8) | pixel[3];
      if (actual != current_colors[index]) {
        index = kNoPaletteIndex;
        continue;
      }
      const uint32_t replacement = new_colors[index - first_index];
      pixel[1] = static_cast<uint8_t>(replacement >> 16);
      pixel[2] = static_cast<uint8_t>(replacement >> 8);
      pixel[3] = static_cast<uint8_t>(replacement);
      ++recolored;
      min_x = std::min(min_x, x);
      min_y = std::min(min_y, y);
      max_x = std::max(max_x, x + 1);
      max_y = std::max(max_y, y + 1);
    }
  }
  if (changed_bounds != nullptr && recolored != 0) {
    *changed_bounds = CGRectMake(
        static_cast<CGFloat>(min_x), static_cast<CGFloat>(min_y),
        static_cast<CGFloat>(max_x - min_x),
        static_cast<CGFloat>(max_y - min_y));
  }
  for (size_t i = 0; i < count; ++i)
    current_colors[first_index + i] = new_colors[i];
  return recolored;
}

size_t ClassixTrackPictPalettePixels(
    CGContextRef context, uint32_t port_address, CGRect destination,
    const ClassixDecodedPICT& picture)
{
  if (picture.width == 0 || picture.height == 0 ||
      picture.height > std::numeric_limits<size_t>::max() / picture.width ||
      (!picture.indices.empty() &&
       picture.indices.size() != picture.width * picture.height) ||
      destination.size.width == 0 || destination.size.height == 0)
    throw std::invalid_argument("PICT palette tracking received invalid dimensions");

  std::lock_guard<std::mutex> lock(g_palette_surfaces_mutex);
  if (picture.indices.empty()) {
    const auto found = g_palette_surfaces.find(context);
    if (found == g_palette_surfaces.end())
      return 0;
    PaletteSurface& surface = found->second;
    size_t left, top, right, bottom;
    if (device_bounds(context, destination, surface.width, surface.height,
                      left, top, right, bottom)) {
      for (size_t y = top; y < bottom; ++y)
        std::fill(surface.indices.begin() + y * surface.width + left,
                  surface.indices.begin() + y * surface.width + right, kNoPaletteIndex);
    }
    return 0;
  }
  PaletteSurface& surface = palette_surface(context, port_address);
  if (!surface.hasPalette || surface.colors != picture.colors) {
    std::fill(surface.indices.begin(), surface.indices.end(), kNoPaletteIndex);
    surface.referenceColors = picture.colors;
  }
  surface.colors = picture.colors;
  surface.hasPalette = true;

  const CGAffineTransform device = CGContextGetUserSpaceToDeviceSpaceTransform(context);
  if (picture.width == surface.width && picture.height == surface.height &&
      CGRectEqualToRect(destination, CGRectMake(0, 0, surface.width, surface.height)) &&
      device.a == 1 && device.b == 0 && device.c == 0 && device.d == -1 &&
      device.tx == 0 && device.ty == static_cast<CGFloat>(surface.height)) {
    std::copy(picture.indices.begin(), picture.indices.end(), surface.indices.begin());
    return picture.indices.size();
  }

  size_t left;
  size_t top;
  size_t right;
  size_t bottom;
  if (!device_bounds(context, destination, surface.width, surface.height,
                     left, top, right, bottom))
    return 0;

  size_t tracked = 0;
  const CGRect target = CGRectStandardize(destination);
  for (size_t device_y = top; device_y < bottom; ++device_y) {
    const size_t row = device_y;
    for (size_t x = left; x < right; ++x) {
      const CGPoint user = CGContextConvertPointToUserSpace(
          context, CGPointMake(static_cast<CGFloat>(x) + 0.5,
                               static_cast<CGFloat>(device_y) + 0.5));
      if (!CGRectContainsPoint(target, user))
        continue;
      const CGFloat relative_x =
          (user.x - target.origin.x) / target.size.width;
      const CGFloat relative_y =
          (target.origin.y + target.size.height - user.y) / target.size.height;
      if (relative_x < 0 || relative_x >= 1 ||
          relative_y < 0 || relative_y >= 1)
        continue;
      const size_t source_x = std::min(
          picture.width - 1, static_cast<size_t>(relative_x * picture.width));
      const size_t source_y = std::min(
          picture.height - 1, static_cast<size_t>(relative_y * picture.height));
      surface.indices[row * surface.width + x] =
          picture.indices[source_y * picture.width + source_x];
      ++tracked;
    }
  }
  return tracked;
}

size_t ClassixCopyPictPalettePixels(
    CGContextRef source, uint32_t source_port_address,
    CGContextRef destination, uint32_t destination_port_address,
    CGRect clip, CGRect image_destination)
{
  if (source == nullptr || destination == nullptr)
    throw std::invalid_argument("CopyBits palette tracking requires both contexts");
  if (source == destination)
    return 0;

  std::lock_guard<std::mutex> lock(g_palette_surfaces_mutex);
  PaletteSurface& destination_surface =
      palette_surface(destination, destination_port_address);
  const auto source_iter = g_palette_surfaces.find(source);
  size_t left;
  size_t top;
  size_t right;
  size_t bottom;
  if (!device_bounds(destination, clip, destination_surface.width,
                     destination_surface.height, left, top, right, bottom))
    return 0;

  if (source_iter == g_palette_surfaces.end() ||
      !source_iter->second.hasPalette) {
    for (size_t device_y = top; device_y < bottom; ++device_y) {
      const size_t row = device_y;
      for (size_t x = left; x < right; ++x) {
        const CGPoint user = CGContextConvertPointToUserSpace(
            destination, CGPointMake(static_cast<CGFloat>(x) + 0.5,
                                     static_cast<CGFloat>(device_y) + 0.5));
        if (CGRectContainsPoint(CGRectStandardize(clip), user))
          destination_surface.indices[row * destination_surface.width + x] =
              kNoPaletteIndex;
      }
    }
    return 0;
  }

  PaletteSurface& source_surface = source_iter->second;
  if (source_port_address != 0)
    source_surface.portAddress = source_port_address;
  if (!destination_surface.hasPalette) {
    destination_surface.colors = source_surface.colors;
    destination_surface.referenceColors = source_surface.referenceColors;
    destination_surface.hasPalette = true;
  }
  // A masked copy must not replace the palette identities of untouched pixels.
  std::array<uint16_t, 256> destination_indices;
  for (size_t i = 0; i < destination_indices.size(); ++i) {
    if (destination_surface.referenceColors[i] == source_surface.referenceColors[i]) {
      destination_indices[i] = static_cast<uint16_t>(i);
      continue;
    }
    const auto found = std::find(destination_surface.referenceColors.begin(),
        destination_surface.referenceColors.end(), source_surface.referenceColors[i]);
    destination_indices[i] = found == destination_surface.referenceColors.end() ?
        kNoPaletteIndex : static_cast<uint16_t>(found - destination_surface.referenceColors.begin());
  }

  const CGRect target = CGRectStandardize(clip);
  const CGRect image = CGRectStandardize(image_destination);
  if (image.size.width <= 0 || image.size.height <= 0)
    return 0;
  CGContextFlush(destination);
  size_t copied = 0;
  for (size_t device_y = top; device_y < bottom; ++device_y) {
    const size_t destination_row = device_y;
    for (size_t x = left; x < right; ++x) {
      const CGPoint user = CGContextConvertPointToUserSpace(
          destination, CGPointMake(static_cast<CGFloat>(x) + 0.5,
                                   static_cast<CGFloat>(device_y) + 0.5));
      if (!CGRectContainsPoint(target, user))
        continue;
      const size_t destination_offset =
          destination_row * destination_surface.width + x;
      destination_surface.indices[destination_offset] = kNoPaletteIndex;
      if (!CGRectContainsPoint(image, user))
        continue;
      const CGFloat relative_x =
          (user.x - image.origin.x) / image.size.width;
      const CGFloat relative_y =
          (image.origin.y + image.size.height - user.y) / image.size.height;
      if (relative_x < 0 || relative_x >= 1 ||
          relative_y < 0 || relative_y >= 1)
        continue;
      const size_t source_x = std::min(
          source_surface.width - 1,
          static_cast<size_t>(relative_x * source_surface.width));
      const size_t source_y = std::min(
          source_surface.height - 1,
          static_cast<size_t>(relative_y * source_surface.height));
      const uint16_t index =
          source_surface.indices[source_y * source_surface.width + source_x];
      if (index >= destination_indices.size() || destination_indices[index] == kNoPaletteIndex)
        continue;
      const uint16_t mapped = destination_indices[index];
      destination_surface.indices[destination_offset] = mapped;
      uint8_t* pixel = destination_surface.pixels +
          destination_row * destination_surface.bytesPerRow + x * 4;
      const uint32_t drawn = (uint32_t{pixel[1]} << 16) | (uint32_t{pixel[2]} << 8) | pixel[3];
      if (drawn == source_surface.colors[index]) {
        const uint32_t color = destination_surface.colors[mapped];
        pixel[1] = color >> 16;
        pixel[2] = color >> 8;
        pixel[3] = color;
      }
      ++copied;
    }
  }
  return copied;
}

size_t ClassixApplyPictPalettePixels(
    int16_t destination_index, const uint32_t* colors, size_t count,
    std::vector<ClassixPaletteSurfaceUpdate>* updates)
{
  if (updates != nullptr)
    updates->clear();
  if (count == 0)
    return 0;
  if (destination_index < 0 || count > 256 - static_cast<size_t>(destination_index))
    throw std::invalid_argument("AnimatePalette received an invalid palette range");
  if (count != 0 && colors == nullptr)
    throw std::invalid_argument("AnimatePalette received no palette colors");

  std::lock_guard<std::mutex> lock(g_palette_surfaces_mutex);
  size_t recolored = 0;
  for (auto& entry : g_palette_surfaces) {
    PaletteSurface& surface = entry.second;
    if (!surface.hasPalette)
      continue;
    CGContextFlush(surface.context);
    const size_t changed = ClassixApplyPaletteToIndexedPixels(
        surface.pixels, surface.width, surface.height, surface.bytesPerRow,
        surface.indices.data(), surface.colors, destination_index, colors, count,
        nullptr);
    CGContextFlush(surface.context);
    recolored += changed;
    if (changed == 0 || updates == nullptr)
      continue;

    const CGFloat device_right = static_cast<CGFloat>(surface.width);
    const CGFloat device_top = static_cast<CGFloat>(surface.height);
    const CGPoint device_corners[] = {
        CGPointMake(0, 0),
        CGPointMake(0, device_top),
        CGPointMake(device_right, 0),
        CGPointMake(device_right, device_top),
    };
    CGFloat min_x = std::numeric_limits<CGFloat>::max();
    CGFloat min_y = std::numeric_limits<CGFloat>::max();
    CGFloat max_x = std::numeric_limits<CGFloat>::lowest();
    CGFloat max_y = std::numeric_limits<CGFloat>::lowest();
    for (const CGPoint device : device_corners) {
      const CGPoint user = CGContextConvertPointToUserSpace(surface.context, device);
      min_x = std::min(min_x, user.x);
      min_y = std::min(min_y, user.y);
      max_x = std::max(max_x, user.x);
      max_y = std::max(max_y, user.y);
    }
    updates->push_back({
        surface.portAddress,
        CGRectMake(min_x, min_y, max_x - min_x, max_y - min_y),
        changed,
    });
  }
  return recolored;
}

void ClassixForgetPictPalettePixels(CGContextRef context)
{
  if (context == nullptr)
    return;
  std::lock_guard<std::mutex> lock(g_palette_surfaces_mutex);
  g_palette_surfaces.erase(context);
}

bool ClassixGetPictPalettePixels(
    CGContextRef context, std::array<uint32_t, 256>& colors,
    std::vector<uint16_t>& indices)
{
  std::lock_guard<std::mutex> lock(g_palette_surfaces_mutex);
  const auto found = g_palette_surfaces.find(context);
  if (found == g_palette_surfaces.end() || !found->second.hasPalette)
    return false;
  colors = found->second.colors;
  indices = found->second.indices;
  return true;
}

bool ClassixGetPictPaletteRect(
    CGContextRef context, std::array<uint32_t, 256>& colors,
    std::vector<uint16_t>& indices, int left, int top, int right, int bottom)
{
  std::lock_guard<std::mutex> lock(g_palette_surfaces_mutex);
  const auto found = g_palette_surfaces.find(context);
  if (found == g_palette_surfaces.end() || !found->second.hasPalette)
    return false;
  const auto& surface = found->second;
  colors = surface.colors;
  const size_t span = right > left ? static_cast<size_t>(right - left) : 0;
  const size_t rows = bottom > top ? static_cast<size_t>(bottom - top) : 0;
  indices.assign(span * rows, kNoPaletteIndex);
  for (size_t row = 0; row < rows; ++row) {
    const int64_t y = int64_t{top} + static_cast<int64_t>(row);
    if (y < 0 || y >= static_cast<int64_t>(surface.height)) continue;
    for (size_t column = 0; column < span; ++column) {
      const int64_t x = int64_t{left} + static_cast<int64_t>(column);
      if (x < 0 || x >= static_cast<int64_t>(surface.width)) continue;
      indices[row * span + column] =
          surface.indices[static_cast<size_t>(y) * surface.width + static_cast<size_t>(x)];
    }
  }
  return true;
}

void ClassixSetPictPalettePixels(
    CGContextRef context, const std::vector<ClassixIndexedChange>& changes)
{
  std::lock_guard<std::mutex> lock(g_palette_surfaces_mutex);
  const auto found = g_palette_surfaces.find(context);
  if (found == g_palette_surfaces.end() || !found->second.hasPalette)
    return;
  auto& surface = found->second;
  for (const auto& change : changes) {
    if (change.x >= surface.width || change.y >= surface.height)
      throw std::out_of_range("indexed screen change exceeds palette surface");
    surface.indices[change.y * surface.width + change.x] = change.index;
  }
}
