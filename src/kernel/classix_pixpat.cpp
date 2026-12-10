#include "InterfaceLib.h"
#include "kernel/classix_pixpat.h"

#include <CoreGraphics/CoreGraphics.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

extern "C" void InterfaceLib_GetResource(InterfaceLib::Globals*, PPCVM::MachineState*);

namespace {
using InterfaceLib::Globals;
using InterfaceLib::PixMap;
using InterfaceLib::UGrafPort;

struct __attribute__((packed)) PixPat {
  Common::SInt16 type;
  Common::UInt32 map, data, expandedData;
  Common::SInt16 expandedValid;
  Common::UInt32 expandedMap;
  InterfaceLib::Pattern mono;
};
static_assert(sizeof(PixPat) == 28);
static_assert(sizeof(PixMap) == 50);

void require(Common::Allocator& a, uint32_t address, size_t size) {
  const auto details = a.GetDetails(address);
  if (!address || !details || size > uint64_t{UINT32_MAX} + 1 - address)
    throw std::invalid_argument("invalid PixPat guest address");
  const size_t offset = a.GetAllocationOffset(address);
  if (offset > details->Size() || size > details->Size() - offset ||
      !a.IsGuestMemoryAccessible(address, size))
    throw std::invalid_argument("incomplete PixPat guest memory");
}

uint32_t dereference(Common::Allocator& a, uint32_t handle, size_t size) {
  require(a, handle, 4);
  const uint32_t address = a.ToPointer<Common::UInt32>(handle)->Get();
  require(a, address, size);
  return address;
}

struct Allocations {
  Common::Allocator& a;
  std::vector<uint32_t> handles;
  bool committed = false;
  ~Allocations() {
    if (!committed)
      for (uint32_t handle : handles) a.Deallocate(a.ToPointer<void>(handle));
  }
  uint32_t create(const char* label, const uint8_t* bytes, size_t size) {
    auto* storage = a.Allocate(label, size + 4);
    const uint32_t address = a.ToIntPtr(storage);
    try { handles.push_back(address); }
    catch (...) { a.Deallocate(storage); throw; }
    reinterpret_cast<Common::UInt32*>(storage)->Set(address + 4);
    if (size) std::memcpy(storage + 4, bytes, size);
    return address;
  }
};

PixPat& pattern(Common::Allocator& a, uint32_t handle) {
  return *a.ToPointer<PixPat>(dereference(a, handle, sizeof(PixPat)));
}

void dispose_handle(Common::Allocator& a, uint32_t handle) {
  if (!handle) return;
  require(a, handle, 4);
  if (a.GetAllocationOffset(handle) != 0 ||
      a.ToPointer<Common::UInt32>(handle)->Get() != handle + 4)
    throw std::invalid_argument("DisposePixPat requires owned handles");
  a.Deallocate(a.ToPointer<void>(handle));
}

struct Tile {
  size_t width = 8, height = 8;
  std::vector<uint8_t> rgb;
};

std::array<uint8_t, 3> color(UGrafPort& port, bool foreground) {
  if (port.IsColor()) {
    const auto& c = foreground ? port.color.rgbFgColor : port.color.rgbBgColor;
    return {uint8_t(c.red.Get() >> 8), uint8_t(c.green.Get() >> 8),
            uint8_t(c.blue.Get() >> 8)};
  }
  const uint32_t c = foreground ? port.gray.fgColor.Get() : port.gray.bkColor.Get();
  return {uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
}

std::array<uint16_t, 3> color16(UGrafPort& port, bool foreground) {
  if (port.IsColor()) {
    const auto& c = foreground ? port.color.rgbFgColor : port.color.rgbBgColor;
    return {c.red.Get(), c.green.Get(), c.blue.Get()};
  }
  const auto c = color(port, foreground);
  return {uint16_t(c[0] * 257u), uint16_t(c[1] * 257u), uint16_t(c[2] * 257u)};
}

Tile make_tile(Globals* globals, uint32_t handle, UGrafPort& port) {
  auto& a = globals->allocator;
  const PixPat& pat = pattern(a, handle);
  Tile tile;
  const auto fg = color(port, true), bg = color(port, false);
  if (!port.IsColor() || pat.type.Get() == 0) {
    tile.rgb.resize(8 * 8 * 3);
    for (size_t y = 0; y < 8; ++y)
      for (size_t x = 0; x < 8; ++x) {
        const auto& c = (pat.mono.pat[y] & (0x80 >> x)) ? fg : bg;
        std::copy(c.begin(), c.end(), tile.rgb.begin() + (y * 8 + x) * 3);
      }
    return tile;
  }
  if (pat.type.Get() != 1)
    throw std::invalid_argument("unsupported PixPat type");
  const auto& map = *a.ToPointer<PixMap>(dereference(a, pat.map.Get(), sizeof(PixMap)));
  const int width = map.bounds.right.Get() - map.bounds.left.Get();
  const int height = map.bounds.bottom.Get() - map.bounds.top.Get();
  const unsigned depth = map.pixelSize.Get();
  const unsigned stride = uint16_t(map.rowBytes.Get()) & 0x3fff;
  if (width <= 0 || height <= 0 || (width & (width - 1)) ||
      (height & (height - 1)) || (depth != 1 && depth != 2 && depth != 4 &&
      depth != 8 && depth != 16 && depth != 32) ||
      stride < (size_t(width) * depth + 7) / 8 ||
      map.packType.Get() < 0 || map.packType.Get() > 1 ||
      map.pixelType.Get() != (depth <= 8 ? 0 : 16) ||
      map.cmpCount.Get() != (depth <= 8 ? 1 : 3) ||
      map.cmpSize.Get() != (depth <= 8 ? depth : depth == 16 ? 5 : 8))
    throw std::invalid_argument("unsupported PixPat pixel format");
  const size_t pixelSize = size_t(stride) * height;
  const uint32_t data = dereference(a, pat.data.Get(), pixelSize);
  const uint8_t* pixels = a.ToPointer<uint8_t>(data);
  tile.width = width;
  tile.height = height;
  tile.rgb.resize(size_t(width) * height * 3);
  std::array<std::array<uint8_t, 3>, 256> colors{};
  std::array<bool, 256> present{};
  std::array<bool, 256> resolved{};
  if (depth <= 8) {
    if (map.pmTable.Get()) {
      const uint32_t address = dereference(a, map.pmTable.Get(), 8);
      const auto* table = a.ToPointer<InterfaceLib::ColorTable>(address);
      const int count = table->count.Get() + 1;
      if (count <= 0 || count > (1 << depth))
        throw std::invalid_argument("invalid PixPat color table");
      require(a, address, 8 + size_t(count) * sizeof(InterfaceLib::ColorSpec));
      const auto* specs = reinterpret_cast<const InterfaceLib::ColorSpec*>(
          a.ToPointer<const uint8_t>(address) + 8);
      for (int i = 0; i < count; ++i) {
        const unsigned index = uint16_t(table->flags.Get()) & 0x8000
            ? i : uint16_t(specs[i].value.Get());
        if (index >= (1u << depth) || present[index])
          throw std::invalid_argument("invalid PixPat palette index");
        present[index] = true;
        resolved[index] = true;
        colors[index] = {uint8_t(specs[i].rgb.red.Get() >> 8),
                         uint8_t(specs[i].rgb.green.Get() >> 8),
                         uint8_t(specs[i].rgb.blue.Get() >> 8)};
      }
    }
    unsigned missing = 0;
    for (unsigned i = 0; i < (1u << depth); ++i) missing += !present[i];
    const auto fg16 = color16(port, true), bg16 = color16(port, false);
    unsigned rank = 0;
    for (unsigned i = 0; i < (1u << depth); ++i) if (!present[i]) {
      // Inside Macintosh, Imaging With QuickDraw, PixPat: missing entries span
      // background through foreground. It does not specify singleton or rounding rules.
      resolved[i] = true;
      for (unsigned c = 0; c < 3; ++c) {
        if (missing == 1) {
          colors[i][c] = bg16[c] >> 8;
          if ((bg16[c] >> 8) != (fg16[c] >> 8)) resolved[i] = false;
        } else {
          const unsigned divisor = missing - 1;
          const unsigned value = unsigned(bg16[c]) * (divisor - rank) +
              unsigned(fg16[c]) * rank;
          const unsigned lower = value / divisor;
          const unsigned upper = (value + divisor - 1) / divisor;
          colors[i][c] = lower >> 8;
          if ((lower >> 8) != (upper >> 8)) resolved[i] = false;
        }
      }
      ++rank;
    }
  }
  for (int y = 0; y < height; ++y) {
    const uint8_t* row = pixels + size_t(y) * stride;
    for (int x = 0; x < width; ++x) {
      auto* out = tile.rgb.data() + (size_t(y) * width + x) * 3;
      if (depth <= 8) {
        const unsigned index = (row[size_t(x) * depth / 8] >>
            (8 - depth - (size_t(x) * depth % 8))) & ((1u << depth) - 1);
        if (!resolved[index])
          throw std::invalid_argument("PixPat missing palette color has unspecified rounding or endpoint");
        std::copy(colors[index].begin(), colors[index].end(), out);
      } else if (depth == 16) {
        const unsigned v = (unsigned(row[x * 2]) << 8) | row[x * 2 + 1];
        const auto expand = [](unsigned n) { return uint8_t((n << 3) | (n >> 2)); };
        out[0] = expand((v >> 10) & 31); out[1] = expand((v >> 5) & 31);
        out[2] = expand(v & 31);
      } else {
        std::copy(row + x * 4 + 1, row + x * 4 + 4, out);
      }
    }
  }
  return tile;
}

struct PatternImage { CGImageRef image; size_t width, height; };
void draw_tile(void* info, CGContextRef context) {
  auto* tile = static_cast<PatternImage*>(info);
  CGContextDrawImage(context, CGRectMake(0, 0, tile->width, tile->height), tile->image);
}
void release_tile(void* info) {
  auto* tile = static_cast<PatternImage*>(info);
  CGImageRelease(tile->image);
  delete tile;
}
}

void classix_get_pixpat(Globals* globals, PPCVM::MachineState* state) {
  const uint16_t id = state->r3;
  PPCVM::MachineState get = *state;
  get.r3 = 0x70706174;
  get.r4 = id;
  InterfaceLib_GetResource(globals, &get);
  if (!get.r3) { state->r3 = 0; return; }
  auto* resource = globals->resources().GetRawResource(Common::FourCharCode("ppat"), id);
  if (!resource) throw std::runtime_error("GetPixPat lost its resource");
  const auto decoded = classix_decode_pixpat_resource(resource->begin(),
      static_cast<size_t>(resource->end() - resource->begin()));
  Allocations allocations{globals->allocator};
  const uint32_t parent = allocations.create("PixPat", decoded.pattern.data(), decoded.pattern.size());
  PixPat& pat = pattern(globals->allocator, parent);
  pat.map = 0; pat.data = 0; pat.expandedData = 0; pat.expandedMap = 0;
  pat.expandedValid = -1;
  if (!decoded.map.empty()) {
    const uint32_t map = allocations.create("PixPat PixMap", decoded.map.data(), decoded.map.size());
    const uint32_t data = allocations.create("PixPat pixels", decoded.pixels.data(), decoded.pixels.size());
    auto& pm = *globals->allocator.ToPointer<PixMap>(dereference(globals->allocator, map, sizeof(PixMap)));
    pm.baseAddr = 0;
    pm.pmExt = 0;
    pm.pmTable = decoded.table.empty() ? 0 :
        allocations.create("PixPat color table", decoded.table.data(), decoded.table.size());
    pat.map = map;
    pat.data = data;
  }
  allocations.committed = true;
  state->r3 = parent;
}

void classix_dispose_pixpat(Globals* globals, PPCVM::MachineState* state) {
  if (!state->r3) return;
  auto& a = globals->allocator;
  PixPat& pat = pattern(a, state->r3);
  const uint32_t map = pat.map.Get(), data = pat.data.Get();
  const uint32_t expanded = pat.expandedData.Get(), expandedMap = pat.expandedMap.Get();
  uint32_t table = 0;
  if (map) table = a.ToPointer<PixMap>(dereference(a, map, sizeof(PixMap)))->pmTable.Get();
  for (const uint32_t handle : {table, map, data, expanded, expandedMap, state->r3})
    if (handle) {
      require(a, handle, 4);
      if (a.GetAllocationOffset(handle) != 0 ||
          a.ToPointer<Common::UInt32>(handle)->Get() != handle + 4)
        throw std::invalid_argument("DisposePixPat requires owned handles");
    }
  const std::array<uint32_t, 6> handles{table, map, data, expanded, expandedMap, state->r3};
  for (size_t i = 0; i < handles.size(); ++i)
    for (size_t j = i + 1; j < handles.size(); ++j)
      if (handles[i] && handles[i] == handles[j])
        throw std::invalid_argument("DisposePixPat received aliased handles");
  for (auto* patterns : {&globals->pixPatPens, &globals->pixPatBackgrounds})
    for (auto it = patterns->begin(); it != patterns->end();) {
      if (it->second != state->r3) { ++it; continue; }
      if (patterns == &globals->pixPatPens)
        globals->penPatterns.erase(it->first);
      if (!a.GetDetails(it->first)) { it = patterns->erase(it); continue; }
      auto& port = *a.ToPointer<UGrafPort>(it->first);
      if (port.IsColor()) {
        if (patterns == &globals->pixPatPens) port.color.pnPixPat = 0;
        else port.color.bkPixPat = 0;
      }
      it = patterns->erase(it);
    }
  for (const uint32_t handle : {table, map, data, expanded, expandedMap, state->r3})
    dispose_handle(a, handle);
}

void classix_pen_pixpat(Globals* globals, PPCVM::MachineState* state) {
  auto& port = globals->grafPorts.GetCurrentPort();
  auto& pat = pattern(globals->allocator, state->r3);
  const uint32_t key = globals->allocator.ToIntPtr(&port);
  globals->penPatterns[key] = pat.mono;
  if (port.IsColor()) {
    port.color.pnPixPat = state->r3;
    globals->pixPatPens[key] = state->r3;
  }
  else port.gray.pnPat = pat.mono;
}

void classix_back_pixpat(Globals* globals, PPCVM::MachineState* state) {
  auto& port = globals->grafPorts.GetCurrentPort();
  auto& pat = pattern(globals->allocator, state->r3);
  if (port.IsColor()) {
    port.color.bkPixPat = state->r3;
    globals->pixPatBackgrounds[globals->allocator.ToIntPtr(&port)] = state->r3;
  }
  else port.gray.bkPat = pat.mono;
}

bool classix_paint_pixpat_rect(Globals* globals, uint32_t rectAddress, uint32_t handle) {
  auto& a = globals->allocator;
  require(a, rectAddress, sizeof(InterfaceLib::Rect));
  const auto& rect = *a.ToPointer<InterfaceLib::Rect>(rectAddress);
  if (rect.right.Get() <= rect.left.Get() || rect.bottom.Get() <= rect.top.Get())
    return true;
  UGrafPort& port = globals->grafPorts.GetCurrentPort();
  CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
  if (!context) throw std::invalid_argument("PixPat requires a bitmap port");
  const Tile tile = make_tile(globals, handle, port);
  CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
  if (!rgb) throw std::runtime_error("cannot create PixPat color space");
  CGContextRef bitmap = CGBitmapContextCreate(nullptr, tile.width, tile.height, 8, 0,
      rgb, kCGImageAlphaNoneSkipLast);
  CGColorSpaceRelease(rgb);
  if (!bitmap) throw std::runtime_error("cannot create PixPat tile");
  for (size_t y = 0; y < tile.height; ++y)
    for (size_t x = 0; x < tile.width; ++x) {
      const uint8_t* c = &tile.rgb[(y * tile.width + x) * 3];
      CGContextSetRGBFillColor(bitmap, c[0] / 255.0, c[1] / 255.0, c[2] / 255.0, 1);
      CGContextFillRect(bitmap, CGRectMake(x, tile.height - 1 - y, 1, 1));
    }
  CGImageRef image = CGBitmapContextCreateImage(bitmap);
  CGContextRelease(bitmap);
  if (!image) throw std::runtime_error("cannot create PixPat tile image");
  PatternImage* tileInfo;
  try { tileInfo = new PatternImage{image, tile.width, tile.height}; }
  catch (...) { CGImageRelease(image); throw; }
  CGPatternCallbacks callbacks = {0, draw_tile, release_tile};
  CGPatternRef cgpattern = CGPatternCreate(tileInfo, CGRectMake(0, 0, tile.width, tile.height),
      CGAffineTransformMake(1, 0, 0, -1, 0, tile.height), tile.width, tile.height,
      kCGPatternTilingNoDistortion, true, &callbacks);
  if (!cgpattern) { release_tile(tileInfo); throw std::runtime_error("cannot create PixPat pattern"); }
  CGColorSpaceRef space = CGColorSpaceCreatePattern(nullptr);
  if (!space) { CGPatternRelease(cgpattern); throw std::runtime_error("cannot create PixPat pattern space"); }
  const CGRect destination = CGRectMake(rect.left.Get(),
      CGFloat(CGBitmapContextGetHeight(context)) - rect.bottom.Get(),
      rect.right.Get() - rect.left.Get(), rect.bottom.Get() - rect.top.Get());
  const CGFloat alpha = 1;
  CGContextSaveGState(context);
  CGContextSetFillColorSpace(context, space);
  CGContextSetFillPattern(context, cgpattern, &alpha);
  CGContextFillRect(context, destination);
  CGContextRestoreGState(context);
  CGColorSpaceRelease(space);
  CGPatternRelease(cgpattern);
  const uint32_t key = a.ToIntPtr(&port);
  if (!globals->grafPorts.UpdateRegion(port, destination))
    globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetDirtyRect, key,
        globals->grafPorts.SurfaceRect(port, destination));
  return true;
}

void classix_fill_c_rect(Globals* globals, PPCVM::MachineState* state) {
  classix_paint_pixpat_rect(globals, state->r3, state->r4);
}

void classix_require_pixpat_shape_support(Globals* globals, bool pen) {
  const uint32_t port = globals->allocator.ToIntPtr(&globals->grafPorts.GetCurrentPort());
  const auto& patterns = pen ? globals->pixPatPens : globals->pixPatBackgrounds;
  if (patterns.count(port))
    throw std::invalid_argument("PixPat is unsupported for this drawing operation");
}
