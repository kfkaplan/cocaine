#include "kernel/classix_display.h"

#include "ClassixDesktop.h"
#include "SymbolType.h"
#include "kernel/classix_screen_pixels.h"
#include "kernel/classix_toolbox_internal.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using namespace classix_tb;
constexpr uint32_t kEightBitMode = 0x83;
constexpr int16_t kDMGenErr = -6220;
constexpr uint32_t mode_id(unsigned width, unsigned height) {
  return (width << 16) | height;
}
constexpr std::array kDisplayModes{
    mode_id(320, 200), mode_id(320, 240), mode_id(512, 384),
    mode_id(640, 480), mode_id(800, 600), mode_id(1024, 768),
    mode_id(1152, 870), mode_id(1280, 720), mode_id(1280, 1024),
    mode_id(1600, 1200)};

uint32_t original_mode(Globals* globals) {
  if (!globals->displayOriginalMode) {
    const CGRect bounds = classix_desktop_bounds();
    globals->displayOriginalMode = mode_id(static_cast<unsigned>(bounds.size.width),
                                           static_cast<unsigned>(bounds.size.height));
  }
  return globals->displayOriginalMode;
}

struct GuestPixels {
  Globals* globals;
  uint8_t* data;
  ~GuestPixels() { if (data) globals->allocator.Deallocate(data); }
};

struct RegionChange {
  InterfaceLib::MacRegion* region;
  InterfaceLib::Rect bounds;
};

void prepare_visible_region(Globals* globals, InterfaceLib::UGrafPort& port,
                            int width, int height, std::vector<RegionChange>& changes) {
  const bool color = port.IsColor();
  const auto oldBounds = color ? port.color.portRect : port.gray.portRect;
  const uint32_t handle = color ? port.color.visRgn.Get() : port.gray.visRgn.Get();
  if (!handle) return;
  const uint32_t address = deref(globals, handle);
  if (!valid(globals, address, sizeof(InterfaceLib::MacRegion)))
    throw std::invalid_argument("invalid screen port visible region");
  auto* region = globals->allocator.ToPointer<InterfaceLib::MacRegion>(address);
  if (region->rgnSize.Get() != sizeof(*region) ||
      std::memcmp(&region->rgnBBox, &oldBounds, sizeof(oldBounds)) != 0)
    return;
  const int right = oldBounds.left.Get() + width;
  const int bottom = oldBounds.top.Get() + height;
  if (right > INT16_MAX || bottom > INT16_MAX)
    throw std::invalid_argument("screen port visible region overflows");
  auto bounds = oldBounds;
  bounds.right = static_cast<int16_t>(right);
  bounds.bottom = static_cast<int16_t>(bottom);
  changes.push_back({region, bounds});
}

struct Publication {
  Globals* globals;
  uint32_t width, height;
};

#pragma pack(push, 2)
struct SwitchInfo {
  Common::UInt16 depth;
  Common::UInt32 mode;
  Common::UInt16 page;
  Common::UInt32 base;
  Common::UInt32 reserved;
};
struct ResolutionInfo {
  Common::UInt32 previous, mode, width, height, refresh;
  Common::UInt16 maxDepth;
  Common::UInt32 flags, reserved;
};
struct TimingInfo {
  Common::UInt32 mode, reserved, format, data, flags;
};
struct VideoParameters {
  Common::UInt32 baseOffset;
  Common::UInt16 rowBytes;
  InterfaceLib::Rect bounds;
  Common::SInt16 version, packType;
  Common::UInt32 packSize, horizontalResolution, verticalResolution;
  Common::SInt16 pixelType, pixelSize, componentCount, componentSize;
  Common::UInt32 planeBytes;
};
struct DepthInfo {
  Common::UInt32 switchInfo, videoParameters, flags, reserved1, reserved2;
};
struct DepthBlock {
  Common::UInt32 count, depths, flags, reserved1, reserved2;
};
struct ModeEntry {
  Common::UInt32 flags, switchInfo, resolution, timing, depthBlock, version, name, displayInfo;
};
struct ModeRecord {
  ModeEntry entry;
  SwitchInfo switchInfo;
  ResolutionInfo resolution;
  TimingInfo timing;
  DepthBlock depthBlock;
  DepthInfo depthInfo;
  VideoParameters video;
  uint8_t name[32];
};
struct ModeList {
  Common::UInt32 count;
  ModeRecord records[11];
};
#pragma pack(pop)
static_assert(sizeof(SwitchInfo) == 16);
static_assert(sizeof(ResolutionInfo) == 30);
static_assert(sizeof(VideoParameters) == 42);
static_assert(sizeof(ModeEntry) == 32);

void display_new_list(Globals* globals, State* state) {
  if (!valid(globals, state->r6, 4) || !valid(globals, state->r7, 4) ||
      state->r5 != 0) {
    state->r3 = err(kParamErr);
    return;
  }
  out32(globals, state->r6, 0);
  out32(globals, state->r7, 0);
  if (state->r3 != 1) {
    state->r3 = err(-6229);
    return;
  }
  try {
    const auto modes = classix_display_modes(globals);
    auto* list = globals->allocator.Allocate<ModeList>("Display Manager mode list");
    struct Guard {
      Globals* globals;
      ModeList* list;
      ~Guard() { if (list) globals->allocator.Deallocate(list); }
    } guard{globals, list};
    std::memset(list, 0, sizeof(*list));
    list->count = static_cast<uint32_t>(modes.size());
    auto address = [&](const void* pointer) { return globals->allocator.ToIntPtr(pointer); };
    for (size_t i = 0; i < modes.size(); ++i) {
      auto& record = list->records[i];
      const uint32_t mode = modes[i];
      const uint16_t width = mode >> 16;
      const uint16_t height = mode & 0xffff;
      record.entry.switchInfo = address(&record.switchInfo);
      record.entry.resolution = address(&record.resolution);
      record.entry.timing = address(&record.timing);
      record.entry.depthBlock = address(&record.depthBlock);
      record.entry.name = address(record.name);
      record.switchInfo.depth = kEightBitMode;
      record.switchInfo.mode = mode;
      record.resolution.previous = i ? modes[i - 1] : 0;
      record.resolution.mode = mode;
      record.resolution.width = width;
      record.resolution.height = height;
      record.resolution.refresh = 60u << 16;
      record.resolution.maxDepth = kEightBitMode;
      record.timing.mode = mode;
      record.depthBlock.count = 1;
      record.depthBlock.depths = address(&record.depthInfo);
      record.depthInfo.switchInfo = address(&record.switchInfo);
      record.depthInfo.videoParameters = address(&record.video);
      record.video.rowBytes = width;
      record.video.bounds.right = static_cast<int16_t>(width);
      record.video.bounds.bottom = static_cast<int16_t>(height);
      record.video.horizontalResolution = 72u << 16;
      record.video.verticalResolution = 72u << 16;
      record.video.pixelSize = 8;
      record.video.componentCount = 1;
      record.video.componentSize = 8;
      char name[31];
      const int length = std::snprintf(name, sizeof(name), "%u x %u", width, height);
      record.name[0] = static_cast<uint8_t>(length);
      std::memcpy(record.name + 1, name, static_cast<size_t>(length));
    }
    const uint32_t listAddress = address(list);
    globals->displayModeLists.emplace(listAddress, true);
    guard.list = nullptr;
    out32(globals, state->r6, static_cast<uint32_t>(modes.size()));
    out32(globals, state->r7, listAddress);
    state->r3 = 0;
  } catch (const std::bad_alloc&) {
    state->r3 = err(kMemFullErr);
  }
}

void display_dispose_list(Globals* globals, State* state) {
  const auto found = globals->displayModeLists.find(state->r3);
  if (found == globals->displayModeLists.end()) {
    state->r3 = err(kParamErr);
    return;
  }
  globals->allocator.Deallocate(globals->allocator.ToPointer<void>(found->first));
  globals->displayModeLists.erase(found);
  state->r3 = 0;
}

void display_indexed_mode(Globals* globals, State* state) {
  const auto found = globals->displayModeLists.find(state->r3);
  if (found == globals->displayModeLists.end() || state->r5 || !state->r6) {
    state->r3 = err(kParamErr);
    return;
  }
  auto* list = globals->allocator.ToPointer<ModeList>(found->first);
  if (state->r4 >= list->count.Get()) {
    state->r3 = err(kParamErr);
    return;
  }
  const uint32_t entry = globals->allocator.ToIntPtr(&list->records[state->r4].entry);
  classix_toolbox_call_guest(globals, state, state->r6, 0x00000fc0,
                             {state->r7, state->r4, entry});
  state->r3 = 0;
}

void display_get_mode(Globals* globals, State* state) {
  if (!valid(globals, state->r4, sizeof(SwitchInfo)) ||
      state->r3 != call(InterfaceLib_GetMainDevice, globals, state)) {
    state->r3 = err(kParamErr);
    return;
  }
  const uint32_t device = deref(globals, state->r3);
  const uint32_t pixmap = deref(globals, r32(globals, device + 22));
  if (!valid(globals, pixmap, sizeof(InterfaceLib::PixMap))) {
    state->r3 = err(kDMGenErr);
    return;
  }
  const auto* map = globals->allocator.ToPointer<InterfaceLib::PixMap>(pixmap);
  auto* info = globals->allocator.ToPointer<SwitchInfo>(state->r4);
  std::memset(info, 0, sizeof(*info));
  info->depth = kEightBitMode;
  info->mode = mode_id(map->bounds.right.Get() - map->bounds.left.Get(),
                       map->bounds.bottom.Get() - map->bounds.top.Get());
  info->base = map->baseAddr.Get();
  state->r3 = 0;
}

bool publish_mode(void* context, IOSurfaceID surface) {
  auto& publication = *static_cast<Publication*>(context);
  return publication.globals->ipc().PerformAction<bool>(
      InterfaceLib::IPCMessage::SetDesktopMode, publication.width, publication.height, surface);
}
}  // namespace

extern "C" SymbolType classix_display_library_lookup(const char* name, void** symbol) {
  struct Export { const char* name; void (*function)(Globals*, State*); };
  static const Export exports[] = {
      {"DMNewDisplayModeList", display_new_list},
      {"DMDisposeList", display_dispose_list},
      {"DMGetIndexedDisplayModeFromList", display_indexed_mode},
      {"DMGetDisplayMode", display_get_mode},
  };
  for (const auto& entry : exports)
    if (std::strcmp(name, entry.name) == 0) {
      *symbol = reinterpret_cast<void*>(entry.function);
      return CodeSymbol;
    }
  *symbol = nullptr;
  return SymbolNotFound;
}

void classix_release_display_state(Globals* globals) {
  for (const auto& [address, unused] : globals->displayModeLists)
    globals->allocator.Deallocate(globals->allocator.ToPointer<void>(address));
  globals->displayModeLists.clear();
}

std::vector<uint32_t> classix_display_modes(Globals* globals) {
  const uint32_t original = original_mode(globals);
  if ((original >> 16) > 0x3fff / 4) return {};
  std::vector<uint32_t> modes(kDisplayModes.begin(), kDisplayModes.end());
  modes.push_back(original);
  std::sort(modes.begin(), modes.end());
  modes.erase(std::unique(modes.begin(), modes.end()), modes.end());
  return modes;
}

bool classix_display_supports_mode(Globals* globals, uint32_t mode, uint32_t depth) {
  if (depth != 0 && depth != kEightBitMode) return false;
  const uint32_t original = original_mode(globals);
  if ((original >> 16) > 0x3fff / 4) return false;
  return mode == original ||
         std::find(kDisplayModes.begin(), kDisplayModes.end(), mode) != kDisplayModes.end();
}

int16_t classix_display_set_mode(Globals* globals, State* state, uint32_t device,
                                uint32_t mode, uint32_t depth, uint32_t depthAddress) {
  if (!classix_display_supports_mode(globals, mode, depth))
    return kDMGenErr;
  const uint32_t mainDevice = call(InterfaceLib_GetMainDevice, globals, state);
  if (device != mainDevice || !globals->quickdrawGlobalsAddress || !globals->uiChannel)
    return kDMGenErr;

  const int width = mode >> 16;
  const int height = mode & 0xffff;
  try {
    auto& allocator = globals->allocator;
    const uint32_t deviceAddress = deref(globals, mainDevice);
    if (!valid(globals, deviceAddress, 62))
      throw std::runtime_error("invalid main graphics device");
    const uint32_t mapAddress = deref(globals, r32(globals, deviceAddress + 22));
    if (!valid(globals, mapAddress, sizeof(InterfaceLib::PixMap)))
      throw std::runtime_error("invalid main display PixMap");
    auto* map = allocator.ToPointer<InterfaceLib::PixMap>(mapAddress);
    const uint32_t oldBase = map->baseAddr.Get();
    const int oldWidth = map->bounds.right.Get() - map->bounds.left.Get();
    const int oldHeight = map->bounds.bottom.Get() - map->bounds.top.Get();
    if (oldWidth == width && oldHeight == height) return 0;
    if (oldWidth <= 0 || oldHeight <= 0 || map->bounds.left.Get() != 0 ||
        map->bounds.top.Get() != 0 || map->pixelSize.Get() != 8 ||
        (static_cast<uint16_t>(map->rowBytes.Get()) & 0x3fff) != oldWidth ||
        !allocator.GetDetails(oldBase) || allocator.GetAllocationOffset(oldBase) != 0 ||
        !valid(globals, oldBase, static_cast<size_t>(oldWidth) * oldHeight))
      throw std::runtime_error("unsupported main display PixMap layout");
    const uint64_t oldEnd = uint64_t{oldBase} + static_cast<uint64_t>(oldWidth) * oldHeight;
    if (uint64_t{depthAddress} < oldEnd && uint64_t{depthAddress} + 4 > oldBase)
      return kParamErr;

    classix_publish_window_pixels(globals);
    std::vector<InterfaceLib::PixMap*> windowMaps;
    for (const auto& [address, allocations] : globals->windowRegionAllocations) {
      auto* port = allocator.ToPointer<InterfaceLib::UGrafPort>(address);
      if (!port->IsColor()) continue;
      const uint32_t addressOfMap = deref(globals, port->color.portPixMap.Get());
      if (!valid(globals, addressOfMap, sizeof(InterfaceLib::PixMap)))
        throw std::runtime_error("invalid window PixMap");
      auto* windowMap = allocator.ToPointer<InterfaceLib::PixMap>(addressOfMap);
      if (windowMap->baseAddr.Get() == oldBase)
        windowMaps.push_back(windowMap);
    }

    std::vector<RegionChange> visibleRegions;
    prepare_visible_region(globals, globals->grafPorts.GetScreenPort(),
                           width, height, visibleRegions);
    for (const auto& [address, allocations] : globals->grayPortAllocations)
      prepare_visible_region(globals, *allocator.ToPointer<InterfaceLib::UGrafPort>(address),
                             width, height, visibleRegions);
    for (const auto& [address, allocations] : globals->colorPortAllocations)
      prepare_visible_region(globals, *allocator.ToPointer<InterfaceLib::UGrafPort>(address),
                             width, height, visibleRegions);

    InterfaceLib::MacRegion* grayRegion = nullptr;
    const uint32_t grayHandle = allocator.ToPointer<Common::UInt32>(0x09ee)->Get();
    if (grayHandle) {
      const uint32_t grayAddress = deref(globals, grayHandle);
      if (!valid(globals, grayAddress, sizeof(InterfaceLib::MacRegion)))
        throw std::runtime_error("invalid Window Manager gray region");
      grayRegion = allocator.ToPointer<InterfaceLib::MacRegion>(grayAddress);
    }
    if (!valid(globals, globals->quickdrawGlobalsAddress, sizeof(InterfaceLib::QDGlobals)))
      throw std::runtime_error("invalid QuickDraw globals");
    auto* qd = allocator.ToPointer<InterfaceLib::QDGlobals>(globals->quickdrawGlobalsAddress);
    GuestPixels pixels{globals, allocator.Allocate("main display pixels",
                                                    static_cast<size_t>(width) * height)};
    std::memset(pixels.data, 0, static_cast<size_t>(width) * height);
    const auto* oldPixels = allocator.ToPointer<const uint8_t>(oldBase);
    for (int y = 0; y < std::min(height, oldHeight); ++y)
      std::memcpy(pixels.data + size_t(y) * width, oldPixels + size_t(y) * oldWidth,
                  std::min(width, oldWidth));
    const uint32_t newBase = allocator.ToIntPtr(pixels.data);
    auto tracking = classix_prepare_screen_pixels_change(globals, newBase, width, height);
    InterfaceLib::Rect bounds{};
    bounds.right = static_cast<int16_t>(width);
    bounds.bottom = static_cast<int16_t>(height);
    Publication publication{globals, static_cast<uint32_t>(width), static_cast<uint32_t>(height)};
    if (!globals->grafPorts.ResizeScreenGrafPorts(bounds, publish_mode, &publication))
      return kDMGenErr;

    classix_desktop_set_size(width, height);
    map->baseAddr = newBase;
    map->rowBytes = static_cast<int16_t>(0x8000 | width);
    map->bounds = bounds;
    for (auto* windowMap : windowMaps) {
      windowMap->baseAddr = newBase;
      windowMap->rowBytes = map->rowBytes;
    }
    std::memcpy(ptr(globals, deviceAddress + 34), &bounds, sizeof(bounds));
    globals->screenBits.bounds = bounds;
    globals->screenBits.rowBytes = static_cast<int16_t>((width + 7) / 8);
    qd->screenBits = globals->screenBits;
    for (const auto& change : visibleRegions) change.region->rgnBBox = change.bounds;
    if (grayRegion) {
      grayRegion->rgnSize = sizeof(*grayRegion);
      grayRegion->rgnBBox = bounds;
      const int menuHeight = std::max<int>(
          0, allocator.ToPointer<Common::SInt16>(0x0baa)->Get());
      grayRegion->rgnBBox.top = static_cast<int16_t>(std::min(height, menuHeight));
    }
    classix_commit_screen_pixels_change(globals, std::move(tracking));
    pixels.data = nullptr;
    allocator.Deallocate(allocator.ToPointer<void>(oldBase));
    return 0;
  } catch (const std::bad_alloc&) {
    std::fprintf(stderr, "cocaine: cannot allocate a Classic display mode\n");
    return kMemFullErr;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "cocaine: cannot switch Classic display mode: %s\n", error.what());
    return kDMGenErr;
  }
}
