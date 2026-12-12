#include "kernel/classix_screen_pixels.h"

#include "InterfaceLib.h"
#include "Prototypes.h"
#include "kernel/classix_indexed_screen.h"
#include "kernel/classix_pict.h"

#include <CoreGraphics/CoreGraphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <vector>

struct ClassixScreenPixelsChange {
  ClassixIndexedScreen screen;
  std::array<uint32_t, 256> colors{};
  uint32_t base = 0;
  int width = 0, height = 0;
  bool direct = false;
  bool active = false;
};

namespace {
using InterfaceLib::Globals;
using Response = std::tuple<uint32_t, InterfaceLib::Point, InterfaceLib::Rect>;
using State = ClassixScreenPixelsChange;

std::mutex statesMutex;
std::unordered_map<Globals*, State> states;
thread_local bool publishing = false;

uint32_t read_handle(Common::Allocator& allocator, uint32_t address) {
  if (!allocator.IsGuestMemoryAccessible(address, sizeof(Common::UInt32)))
    throw std::runtime_error("invalid screen pixel handle");
  return allocator.ToPointer<Common::UInt32>(address)->Get();
}

uint32_t main_pixmap(Globals* globals) {
  PPCVM::MachineState state{};
  InterfaceLib_GetMainDevice(globals, &state);
  auto& allocator = globals->allocator;
  const uint32_t device = read_handle(allocator, state.r3);
  if (!allocator.IsGuestMemoryAccessible(device, 26))
    throw std::runtime_error("invalid screen graphics device");
  return read_handle(allocator, allocator.ToPointer<Common::UInt32>(device + 22)->Get());
}

std::array<uint32_t, 256> screen_colors(Globals* globals, uint32_t pixmap) {
  auto& allocator = globals->allocator;
  if (!allocator.IsGuestMemoryAccessible(pixmap, sizeof(InterfaceLib::PixMap)))
    throw std::runtime_error("invalid screen pixel map");
  const auto* map = allocator.ToPointer<InterfaceLib::PixMap>(pixmap);
  const uint32_t tableAddress = read_handle(allocator, map->pmTable.Get());
  if (!allocator.IsGuestMemoryAccessible(
          tableAddress, sizeof(InterfaceLib::ColorTable) + 256 * sizeof(InterfaceLib::ColorSpec)))
    throw std::runtime_error("invalid screen color table");
  const auto* table = allocator.ToPointer<InterfaceLib::ColorTable>(tableAddress);
  if (table->count.Get() != 255)
    throw std::runtime_error("indexed screen requires 256 colors");
  std::array<uint32_t, 256> colors{};
  for (size_t i = 0; i < colors.size(); ++i) {
    const auto& rgb = table->table[i].rgb;
    colors[i] = (static_cast<uint32_t>(rgb.red.Get() >> 8) << 16) |
                (static_cast<uint32_t>(rgb.green.Get() >> 8) << 8) | (rgb.blue.Get() >> 8);
  }
  return colors;
}

void palette_colors(Globals* globals, InterfaceLib::UGrafPort* port,
                    std::array<uint32_t, 256>& colors) {
  const auto* palette = globals->grafPorts.PaletteOfGrafPort(*port);
  if (!palette) return;
  const int count = palette->pmEntries.Get();
  if (count < 0 || count > 256)
    throw std::runtime_error("invalid window palette");
  for (int i = 0; i < count; ++i) {
    const auto& color = palette->pmInfo[i].ciRGB;
    colors[i] = (static_cast<uint32_t>(color.red.Get() >> 8) << 16) |
                (static_cast<uint32_t>(color.green.Get() >> 8) << 8) |
                (color.blue.Get() >> 8);
  }
}

bool surface_ok(CGContextRef context) {
  const CGBitmapInfo info = CGBitmapContextGetBitmapInfo(context);
  const CGBitmapInfo order = info & kCGBitmapByteOrderMask;
  return CGBitmapContextGetData(context) && CGBitmapContextGetBitsPerPixel(context) == 32 &&
         (info & kCGBitmapAlphaInfoMask) == kCGImageAlphaNoneSkipFirst &&
         (order == kCGBitmapByteOrderDefault || order == kCGBitmapByteOrder32Big);
}

std::vector<ClassixIndexedWindow> windows(Globals* globals, uint32_t pixmap) {
  if (!globals->uiChannel)
    throw std::runtime_error("screen pixels require an initialized window server");
  const auto fallback = screen_colors(globals, pixmap);
  std::vector<ClassixIndexedWindow> result;
  for (uint32_t i = 0; ; ++i) {
    if (i > globals->windowRegionAllocations.size())
      throw std::runtime_error("screen pixel window order is inconsistent");
    const auto item = globals->ipc().PerformComplexAction<Response>(
        InterfaceLib::IPCMessage::GetOrderedWindow, i);
    const uint32_t key = std::get<0>(item);
    if (!key) break;
    const auto& origin = std::get<1>(item);
    const auto& frame = std::get<2>(item);
    ClassixIndexedWindow window{};
    window.key = key;
    window.frame = {frame.left.Get(), frame.top.Get(), frame.right.Get(), frame.bottom.Get()};
    window.colors = fallback;
    if (globals->windowRegionAllocations.count(key)) {
      auto* port = globals->allocator.ToPointer<InterfaceLib::UGrafPort>(key);
      CGContextRef context = globals->grafPorts.ContextOfGrafPort(*port);
      if (context) {
        CGContextFlush(context);
        window.pixels = static_cast<uint8_t*>(CGBitmapContextGetData(context));
        window.width = CGBitmapContextGetWidth(context);
        window.height = CGBitmapContextGetHeight(context);
        window.stride = CGBitmapContextGetBytesPerRow(context);
        const int left = origin.h.Get(), top = origin.v.Get();
        if (!surface_ok(context) ||
            window.width > static_cast<size_t>(int64_t{std::numeric_limits<int>::max()} - left) ||
            window.height > static_cast<size_t>(int64_t{std::numeric_limits<int>::max()} - top))
          throw std::runtime_error("unsupported window surface for indexed screen pixels");
        window.content = {left, top,
            static_cast<int>(int64_t{left} + static_cast<int64_t>(window.width)),
            static_cast<int>(int64_t{top} + static_cast<int64_t>(window.height))};
        if (!ClassixGetPictPalettePixels(context, window.colors, window.indices))
          palette_colors(globals, port, window.colors);
      }
    }
    result.push_back(std::move(window));
  }
  return result;
}

struct Screen {
  uint32_t base;
  int width, height;
};

bool screen_layout(Globals* globals, uint32_t pixmap, Screen& screen) {
  auto& allocator = globals->allocator;
  if (!allocator.IsGuestMemoryAccessible(pixmap, sizeof(InterfaceLib::PixMap)))
    return false;
  const auto* map = allocator.ToPointer<InterfaceLib::PixMap>(pixmap);
  screen.base = map->baseAddr.Get();
  screen.width = map->bounds.right.Get() - map->bounds.left.Get();
  screen.height = map->bounds.bottom.Get() - map->bounds.top.Get();
  return map->bounds.left.Get() == 0 && map->bounds.top.Get() == 0 &&
         map->pixelSize.Get() == 8 && screen.width > 0 && screen.width <= 0x1fff &&
         screen.height > 0 &&
         (static_cast<uint16_t>(map->rowBytes.Get()) & 0x3fff) == screen.width &&
         allocator.IsGuestMemoryAccessible(
             screen.base, static_cast<size_t>(screen.width) * screen.height);
}

// Runs as QuickDraw reports drawing into a window (SetDirtyRect), before the
// guest can write the screen again. `rect` is in the window surface's
// CoreGraphics coordinates (origin at the bottom), or null for all of it.
void drawn(void* context, uint32_t key, const double* rect) {
  if (publishing) return;
  auto* globals = static_cast<Globals*>(context);
  std::lock_guard<std::mutex> lock(statesMutex);
  const auto found = states.find(globals);
  if (found == states.end()) return;
  State& state = found->second;
  if (!state.active || !state.direct || !globals->windowRegionAllocations.count(key)) return;
  auto& allocator = globals->allocator;
  if (!allocator.IsGuestMemoryAccessible(key, sizeof(InterfaceLib::UGrafPort))) return;
  auto* port = allocator.ToPointer<InterfaceLib::UGrafPort>(key);
  CGContextRef surface = globals->grafPorts.ContextOfGrafPort(*port);
  if (!surface || !surface_ok(surface)) return;
  CGContextFlush(surface);
  ClassixIndexedWindow window{};
  window.key = key;
  window.pixels = static_cast<uint8_t*>(CGBitmapContextGetData(surface));
  window.width = CGBitmapContextGetWidth(surface);
  window.height = CGBitmapContextGetHeight(surface);
  window.stride = CGBitmapContextGetBytesPerRow(surface);
  ClassixIndexedRect bounds{0, 0, static_cast<int>(window.width),
                            static_cast<int>(window.height)};
  if (rect) {
    const double height = static_cast<double>(window.height);
    const double left = std::floor(rect[0]), right = std::ceil(rect[0] + rect[2]);
    const double top = std::floor(height - (rect[1] + rect[3]));
    const double bottom = std::ceil(height - rect[1]);
    if (!(right > left && bottom > top)) return;
    bounds = {static_cast<int>(std::clamp(left, 0.0, double(window.width))),
              static_cast<int>(std::clamp(top, 0.0, height)),
              static_cast<int>(std::clamp(right, 0.0, double(window.width))),
              static_cast<int>(std::clamp(bottom, 0.0, height))};
    if (bounds.right <= bounds.left || bounds.bottom <= bounds.top) return;
  }
  const uint32_t pixmap = main_pixmap(globals);
  window.colors = screen_colors(globals, pixmap);
  std::vector<uint16_t> hints;
  const bool hinted = ClassixGetPictPaletteRect(surface, window.colors, hints, bounds.left,
                                                bounds.top, bounds.right, bounds.bottom);
  if (!hinted) palette_colors(globals, port, window.colors);
  state.screen.pull(allocator.ToPointer<uint8_t>(state.base), window, bounds,
                    hinted ? hints.data() : nullptr);
}

void track(Globals* globals, State& state, const Screen& screen) {
  state.screen.reset(screen.width, screen.height,
                     globals->allocator.ToPointer<uint8_t>(screen.base));
  state.base = screen.base;
  state.width = screen.width;
  state.height = screen.height;
  state.direct = false;
  state.active = true;
}

// Pushes the guest's direct screen writes to the windows below them and pulls
// QuickDraw's window drawing back into the screen buffer. Without a forced
// sync this runs only once the guest has written the screen (or, after that,
// changed its palette), so programs that never touch screen memory pay only
// for the comparison.
void publish(Globals* globals, State& state, bool force) {
  if (!state.active || !globals->uiChannel) return;
  publishing = true;
  struct Done { ~Done() { publishing = false; } } done;
  globals->uiChannel->dirtyContext = globals;
  globals->uiChannel->dirtyObserver = drawn;
  const uint32_t pixmap = main_pixmap(globals);
  Screen screen{};
  if (!screen_layout(globals, pixmap, screen)) {
    state.active = false;
    return;
  }
  if (screen.base != state.base || screen.width != state.width ||
      screen.height != state.height)
    track(globals, state, screen);
  auto& allocator = globals->allocator;
  auto* pixels = allocator.ToPointer<uint8_t>(state.base);
  const auto colors = screen_colors(globals, pixmap);
  const bool written = state.screen.changed(pixels);
  if (written) state.direct = true;
  const bool recolored = state.direct && colors != state.colors;
  state.colors = colors;
  if (!force && !written && !recolored) return;
  const auto current = windows(globals, pixmap);
  const auto changes = state.screen.sync(pixels, current);
  for (size_t i = 0; i < changes.size(); ++i) {
    if (changes[i].empty()) continue;
    auto* port = allocator.ToPointer<InterfaceLib::UGrafPort>(current[i].key);
    CGContextRef context = globals->grafPorts.ContextOfGrafPort(*port);
    ClassixSetPictPalettePixels(context, changes[i]);
    size_t left = current[i].width, top = current[i].height, right = 0, bottom = 0;
    for (const auto& change : changes[i]) {
      left = std::min(left, change.x);
      top = std::min(top, change.y);
      right = std::max(right, change.x + 1);
      bottom = std::max(bottom, change.y + 1);
    }
    const CGRect dirty = CGRectMake(left, current[i].height - bottom,
                                    right - left, bottom - top);
    CGContextFlush(context);
    globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetDirtyRect,
                                       current[i].key, dirty);
  }
}
}

void ClassixScreenPixelsChangeDeleter::operator()(ClassixScreenPixelsChange* change) const {
  delete change;
}

ClassixPreparedScreenPixels classix_prepare_screen_pixels_change(
    Globals* globals, uint32_t base, int width, int height) {
  if (width <= 0 || height <= 0 || !globals->allocator.IsGuestMemoryAccessible(
          base, static_cast<size_t>(width) * static_cast<size_t>(height)))
    throw std::invalid_argument("invalid replacement indexed screen pixels");
  ClassixPreparedScreenPixels replacement(new State);
  replacement->screen.reset(width, height, globals->allocator.ToPointer<uint8_t>(base));
  replacement->base = base;
  replacement->width = width;
  replacement->height = height;
  replacement->active = true;
  std::lock_guard<std::mutex> lock(statesMutex);
  const auto found = states.find(globals);
  if (found == states.end() || !found->second.active)
    throw std::runtime_error("indexed screen pixels are not initialized");
  replacement->colors = found->second.colors;
  replacement->direct = found->second.direct;
  return replacement;
}

void classix_commit_screen_pixels_change(Globals* globals, ClassixPreparedScreenPixels change) {
  std::lock_guard<std::mutex> lock(statesMutex);
  auto found = states.find(globals);
  if (found == states.end() || !change)
    throw std::logic_error("indexed screen replacement was not prepared");
  found->second = std::move(*change);
}

void classix_track_screen_pixels(Globals* globals, uint32_t pixMapAddress) {
  Screen screen{};
  if (!screen_layout(globals, pixMapAddress, screen)) return;
  std::lock_guard<std::mutex> lock(statesMutex);
  State& state = states[globals];
  if (!state.active) track(globals, state, screen);
}

bool classix_prepare_window_pixels(Globals* globals, uint32_t pixMapAddress,
                                   uint32_t& baseAddress) {
  bool supported = false;
  for (const auto& entry : globals->windowRegionAllocations) {
    auto* port = globals->allocator.ToPointer<InterfaceLib::UGrafPort>(entry.first);
    if (globals->grafPorts.IsSupportPixMap(*port, pixMapAddress)) {
      supported = true;
      break;
    }
  }
  if (!supported)
    return false;
  if (!globals->uiChannel)
    throw std::runtime_error("screen pixels require an initialized window server");
  std::lock_guard<std::mutex> lock(statesMutex);
  State& state = states[globals];
  const uint32_t screenAddress = main_pixmap(globals);
  Screen screen{};
  if (!screen_layout(globals, screenAddress, screen))
    throw std::runtime_error("unsupported indexed screen layout");
  if (!state.active || screen.base != state.base || screen.width != state.width ||
      screen.height != state.height)
    track(globals, state, screen);
  publish(globals, state, true);
  auto& allocator = globals->allocator;
  auto* screenMap = allocator.ToPointer<InterfaceLib::PixMap>(screenAddress);
  auto* map = allocator.ToPointer<InterfaceLib::PixMap>(pixMapAddress);
  map->baseAddr = state.base;
  map->rowBytes = screenMap->rowBytes;
  map->pixelSize = 8;
  map->pixelType = 0;
  map->cmpCount = 1;
  map->cmpSize = 8;
  baseAddress = state.base;
  return true;
}

void classix_publish_window_pixels(Globals* globals) {
  std::lock_guard<std::mutex> lock(statesMutex);
  const auto found = states.find(globals);
  if (found != states.end()) publish(globals, found->second, false);
}

void classix_release_window_pixels(Globals* globals) {
  std::lock_guard<std::mutex> lock(statesMutex);
  if (globals->uiChannel && globals->uiChannel->dirtyContext == globals)
    globals->uiChannel->dirtyObserver = nullptr;
  states.erase(globals);
}
