#include "InterfaceLib.h"
#include "kernel/classix_copybits.h"
#include "kernel/classix_pict.h"
#include "kernel/classix_region.h"
#include "kernel/classix_text_font.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
using namespace InterfaceLib;

void require_range(Common::Allocator& allocator, uint32_t address, size_t size,
                   bool writable = false) {
  const auto details = allocator.GetDetails(address);
  if (!address || !details)
    throw std::invalid_argument("CopyBits received unallocated guest memory");
  const size_t offset = allocator.GetAllocationOffset(address);
  if (offset > details->Size() || size > details->Size() - offset ||
      size > uint64_t{UINT32_MAX} + 1 - address ||
      (writable && !allocator.IsGuestMemoryAccessible(address, size))) {
    std::fprintf(stderr, "CopyBits buffer: address=0x%08x size=%zu allocation=%zu offset=%zu writable=%d\n",
                 address, size, details->Size(), offset, writable);
    throw std::invalid_argument("CopyBits received an incomplete or inaccessible buffer");
  }
}

template<class T> T read(Common::Allocator& allocator, uint32_t address) {
  require_range(allocator, address, sizeof(T));
  T value{};
  if (!allocator.ReadGuestMemory(address, &value, sizeof(value)))
    throw std::invalid_argument("CopyBits could not read guest memory");
  return value;
}

struct Context {
  CGContextRef value = nullptr;
  ~Context() {
    if (value) {
      ClassixForgetPictPalettePixels(value);
      CGContextRelease(value);
    }
  }
};

struct Image {
  CGImageRef value;
  ~Image() { if (value) CGImageRelease(value); }
};

struct GraphicsState {
  CGContextRef context;
  explicit GraphicsState(CGContextRef value) : context(value) { CGContextSaveGState(context); }
  ~GraphicsState() { CGContextRestoreGState(context); }
};

thread_local std::unordered_set<UGrafPort*> guestDrawingPorts;

CGRect cg_rect(const InterfaceLib::Rect& rect, CGContextRef context) {
  return CGRectMake(rect.left.Get(), CGFloat(CGBitmapContextGetHeight(context)) - rect.bottom.Get(),
                    rect.right.Get() - rect.left.Get(), rect.bottom.Get() - rect.top.Get());
}

uint32_t rgb(const uint8_t* pixel) {
  return (uint32_t{pixel[1]} << 16) | (uint32_t{pixel[2]} << 8) | pixel[3];
}

struct Bitmap {
  Globals& globals;
  UGrafPort* port = nullptr;
  CGContextRef context = nullptr;
  InterfaceLib::Rect bounds{};
  InterfaceLib::PixMap map{};
  std::vector<uint8_t> bytes, pixels;
  // Unassigned palette entries display as black, while their raw indices remain tracked.
  std::array<uint32_t, 256> colors{};
  std::array<bool, 256> present{};
  size_t width = 0, height = 0, stride = 0;
  unsigned depth = 0;
  unsigned firstBit = 0;
  uint32_t key = 0;
  uint32_t writeBase = 0;
  size_t writeStride = 0;
  bool raw = false;
  Context owned;

  Bitmap(Globals& value, uint32_t address, bool writable,
         const InterfaceLib::Rect* sample = nullptr) : globals(value) {
    auto& allocator = globals.allocator;
    port = globals.grafPorts.PortForBits(address);
    const auto world = globals.gworldPixMapPorts.find(address);
    if (!port && world != globals.gworldPixMapPorts.end()) {
      auto* candidate = allocator.ToPointer<UGrafPort>(world->second);
      if (!globals.grafPorts.ContextOfGrafPort(*candidate))
        throw std::invalid_argument("CopyBits received a stale GWorld PixMap");
      port = candidate;
    }
    if (port) {
      key = allocator.ToIntPtr(port);
      context = globals.grafPorts.ContextOfGrafPort(*port);
      if (!context) throw std::invalid_argument("CopyBits requires a bitmap context");
      bounds = port->IsColor() ? port->color.portRect : port->gray.portBits.bounds;
      // GWorlds and application-supplied PixMaps own their guest pixels.
      if (port->IsColor()) {
        const uint32_t target = read<Common::UInt32>(allocator, port->color.portPixMap.Get()).Get();
        if (!globals.grafPorts.IsSupportPixMap(*port, target)) {
          map = read<InterfaceLib::PixMap>(allocator, target);
          if (map.baseAddr.Get()) raw = true;
        }
      } else if (!port->IsColor() && port->gray.portBits.baseAddr.Get()) {
        std::memcpy(&map, &port->gray.portBits, sizeof(InterfaceLib::BitMap));
        raw = true;
      }
      if (!raw) {
        // portRect is a drawing viewport, not the origin of the bitmap storage.
        const CGRect full = CGContextConvertRectToUserSpace(context, CGRectMake(
            0, 0, CGBitmapContextGetWidth(context), CGBitmapContextGetHeight(context)));
        const CGFloat h = CGBitmapContextGetHeight(context);
        const CGFloat edges[] = {CGRectGetMinX(full), h - CGRectGetMaxY(full),
                                 CGRectGetMaxX(full), h - CGRectGetMinY(full)};
        for (CGFloat edge : edges)
          if (edge < INT16_MIN || edge > INT16_MAX)
            throw std::invalid_argument("QuickDraw bitmap coordinates are not representable");
        bounds.left = edges[0]; bounds.top = edges[1];
        bounds.right = edges[2]; bounds.bottom = edges[3];
        return;
      }
    } else {
      InterfaceLib::BitMap header = read<InterfaceLib::BitMap>(allocator, address);
      const unsigned flags = static_cast<uint16_t>(header.rowBytes.Get()) & 0xc000;
      if (flags == 0xc000) {
        address = read<Common::UInt32>(allocator, header.baseAddr.Get()).Get();
        header = read<InterfaceLib::BitMap>(allocator, address);
      }
      if (static_cast<uint16_t>(header.rowBytes.Get()) & 0x8000)
        map = read<InterfaceLib::PixMap>(allocator, address);
      else
        std::memcpy(&map, &header, sizeof(header));
      raw = true;
    }
    bounds = map.bounds;
    const int w = bounds.right.Get() - bounds.left.Get();
    const int h = bounds.bottom.Get() - bounds.top.Get();
    const bool color = static_cast<uint16_t>(map.rowBytes.Get()) & 0x8000;
    depth = color ? map.pixelSize.Get() : 1;
    stride = static_cast<uint16_t>(map.rowBytes.Get()) & 0x3fff;
    if (w <= 0 || h <= 0 ||
        (depth != 1 && depth != 2 && depth != 4 && depth != 8 &&
         depth != 16 && depth != 32) ||
        (color && (map.packType.Get() > 1 || map.packType.Get() < 0 ||
         map.pixelType.Get() != (depth <= 8 ? 0 : 16) ||
         map.cmpCount.Get() != (depth <= 8 ? 1 : 3) ||
         map.cmpSize.Get() != (depth <= 8 ? depth : depth == 16 ? 5 : 8))))
      throw std::invalid_argument("CopyBits does not support this bitmap layout");
    width = w;
    height = h;
    if (stride < (width * depth + 7) / 8 ||
        height > std::numeric_limits<size_t>::max() / stride ||
        width > std::numeric_limits<size_t>::max() / height / 4)
      throw std::invalid_argument("CopyBits received invalid bitmap dimensions");
    if (!writable && sample && sample->right.Get() > sample->left.Get() &&
        sample->bottom.Get() > sample->top.Get()) {
      if (sample->left.Get() < bounds.left.Get() || sample->top.Get() < bounds.top.Get() ||
          sample->right.Get() > bounds.right.Get() || sample->bottom.Get() > bounds.bottom.Get())
        throw std::invalid_argument("QuickDraw copy rectangle exceeds its bitmap");
      const size_t bit = size_t(sample->left.Get() - bounds.left.Get()) * depth;
      const size_t top = sample->top.Get() - bounds.top.Get();
      firstBit = bit % 8;
      width = sample->right.Get() - sample->left.Get();
      height = sample->bottom.Get() - sample->top.Get();
      const size_t croppedStride = (firstBit + width * depth + 7) / 8;
      const size_t end = (top + height - 1) * stride + bit / 8 + croppedStride;
      require_range(allocator, map.baseAddr.Get(), end);
      bytes.resize(croppedStride * height);
      for (size_t y = 0; y < height; ++y)
        if (!allocator.ReadGuestMemory(map.baseAddr.Get() + (top + y) * stride + bit / 8,
              bytes.data() + y * croppedStride, croppedStride))
          throw std::invalid_argument("CopyBits could not read bitmap pixels");
      stride = croppedStride;
      bounds = *sample;
    } else if (writable && sample &&
               sample->right.Get() > sample->left.Get() &&
               sample->bottom.Get() > sample->top.Get()) {
      require_range(allocator, map.baseAddr.Get(), stride * height, true);
      const int left = std::max<int>(bounds.left.Get(), sample->left.Get());
      const int top = std::max<int>(bounds.top.Get(), sample->top.Get());
      const int right = std::min<int>(bounds.right.Get(), sample->right.Get());
      const int bottom = std::min<int>(bounds.bottom.Get(), sample->bottom.Get());
      if (left < right && top < bottom &&
          (right - left < w || bottom - top < h)) {
        const size_t bit = size_t(left - bounds.left.Get()) * depth;
        firstBit = bit % 8;
        writeStride = stride;
        writeBase = map.baseAddr.Get() + size_t(top - bounds.top.Get()) * stride +
                    bit / 8;
        width = right - left;
        height = bottom - top;
        stride = (firstBit + width * depth + 7) / 8;
        bytes.resize(stride * height);
        for (size_t y = 0; y < height; ++y)
          if (!allocator.ReadGuestMemory(writeBase + y * writeStride,
                                         bytes.data() + y * stride, stride))
            throw std::invalid_argument("CopyBits could not read bitmap pixels");
        bounds.left = left; bounds.top = top;
        bounds.right = right; bounds.bottom = bottom;
      } else {
        bytes.resize(stride * height);
        if (!allocator.ReadGuestMemory(map.baseAddr.Get(), bytes.data(), bytes.size()))
          throw std::invalid_argument("CopyBits could not read bitmap pixels");
      }
    } else {
      require_range(allocator, map.baseAddr.Get(), stride * height, writable);
      bytes.resize(stride * height);
      if (!allocator.ReadGuestMemory(map.baseAddr.Get(), bytes.data(), bytes.size()))
        throw std::invalid_argument("CopyBits could not read bitmap pixels");
    }
    if (depth <= 8) {
      if (!color) {
        colors[0] = 0xffffff;
        colors[1] = 0;
        present[0] = present[1] = true;
      } else {
        const uint32_t table = read<Common::UInt32>(allocator, map.pmTable.Get()).Get();
        const InterfaceLib::ColorTable header = read<InterfaceLib::ColorTable>(allocator, table);
        const int count = header.count.Get() + 1;
        if (count <= 0 || count > (1 << depth))
          throw std::invalid_argument("CopyBits received an invalid color table");
        require_range(allocator, table, sizeof(InterfaceLib::ColorTable) + count * sizeof(InterfaceLib::ColorSpec));
        std::array<InterfaceLib::ColorSpec, 256> specs{};
        if (!allocator.ReadGuestMemory(table + sizeof(InterfaceLib::ColorTable),
                                       specs.data(), count * sizeof(specs[0])))
          throw std::invalid_argument("CopyBits could not read guest memory");
        for (int i = 0; i < count; ++i) {
          const auto& spec = specs[i];
          const unsigned index = (static_cast<uint16_t>(header.flags.Get()) & 0x8000)
              ? i : static_cast<uint16_t>(spec.value.Get());
          if (index >= (1u << depth))
            throw std::invalid_argument("CopyBits received an invalid color index");
          colors[index] = (static_cast<uint32_t>(spec.rgb.red.Get() >> 8) << 16) |
                          (static_cast<uint32_t>(spec.rgb.green.Get() >> 8) << 8) |
                          (spec.rgb.blue.Get() >> 8);
          present[index] = true;
        }
      }
    }
    pixels.resize(width * height * 4);
    ClassixDecodedPICT indexed;
    indexed.width = width;
    indexed.height = height;
    indexed.colors = colors;
    if (depth <= 8) indexed.indices.resize(width * height);
    if (depth == 8) {
      std::array<std::array<uint8_t, 4>, 256> rgba{};
      for (size_t i = 0; i < rgba.size(); ++i)
        rgba[i] = {0xff, static_cast<uint8_t>(colors[i] >> 16),
                   static_cast<uint8_t>(colors[i] >> 8), static_cast<uint8_t>(colors[i])};
      for (size_t y = 0; y < height; ++y) {
        const uint8_t* row = bytes.data() + y * stride;
        uint8_t* indices = indexed.indices.data() + y * width;
        uint8_t* output = pixels.data() + y * width * 4;
        std::memcpy(indices, row, width);
        for (size_t x = 0; x < width; ++x) {
          const uint8_t index = row[x];
          std::memcpy(output + x * 4, rgba[index].data(), 4);
        }
      }
    } else for (size_t y = 0; y < height; ++y) {
      for (size_t x = 0; x < width; ++x) {
        const uint8_t* row = bytes.data() + y * stride;
        uint32_t value;
        if (depth <= 8) {
          const size_t bit = firstBit + x * depth;
          const unsigned shift = 8 - depth - bit % 8;
          const uint8_t index = (row[bit / 8] >> shift) & ((1u << depth) - 1);
          indexed.indices[y * width + x] = index;
          value = colors[index];
        } else if (depth == 16) {
          const unsigned packed = (unsigned{row[x * 2]} << 8) | row[x * 2 + 1];
          const auto expand = [](unsigned v) { return (v << 3) | (v >> 2); };
          value = (expand((packed >> 10) & 31) << 16) |
                  (expand((packed >> 5) & 31) << 8) | expand(packed & 31);
        } else {
          value = rgb(row + x * 4);
        }
        uint8_t* pixel = pixels.data() + (y * width + x) * 4;
        pixel[0] = 0xff;
        pixel[1] = value >> 16;
        pixel[2] = value >> 8;
        pixel[3] = value;
      }
    }
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    owned.value = CGBitmapContextCreate(pixels.data(), width, height, 8, width * 4,
        space, static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!owned.value) throw std::runtime_error("CopyBits could not create a bitmap context");
    context = owned.value;
    if (depth <= 8)
      ClassixTrackPictPalettePixels(context, 0, CGRectMake(0, 0, width, height), indexed);
    CGContextTranslateCTM(context, -bounds.left.Get(), bounds.top.Get());
  }

  struct ColorCacheEntry {
    uint32_t key = 0;
    unsigned index = 0;
  };

  void store(const uint8_t* pixel, size_t x, size_t y, bool tracked,
             const std::vector<uint16_t>& indices,
             std::array<ColorCacheEntry, 256>& cache) {
    uint8_t* row = bytes.data() + y * stride;
    if (depth <= 8) {
      unsigned best = 256;
      const uint32_t value = rgb(pixel);
      const unsigned known = tracked ? indices[y * width + x] : 256;
      if (known < (1u << depth) && colors[known] == value)
        best = known;
      else {
        auto& entry = cache[(value * 2654435761u) >> 24];
        if (entry.key == value + 1) {
          best = entry.index;
        } else {
          unsigned distance = UINT32_MAX;
          for (unsigned i = 0; i < (1u << depth); ++i) {
            if (!present[i]) continue;
            const int r = int(pixel[1]) - int((colors[i] >> 16) & 255);
            const int g = int(pixel[2]) - int((colors[i] >> 8) & 255);
            const int b = int(pixel[3]) - int(colors[i] & 255);
            const unsigned d = r * r + g * g + b * b;
            if (d < distance) { best = i; distance = d; }
          }
          entry = {value + 1, best};
        }
      }
      const size_t bit = firstBit + x * depth;
      const unsigned shift = 8 - depth - (bit % 8);
      const unsigned mask = ((1u << depth) - 1) << shift;
      row[bit / 8] = (row[bit / 8] & ~mask) | (best << shift);
    } else if (depth == 16) {
      const unsigned value = ((pixel[1] >> 3) << 10) |
                             ((pixel[2] >> 3) << 5) | (pixel[3] >> 3);
      row[x * 2] = (row[x * 2] & 0x80) | (value >> 8);
      row[x * 2 + 1] = value;
    } else {
      std::memcpy(row + x * 4 + 1, pixel + 1, 3);
    }
  }

  void commit(const std::vector<CGRect>& clips) {
    if (!raw) return;
    CGContextFlush(context);
    std::array<uint32_t, 256> trackedColors{};
    std::array<ColorCacheEntry, 256> cache{};
    std::vector<uint16_t> indices;
    const bool tracked = depth <= 8 &&
        ClassixGetPictPalettePixels(context, trackedColors, indices);
    const auto* data = static_cast<const uint8_t*>(CGBitmapContextGetData(context));
    const size_t bytesPerRow = CGBitmapContextGetBytesPerRow(context);
    const auto clamp = [](CGFloat value, size_t limit) {
      return static_cast<size_t>(std::clamp(value, CGFloat{0}, CGFloat(limit)));
    };
    // A pixel belongs to a clip when its centre does, as CGRectContainsPoint
    // decides: min <= centre < max.
    const CGFloat flippedTop = CGFloat(height) - bounds.top.Get() - 0.5;
    for (CGRect clip : clips) {
      if (CGRectIsNull(clip) || CGRectIsEmpty(clip)) continue;
      clip = CGRectStandardize(clip);
      const size_t left = clamp(std::ceil(CGRectGetMinX(clip) - bounds.left.Get() - 0.5), width);
      const size_t right = clamp(std::ceil(CGRectGetMaxX(clip) - bounds.left.Get() - 0.5), width);
      const size_t top = clamp(std::floor(flippedTop - CGRectGetMaxY(clip)) + 1, height);
      const size_t bottom = clamp(std::floor(flippedTop - CGRectGetMinY(clip)) + 1, height);
      for (size_t y = top; y < bottom; ++y)
        for (size_t x = left; x < right; ++x)
          store(data + y * bytesPerRow + x * 4, x, y, tracked, indices, cache);
    }
    if (writeBase) {
      for (size_t y = 0; y < height; ++y)
        if (!globals.allocator.WriteGuestMemory(writeBase + y * writeStride,
                                                 bytes.data() + y * stride, stride))
          throw std::runtime_error("CopyBits could not write destination pixels");
    } else if (!globals.allocator.WriteGuestMemory(map.baseAddr.Get(), bytes.data(), bytes.size()))
      throw std::runtime_error("CopyBits could not write destination pixels");
  }
};

void intersect(std::vector<CGRect>& clips, const std::vector<CGRect>& other) {
  std::vector<CGRect> result;
  for (CGRect a : clips)
    for (CGRect b : other) {
      const CGRect rect = CGRectIntersection(a, b);
      if (!CGRectIsEmpty(rect) && !CGRectIsNull(rect)) result.push_back(rect);
    }
  clips = std::move(result);
}

std::vector<CGRect> region_rects(Globals* globals, uint32_t handle, CGContextRef context) {
  const auto region = classix_read_region(globals, handle);
  return classix_region_rects(region, CGBitmapContextGetHeight(context));
}
void require_rectangle(const Bitmap& bitmap, const InterfaceLib::Rect& rect) {
  if (rect.left.Get() < bitmap.bounds.left.Get() ||
      rect.top.Get() < bitmap.bounds.top.Get() ||
      rect.right.Get() > bitmap.bounds.right.Get() ||
      rect.bottom.Get() > bitmap.bounds.bottom.Get() ||
      rect.right.Get() - bitmap.bounds.left.Get() >
          static_cast<int64_t>(CGBitmapContextGetWidth(bitmap.context)) ||
      rect.bottom.Get() - bitmap.bounds.top.Get() >
          static_cast<int64_t>(CGBitmapContextGetHeight(bitmap.context)))
    throw std::invalid_argument("QuickDraw copy rectangle exceeds its bitmap");
}

struct MaskCoverage {
  std::vector<CGRect> selected, opaque, partial;
  std::vector<uint32_t> colors;
  size_t left = 0, top = 0, width = 0, height = 0;
};

MaskCoverage mask_rects(const Bitmap& mask, const InterfaceLib::Rect& maskRect,
                       const Bitmap& destination, const InterfaceLib::Rect& rect) {
  const int width = rect.right.Get() - rect.left.Get();
  const int height = rect.bottom.Get() - rect.top.Get();
  const int maskWidth = maskRect.right.Get() - maskRect.left.Get();
  const int maskHeight = maskRect.bottom.Get() - maskRect.top.Get();
  const int left = std::max<int>(rect.left.Get(), destination.bounds.left.Get());
  const int right = std::min({int(rect.right.Get()), int(destination.bounds.right.Get()),
      destination.bounds.left.Get() + int(CGBitmapContextGetWidth(destination.context))});
  const int top = std::max<int>(rect.top.Get(), destination.bounds.top.Get());
  const int bottom = std::min({int(rect.bottom.Get()), int(destination.bounds.bottom.Get()),
      destination.bounds.top.Get() + int(CGBitmapContextGetHeight(destination.context))});
  const CGFloat contextHeight = CGBitmapContextGetHeight(destination.context);
  const size_t contextWidth = CGBitmapContextGetWidth(destination.context);
  CGContextFlush(mask.context);
  const auto* pixels = static_cast<const uint8_t*>(CGBitmapContextGetData(mask.context));
  const size_t stride = CGBitmapContextGetBytesPerRow(mask.context);
  auto color_at = [&](int x, int y) -> uint32_t {
    const size_t mx = maskRect.left.Get() - mask.bounds.left.Get() +
        ((int64_t{x - rect.left.Get()} * 2 + 1) * maskWidth) / (int64_t{width} * 2);
    const size_t my = maskRect.top.Get() - mask.bounds.top.Get() +
        ((int64_t{y - rect.top.Get()} * 2 + 1) * maskHeight) / (int64_t{height} * 2);
    if (mask.raw && mask.depth == 1)
      return (mask.bytes[my * mask.stride + (mask.firstBit + mx) / 8] &
          (0x80 >> ((mask.firstBit + mx) % 8))) ? 0 : 0xffffff;
    return rgb(pixels + my * stride + mx * 4);
  };
  struct Run { int left, right; size_t index; bool opaque; };
  std::vector<Run> previous, current;
  MaskCoverage result;
  const CGRect deviceBounds = CGRectIntersection(
      CGRectIntegral(CGContextConvertRectToDeviceSpace(destination.context,
          cg_rect(rect, destination.context))),
      CGRectMake(0, 0, contextWidth, contextHeight));
  if (CGRectIsNull(deviceBounds) || CGRectIsEmpty(deviceBounds)) return result;
  result.left = deviceBounds.origin.x;
  result.top = deviceBounds.origin.y;
  result.width = deviceBounds.size.width;
  result.height = deviceBounds.size.height;
  auto record_color = [&](int x, int y, uint32_t color) {
    if (color == 0 || color == 0xffffff) return;
    if (result.colors.empty())
      result.colors.assign(result.width * result.height, 0xffffff);
    const CGPoint device = CGContextConvertPointToDeviceSpace(destination.context,
        CGPointMake(x + 0.5, contextHeight - y - 0.5));
    if (device.x >= result.left && device.y >= result.top &&
        device.x < result.left + result.width && device.y < result.top + result.height)
      result.colors[(static_cast<size_t>(device.y) - result.top) * result.width +
          static_cast<size_t>(device.x) - result.left] = color;
  };
  for (int y = top; y < bottom; ++y) {
    current.clear();
    size_t previousIndex = 0;
    for (int x = left; x < right;) {
      const uint32_t color = color_at(x, y);
      if (color == 0xffffff) { ++x; continue; }
      const bool opaque = color == 0;
      record_color(x, y, color);
      const int start = x++;
      while (x < right) {
        const uint32_t next = color_at(x, y);
        if (next == 0xffffff || (next == 0) != opaque) break;
        record_color(x, y, next);
        ++x;
      }
      while (previousIndex < previous.size() && previous[previousIndex].left < start)
        ++previousIndex;
      size_t index;
      if (previousIndex < previous.size() && previous[previousIndex].left == start &&
          previous[previousIndex].right == x && previous[previousIndex].opaque == opaque) {
        index = previous[previousIndex].index;
        auto& rects = opaque ? result.opaque : result.partial;
        rects[index].origin.y -= 1;
        rects[index].size.height += 1;
      } else {
        auto& rects = opaque ? result.opaque : result.partial;
        index = rects.size();
        rects.push_back(CGRectMake(start, contextHeight - y - 1, x - start, 1));
      }
      current.push_back({start, x, index, opaque});
    }
    previous.swap(current);
  }
  result.selected = result.opaque;
  result.selected.insert(result.selected.end(), result.partial.begin(), result.partial.end());
  return result;
}

void copy_bits(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
               const Bitmap* mask = nullptr, const InterfaceLib::Rect* maskRect = nullptr) {
  if (state->r7 != 0)
    throw std::invalid_argument("CopyBits currently supports only srcCopy");
  const InterfaceLib::Rect sourceRect = read<InterfaceLib::Rect>(globals->allocator, state->r5);
  const InterfaceLib::Rect destinationRect = read<InterfaceLib::Rect>(globals->allocator, state->r6);
  const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
  auto bitmap = [&](uint32_t address, bool writable, const InterfaceLib::Rect* sample) -> Bitmap {
    try {
      return Bitmap(*globals, address, writable, sample);
    } catch (const std::invalid_argument&) {
      std::fprintf(stderr, "CopyBits failed: src=0x%08x dst=0x%08x bitmap=%s "
          "source=(%d,%d,%d,%d) destination=(%d,%d,%d,%d)\n",
          state->r3, state->r4, writable ? "destination" : "source",
          sourceRect.left.Get(), sourceRect.top.Get(), sourceRect.right.Get(),
          sourceRect.bottom.Get(), destinationRect.left.Get(), destinationRect.top.Get(),
          destinationRect.right.Get(), destinationRect.bottom.Get());
      throw;
    }
  };
  Bitmap source = bitmap(state->r3, false, &sourceRect);
  Bitmap destination = bitmap(state->r4, true, &destinationRect);
  const int sw = sourceRect.right.Get() - sourceRect.left.Get();
  const int sh = sourceRect.bottom.Get() - sourceRect.top.Get();
  const int dw = destinationRect.right.Get() - destinationRect.left.Get();
  const int dh = destinationRect.bottom.Get() - destinationRect.top.Get();
  if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
  require_rectangle(source, sourceRect);
  const CGRect target = cg_rect(destinationRect, destination.context);
  std::vector<CGRect> clips{target};
  const char* emptyAt = nullptr;
  auto clip_to = [&](const std::vector<CGRect>& rects, const char* stage) {
    const bool wasEmpty = clips.empty();
    intersect(clips, rects);
    if (!wasEmpty && clips.empty()) emptyAt = stage;
  };
  clip_to({cg_rect(destination.bounds, destination.context)}, "destination-bounds");
  auto& current = globals->grafPorts.GetCurrentPort();
  const bool isCurrent = destination.port == &current;
  if (isCurrent) {
    // Raw PixMaps use their own height, while the registered port context may
    // still be a screen-sized surface. Clip coordinates must follow the pixels.
    const CGFloat offset = CGFloat(CGBitmapContextGetHeight(destination.context)) -
        CGFloat(CGBitmapContextGetHeight(globals->grafPorts.ContextOfGrafPort(current)));
    auto portClips = globals->grafPorts.CopyBitsClipRects(current, !destination.raw);
    for (auto& rect : portClips) rect.origin.y += offset;
    clip_to(portClips, "port");
    const uint32_t clip = current.IsColor() ? current.color.clipRgn.Get() : current.gray.clipRgn.Get();
    const uint32_t visible = current.IsColor() ? current.color.visRgn.Get() : current.gray.visRgn.Get();
    if (clip) clip_to(region_rects(globals, clip, destination.context), "clip-region");
    if (visible) clip_to(region_rects(globals, visible, destination.context), "visible-region");
  }
  if (state->r8)
    clip_to(region_rects(globals, state->r8, destination.context), "mask-region");
  MaskCoverage coverage;
  if (mask) {
    require_rectangle(*mask, *maskRect);
    if (maskRect->right.Get() - maskRect->left.Get() != sw ||
        maskRect->bottom.Get() - maskRect->top.Get() != sh)
      throw std::invalid_argument("CopyMask source and mask rectangles must have equal sizes");
    coverage = mask_rects(*mask, *maskRect, destination, destinationRect);
    clip_to(coverage.selected, "mask-bitmap");
  }

  if (trace && *trace && *trace != '0') {
    using Counts = std::array<std::array<unsigned long long, 2>, 2>;
    static thread_local std::unordered_map<uint32_t, Counts> counts;
    const bool surface = !destination.raw;
    const auto count = ++counts[destination.key][surface][clips.empty()];
    const unsigned interval = surface ? 32 : 2048;
    if (count <= 8 || count % interval == 0) {
      InterfaceLib::Rect maskBox{};
      if (state->r8) {
        const uint32_t region = read<Common::UInt32>(globals->allocator, state->r8).Get();
        if (region) maskBox = read<InterfaceLib::Rect>(globals->allocator, region + 2);
      }
      CGRect clipBox = CGRectNull;
      for (CGRect clip : clips) clipBox = CGRectUnion(clipBox, clip);
      if (CGRectIsNull(clipBox)) clipBox = CGRectZero;
      std::fprintf(stderr,
          "%s src=0x%08x dst=0x%08x current=0x%08x "
          "sourcePort=0x%08x destinationPort=0x%08x storage=%s->%s "
          "source=(%d,%d,%d,%d) destination=(%d,%d,%d,%d) "
          "dstBounds=(%d,%d,%d,%d) maskRgn=(%d,%d,%d,%d) clips=%zu "
          "clipBox=(%g,%g %gx%g) emptyAt=%s caller=0x%08x sample=%llu\n",
          mask ? "COPYMASK" : "COPYBITS",
          state->r3, state->r4, globals->allocator.ToIntPtr(&current),
          source.key, destination.key, source.raw ? "guest" : "surface",
          destination.raw ? "guest" : "surface",
          sourceRect.left.Get(), sourceRect.top.Get(), sourceRect.right.Get(), sourceRect.bottom.Get(),
          destinationRect.left.Get(), destinationRect.top.Get(),
          destinationRect.right.Get(), destinationRect.bottom.Get(),
          destination.bounds.left.Get(), destination.bounds.top.Get(),
          destination.bounds.right.Get(), destination.bounds.bottom.Get(),
          maskBox.left.Get(), maskBox.top.Get(), maskBox.right.Get(), maskBox.bottom.Get(),
          clips.size(), clipBox.origin.x, clipBox.origin.y, clipBox.size.width, clipBox.size.height,
          emptyAt ? emptyAt : "none", state->lr, count);
    }
  }
  if (clips.empty()) return;

  CGContextFlush(source.context);
  Image image{CGBitmapContextCreateImage(source.context)};
  if (!image.value) throw std::runtime_error("CopyBits could not snapshot its source");
  const CGFloat sx = target.size.width / sw, sy = target.size.height / sh;
  const CGRect imageTarget = CGRectMake(
      target.origin.x - (sourceRect.left.Get() - source.bounds.left.Get()) * sx,
      target.origin.y + target.size.height - CGImageGetHeight(image.value) * sy +
          (sourceRect.top.Get() - source.bounds.top.Get()) * sy,
      CGImageGetWidth(image.value) * sx, CGImageGetHeight(image.value) * sy);
  Context snapshot;
  CGContextRef paletteSource = source.context;
  if (source.context == destination.context) {
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    snapshot.value = CGBitmapContextCreate(nullptr, CGImageGetWidth(image.value),
        CGImageGetHeight(image.value), 8, 0, space,
        static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!snapshot.value) throw std::runtime_error("CopyBits could not snapshot source indices");
    const CGRect full = CGRectMake(0, 0, CGImageGetWidth(image.value), CGImageGetHeight(image.value));
    CGContextDrawImage(snapshot.value, full, image.value);
    ClassixCopyPictPalettePixels(source.context, source.key, snapshot.value, 0, full, full);
    paletteSource = snapshot.value;
  }
  GraphicsState saved(destination.context);
  if (!isCurrent) CGContextResetClip(destination.context);
  CGContextSetInterpolationQuality(destination.context, kCGInterpolationNone);
  CGContextSetBlendMode(destination.context, kCGBlendModeCopy);
  CGContextBeginPath(destination.context);
  CGContextAddRects(destination.context, clips.data(), clips.size());
  CGContextClip(destination.context);
  Context blended;
  if (!coverage.partial.empty()) {
    const size_t width = coverage.width;
    const size_t height = coverage.height;
    const CGFloat destinationHeight = CGBitmapContextGetHeight(destination.context);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    blended.value = CGBitmapContextCreate(nullptr, width, height, 8, 0, space,
        static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!blended.value) throw std::runtime_error("CopyMask could not create a blend context");
    CGContextTranslateCTM(blended.value, -CGFloat(coverage.left),
        CGFloat(coverage.top + height) - destinationHeight);
    CGContextConcatCTM(blended.value, CGContextGetCTM(destination.context));
    CGContextSetInterpolationQuality(blended.value, kCGInterpolationNone);
    CGContextDrawImage(blended.value, imageTarget, image.value);
    CGContextFlush(blended.value);
    CGContextFlush(destination.context);
    auto* sourcePixels = static_cast<uint8_t*>(CGBitmapContextGetData(blended.value));
    const auto* destinationPixels =
        static_cast<const uint8_t*>(CGBitmapContextGetData(destination.context));
    const size_t sourceStride = CGBitmapContextGetBytesPerRow(blended.value);
    const size_t destinationStride = CGBitmapContextGetBytesPerRow(destination.context);
    for (size_t y = 0; y < height; ++y) {
      for (size_t x = 0; x < width; ++x) {
        const uint32_t color = coverage.colors[y * width + x];
        if (color == 0xffffff) continue;
        uint8_t* sourcePixel = sourcePixels + y * sourceStride + x * 4;
        const uint8_t* destinationPixel = destinationPixels +
            (y + coverage.top) * destinationStride + (x + coverage.left) * 4;
        for (unsigned component = 1; component <= 3; ++component) {
          const unsigned weight = (color >> ((3 - component) * 8)) & 255;
          sourcePixel[component] =
              ((255 - weight) * sourcePixel[component] +
               weight * destinationPixel[component] + 127) / 255;
        }
      }
    }
    Image blendedImage{CGBitmapContextCreateImage(blended.value)};
    if (!blendedImage.value) throw std::runtime_error("CopyMask could not snapshot blended pixels");
    GraphicsState identity(destination.context);
    CGContextConcatCTM(destination.context,
        CGAffineTransformInvert(CGContextGetCTM(destination.context)));
    CGContextDrawImage(destination.context, CGRectMake(coverage.left,
        destinationHeight - coverage.top - height, width, height), blendedImage.value);
  } else {
    CGContextDrawImage(destination.context, imageTarget, image.value);
  }
  auto opaqueClips = clips;
  if (mask) intersect(opaqueClips, coverage.opaque);
  for (CGRect clip : opaqueClips)
    ClassixCopyPictPalettePixels(paletteSource, source.key,
        destination.context, destination.raw ? 0 : destination.key, clip, imageTarget);
  if (!coverage.partial.empty()) {
    auto partialClips = clips;
    intersect(partialClips, coverage.partial);
    ClassixDecodedPICT direct;
    direct.width = direct.height = 1;
    for (CGRect clip : partialClips)
      ClassixTrackPictPalettePixels(destination.context,
          destination.raw ? 0 : destination.key, clip, direct);
  }
  destination.commit(clips);
  if (!destination.raw) {
    for (CGRect clip : clips)
      if (!globals->grafPorts.UpdateRegion(*destination.port, clip))
        globals->ipc().PerformAction<void>(IPCMessage::SetDirtyRect, destination.key,
            globals->grafPorts.SurfaceRect(*destination.port, clip));
  }
}
}  // namespace

// A replaced port bitmap owns guest pixels, not the port's original screen surface.
struct ClassixPortDrawing::Impl {
  InterfaceLib::Globals& globals;
  std::unique_ptr<Bitmap> bitmap;
  CGContextRef original;
  std::vector<CGRect> clips;
  int exceptions = std::uncaught_exceptions();

  Impl(InterfaceLib::Globals& globals, std::unique_ptr<Bitmap> bitmap)
      : globals(globals), bitmap(std::move(bitmap)) {
    auto& port = *this->bitmap->port;
    CGContextRef context = this->bitmap->context;
    original = globals.grafPorts.ContextOfGrafPort(port);
    const CGFloat offset = CGFloat(CGBitmapContextGetHeight(context)) -
        CGFloat(CGBitmapContextGetHeight(original));
    clips = globals.grafPorts.CopyBitsClipRects(port, false);
    for (auto& clip : clips) clip.origin.y += offset;
    intersect(clips, {cg_rect(this->bitmap->bounds, context)});
    const uint32_t clip = port.IsColor() ? port.color.clipRgn.Get() : port.gray.clipRgn.Get();
    const uint32_t visible = port.IsColor() ? port.color.visRgn.Get() : port.gray.visRgn.Get();
    if (clip) intersect(clips, region_rects(&globals, clip, context));
    if (visible) intersect(clips, region_rects(&globals, visible, context));
    CGContextBeginPath(context);
    if (!clips.empty()) CGContextAddRects(context, clips.data(), clips.size());
    CGContextClip(context);
    uint32_t foreground = port.IsColor() ? 0 :
        static_cast<uint32_t>(port.gray.fgColor.Get());
    if (port.IsColor()) {
      const auto& color = port.color.rgbFgColor;
      CGContextSetRGBFillColor(context, color.red.Get() / 65535.0,
          color.green.Get() / 65535.0, color.blue.Get() / 65535.0, 1);
      CGContextSetRGBStrokeColor(context, color.red.Get() / 65535.0,
          color.green.Get() / 65535.0, color.blue.Get() / 65535.0, 1);
    } else {
      CGContextSetRGBFillColor(context, ((foreground >> 16) & 255) / 255.0,
          ((foreground >> 8) & 255) / 255.0, (foreground & 255) / 255.0, 1);
      CGContextSetRGBStrokeColor(context, ((foreground >> 16) & 255) / 255.0,
          ((foreground >> 8) & 255) / 255.0, (foreground & 255) / 255.0, 1);
    }
    CGContextSetShouldAntialias(context, false);
    CGContextSetShouldSmoothFonts(context, false);
    const auto& size = port.IsColor() ? port.color.pnSize : port.gray.pnSize;
    CGContextSetLineWidth(context, std::max<int>(1, size.h.Get()));
    const int16_t font = port.IsColor() ? port.color.txFont.Get() : port.gray.txFont.Get();
    const int16_t textSize = port.IsColor() ? port.color.txSize.Get() : port.gray.txSize.Get();
    CGContextSelectFont(context, classix_text_font_name(font),
        std::max<int>(1, textSize), kCGEncodingMacRoman);
    CGContextSetTextMatrix(context, CGContextGetTextMatrix(original));
    guestDrawingPorts.insert(&port);
    globals.grafPorts.ExchangeDrawingContext(port, context, true);
  }

  ~Impl() {
    globals.grafPorts.ExchangeDrawingContext(*bitmap->port, original, false);
    guestDrawingPorts.erase(bitmap->port);
  }
};

ClassixPortDrawing::ClassixPortDrawing(InterfaceLib::Globals* globals) {
  init(globals, nullptr);
}

ClassixPortDrawing::ClassixPortDrawing(InterfaceLib::Globals* globals,
                                       PPCVM::MachineState* state, bool relative) {
  auto& port = globals->grafPorts.GetCurrentPort();
  const int x = port.color.pnLoc.h.Get();
  const int y = port.color.pnLoc.v.Get();
  const int endX = static_cast<int16_t>(state->r3 + (relative ? x : 0));
  const int endY = static_cast<int16_t>(state->r4 + (relative ? y : 0));
  const int margin = std::max<int>(1, port.color.pnSize.h.Get()) + 2;
  const auto coordinate = [](int value) {
    return static_cast<int16_t>(std::clamp(value, int{INT16_MIN}, int{INT16_MAX}));
  };
  InterfaceLib::Rect bounds{};
  bounds.left = coordinate(std::min(x, endX) - margin);
  bounds.top = coordinate(std::min(y, endY) - margin);
  bounds.right = coordinate(std::max(x, endX) + margin + 1);
  bounds.bottom = coordinate(std::max(y, endY) + margin + 1);
  init(globals, &bounds);
}

ClassixPortDrawing::ClassixPortDrawing(InterfaceLib::Globals* globals,
                                       PPCVM::MachineState* state, ClassixDrawingArea area) {
  auto& allocator = globals->allocator;
  auto& port = globals->grafPorts.GetCurrentPort();
  const int margin = std::max<int>({1, port.color.pnSize.h.Get(), port.color.pnSize.v.Get()}) + 2;
  int left = std::numeric_limits<int>::max(), top = left;
  int right = std::numeric_limits<int>::min(), bottom = right;
  if (area == ClassixDrawingArea::RectInR3) {
    if (allocator.IsGuestMemoryAccessible(state->r3, sizeof(InterfaceLib::Rect))) {
      const auto& rect = *allocator.ToPointer<InterfaceLib::Rect>(state->r3);
      left = rect.left.Get(); top = rect.top.Get();
      right = rect.right.Get(); bottom = rect.bottom.Get();
    }
  } else if (area == ClassixDrawingArea::PolygonInR3) {
    // polyBBox can be stale in hand-built polygons, so use the points.
    const uint32_t polygon = allocator.IsGuestMemoryAccessible(state->r3, 4)
        ? allocator.ToPointer<Common::UInt32>(state->r3)->Get() : 0;
    const unsigned size = polygon && allocator.IsGuestMemoryAccessible(polygon, 10)
        ? allocator.ToPointer<Common::UInt16>(polygon)->Get() : 0;
    if (size >= 14 && allocator.IsGuestMemoryAccessible(polygon, size)) {
      const auto* points = allocator.ToPointer<Common::SInt16>(polygon + 10);
      for (unsigned i = 0; i < (size - 10) / 4; ++i) {
        top = std::min<int>(top, points[i * 2].Get());
        bottom = std::max<int>(bottom, points[i * 2].Get());
        left = std::min<int>(left, points[i * 2 + 1].Get());
        right = std::max<int>(right, points[i * 2 + 1].Get());
      }
    }
  } else {
    // Text is drawn from the pen's baseline; bound its rows, not its width.
    const int size = port.color.txSize.Get() > 0 ? port.color.txSize.Get() : 12;
    left = INT16_MIN;
    right = INT16_MAX;
    top = port.color.pnLoc.v.Get() - 3 * size;
    bottom = port.color.pnLoc.v.Get() + 2 * size;
  }
  if (left > right || top > bottom) {
    init(globals, nullptr);
    return;
  }
  const auto coordinate = [](int value) {
    return static_cast<int16_t>(std::clamp(value, int{INT16_MIN}, int{INT16_MAX}));
  };
  InterfaceLib::Rect bounds{};
  bounds.left = coordinate(left - margin);
  bounds.top = coordinate(top - margin);
  bounds.right = coordinate(right + margin + 1);
  bounds.bottom = coordinate(bottom + margin + 1);
  init(globals, &bounds);
}

void ClassixPortDrawing::init(InterfaceLib::Globals* globals, const InterfaceLib::Rect* bounds) {
  globals_ = globals;
  auto& port = globals->grafPorts.GetCurrentPort();
  if (guestDrawingPorts.count(&port)) return;
  auto bitmap = std::make_unique<Bitmap>(*globals,
      globals->allocator.ToIntPtr(&port) + offsetof(InterfaceLib::GrafPort, portBits), true, bounds);
  if (bitmap->raw) impl = std::make_unique<Impl>(*globals, std::move(bitmap));
}

ClassixPortDrawing::~ClassixPortDrawing() noexcept(false) {
  if (!impl || std::uncaught_exceptions() != impl->exceptions) return;
  impl->bitmap->commit(impl->clips);
}

void ClassixPortDrawing::paintPatternXor(const InterfaceLib::Rect& rect,
                                        const InterfaceLib::Pattern& pattern,
                                        void (*color_to_index)(InterfaceLib::Globals*,
                                                               PPCVM::MachineState*)) {
  auto& globals = *globals_;
  auto& port = globals.grafPorts.GetCurrentPort();
  std::unique_ptr<Bitmap> surface;
  Bitmap* bitmap = nullptr;
  std::vector<CGRect> clips;
  if (impl) {
    bitmap = impl->bitmap.get();
    clips = impl->clips;
  } else {
    surface = std::make_unique<Bitmap>(globals,
        globals.allocator.ToIntPtr(&port) + offsetof(InterfaceLib::GrafPort, portBits), true);
    bitmap = surface.get();
    if (bitmap->raw)
      throw std::runtime_error("nested QuickDraw pattern XOR on a guest bitmap");
    clips = globals.grafPorts.CopyBitsClipRects(port, true);
    const uint32_t clip = port.IsColor() ? port.color.clipRgn.Get() : port.gray.clipRgn.Get();
    const uint32_t visible = port.IsColor() ? port.color.visRgn.Get() : port.gray.visRgn.Get();
    if (clip) intersect(clips, region_rects(&globals, clip, bitmap->context));
    if (visible) intersect(clips, region_rects(&globals, visible, bitmap->context));
  }
  CGContextRef context = bitmap->context;
  intersect(clips, {cg_rect(rect, context)});
  intersect(clips, {cg_rect(bitmap->bounds, context)});
  intersect(clips, {CGContextGetClipBoundingBox(context)});
  if (clips.empty()) return;
  if (CGBitmapContextGetBitsPerPixel(context) != 32)
    throw std::runtime_error("pattern XOR requires a 32-bit drawing context");
  CGContextFlush(context);
  auto* data = static_cast<uint8_t*>(CGBitmapContextGetData(context));
  if (!data) throw std::runtime_error("pattern XOR requires writable drawing pixels");
  const size_t width = CGBitmapContextGetWidth(context);
  const size_t height = CGBitmapContextGetHeight(context);
  const size_t stride = CGBitmapContextGetBytesPerRow(context);
  std::array<uint32_t, 256> colors{};
  std::vector<uint16_t> indices;
  const bool indexed = ClassixGetPictPalettePixels(context, colors, indices);
  const auto portColor = [&](bool foreground) {
    if (port.IsColor()) {
      const auto& c = foreground ? port.color.rgbFgColor : port.color.rgbBgColor;
      return (uint32_t(c.red.Get() >> 8) << 16) |
             (uint32_t(c.green.Get() >> 8) << 8) | uint32_t(c.blue.Get() >> 8);
    }
    return uint32_t(foreground ? port.gray.fgColor.Get() : port.gray.bkColor.Get()) & 0xffffff;
  };
  const auto nearest = [&](uint32_t value) {
    unsigned best = 256, distance = UINT32_MAX;
    const unsigned limit = bitmap->raw && bitmap->depth <= 8 ? 1u << bitmap->depth : 256;
    for (unsigned i = 0; i < limit; ++i) {
      if (bitmap->raw && bitmap->depth <= 8 && !bitmap->present[i]) continue;
      const uint32_t c = colors[i];
      const int r = int((value >> 16) & 255) - int((c >> 16) & 255);
      const int g = int((value >> 8) & 255) - int((c >> 8) & 255);
      const int b = int(value & 255) - int(c & 255);
      const unsigned d = r * r + g * g + b * b;
      if (d < distance) { best = i; distance = d; }
    }
    if (best == 256) throw std::runtime_error("pattern XOR has no palette colors");
    return best;
  };
  const uint32_t foreground = portColor(true), background = portColor(false);
  unsigned fgIndex = 0, bgIndex = 0;
  if (indexed && port.IsColor()) {
    const auto savedError = globals.quickdrawError;
    struct ErrorGuard {
      InterfaceLib::Globals& globals;
      decltype(globals.quickdrawError) error;
      ~ErrorGuard() { globals.quickdrawError = error; }
    } errorGuard{globals, savedError};
    PPCVM::MachineState colorState{};
    colorState.r3 = globals.allocator.ToIntPtr(&port.color.rgbFgColor);
    color_to_index(&globals, &colorState);
    fgIndex = colorState.r3;
    colorState.r3 = globals.allocator.ToIntPtr(&port.color.rgbBgColor);
    color_to_index(&globals, &colorState);
    bgIndex = colorState.r3;
    if (fgIndex >= 256 || bgIndex >= 256)
      throw std::runtime_error("pattern XOR color index is out of range");
  } else if (indexed) {
    fgIndex = nearest(foreground);
    bgIndex = nearest(background);
  }
  std::vector<ClassixIndexedChange> changes;
  CGRect dirty = CGRectNull;
  for (int y = std::max<int>(rect.top.Get(), bitmap->bounds.top.Get());
       y < std::min<int>(rect.bottom.Get(), bitmap->bounds.bottom.Get()); ++y) {
    for (int x = std::max<int>(rect.left.Get(), bitmap->bounds.left.Get());
         x < std::min<int>(rect.right.Get(), bitmap->bounds.right.Get()); ++x) {
      const CGPoint point = CGPointMake(x + 0.5, CGFloat(height) - y - 0.5);
      if (std::none_of(clips.begin(), clips.end(),
                       [&](CGRect clip) { return CGRectContainsPoint(clip, point); }))
        continue;
      const CGPoint device = CGContextConvertPointToDeviceSpace(context, point);
      const int px = static_cast<int>(std::floor(device.x));
      const int py = static_cast<int>(std::floor(device.y));
      if (px < 0 || py < 0 || size_t(px) >= width || size_t(py) >= height) continue;
      uint8_t* pixel = data + size_t(py) * stride + size_t(px) * 4;
      const bool bit = pattern.pat[static_cast<unsigned>(y) & 7] &
                       (0x80u >> (static_cast<unsigned>(x) & 7));
      uint32_t result;
      if (indexed) {
        unsigned index = indices[size_t(py) * width + size_t(px)];
        if (index >= 256 || colors[index] != rgb(pixel)) index = nearest(rgb(pixel));
        index ^= bit ? fgIndex : bgIndex;
        if (bitmap->raw && bitmap->depth <= 8)
          index &= (1u << bitmap->depth) - 1;
        result = colors[index];
        changes.push_back({size_t(px), size_t(py), static_cast<uint8_t>(index)});
      } else {
        result = rgb(pixel) ^ ((bit ? foreground : background) ^ 0xffffff);
      }
      pixel[1] = result >> 16;
      pixel[2] = result >> 8;
      pixel[3] = result;
      dirty = CGRectUnion(dirty, CGRectMake(x, CGFloat(height) - y - 1, 1, 1));
    }
  }
  if (indexed) ClassixSetPictPalettePixels(context, changes);
  if (!bitmap->raw && !CGRectIsNull(dirty) && !globals.grafPorts.UpdateRegion(port, dirty))
    globals.ipc().PerformAction<void>(IPCMessage::SetDirtyRect, bitmap->key,
        globals.grafPorts.SurfaceRect(port, dirty));
}

void classix_copy_bits(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  copy_bits(globals, state);
}

void classix_copy_mask(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const auto maskRect = read<InterfaceLib::Rect>(globals->allocator, state->r7);
  Bitmap mask(*globals, state->r4, false, &maskRect);
  PPCVM::MachineState copy = *state;
  copy.r4 = state->r5;
  copy.r5 = state->r6;
  copy.r6 = state->r8;
  copy.r7 = 0;
  copy.r8 = 0;
  copy_bits(globals, &copy, &mask, &maskRect);
}
