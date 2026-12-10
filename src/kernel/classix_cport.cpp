#include "InterfaceLib.h"

#include <CoreGraphics/CoreGraphics.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

struct __attribute__((packed)) GuestPixMap {
  Common::UInt32 baseAddr;
  Common::SInt16 rowBytes;
  InterfaceLib::Rect bounds;
  Common::SInt16 pmVersion, packType;
  Common::SInt32 packSize, hRes, vRes;
  Common::SInt16 pixelType, pixelSize, cmpCount, cmpSize;
  Common::UInt32 pixelFormat, pmTable, pmExt;
};
static_assert(sizeof(GuestPixMap) == 50);

struct __attribute__((packed)) GuestPixPat {
  Common::SInt16 type;
  Common::UInt32 map, data, expandedData;
  Common::SInt16 expandedValid;
  Common::UInt32 expandedMap;
  uint8_t pattern[8];
};
static_assert(sizeof(GuestPixPat) == 28);

struct PortResources {
  InterfaceLib::Globals& globals;
  InterfaceLib::UGrafPort& port;
  std::vector<uint32_t> allocations;
  bool registered = false;
  bool committed = false;

  ~PortResources() {
    if (committed) return;
    if (registered) globals.grafPorts.DestroyGrafPort(port);
    for (uint32_t address : allocations)
      globals.allocator.Deallocate(globals.allocator.ToPointer<void>(address));
  }

  uint8_t* allocate(const char* name, size_t size) {
    uint8_t* bytes = globals.allocator.Allocate(name, size);
    allocations.push_back(globals.allocator.ToIntPtr(bytes));
    std::memset(bytes, 0, size);
    return bytes;
  }

  uint32_t handle(const char* name, uint8_t* bytes) {
    auto* handle = reinterpret_cast<Common::UInt32*>(allocate(name, sizeof(Common::UInt32)));
    handle->Set(globals.allocator.ToIntPtr(bytes));
    return globals.allocator.ToIntPtr(handle);
  }

  uint32_t region(const char* name, const InterfaceLib::Rect& rect) {
    auto* value = reinterpret_cast<InterfaceLib::MacRegion*>(
        allocate(name, sizeof(InterfaceLib::MacRegion)));
    value->rgnSize = sizeof(*value);
    value->rgnBBox = rect;
    return handle("OpenPort region handle", reinterpret_cast<uint8_t*>(value));
  }
};

}  // namespace

void classix_open_port_regions(InterfaceLib::Globals* globals, uint32_t address) {
  if (globals->grayPortAllocations.count(address))
    throw std::invalid_argument("OpenPort received an already open port");
  auto& port = *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(address);
  PortResources resources{*globals, port};
  resources.allocations.reserve(4);
  port.gray.visRgn.Set(resources.region("OpenPort visible region", port.gray.portRect));
  InterfaceLib::Rect clip{};
  clip.top = INT16_MIN;
  clip.left = INT16_MIN;
  clip.bottom = INT16_MAX;
  clip.right = INT16_MAX;
  port.gray.clipRgn.Set(resources.region("OpenPort clip region", clip));
  globals->grayPortAllocations.emplace(address, std::move(resources.allocations));
  resources.committed = true;
}

void classix_close_port_regions(InterfaceLib::Globals* globals, uint32_t address) {
  const auto found = globals->grayPortAllocations.find(address);
  if (found == globals->grayPortAllocations.end())
    throw std::invalid_argument("ClosePort requires an open gray port");
  for (uint32_t allocation : found->second)
    globals->allocator.Deallocate(globals->allocator.ToPointer<void>(allocation));
  globals->grayPortAllocations.erase(found);
}

void classix_open_cport(InterfaceLib::Globals* globals, uint32_t address) {
  auto& allocator = globals->allocator;
  const auto details = allocator.GetDetails(address);
  if (!address || !details)
    throw std::invalid_argument("OpenCPort requires an allocated CGrafPort");
  const size_t offset = allocator.GetAllocationOffset(address);
  if (offset > details->Size() || sizeof(InterfaceLib::CGrafPort) > details->Size() - offset ||
      !allocator.IsGuestMemoryAccessible(address, sizeof(InterfaceLib::CGrafPort)))
    throw std::invalid_argument("OpenCPort requires a writable complete CGrafPort");
  if (!globals->quickdrawGlobalsAddress)
    throw std::runtime_error("OpenCPort requires initialized QuickDraw");
  if (globals->colorPortAllocations.count(address))
    throw std::invalid_argument("OpenCPort received an already open port");

  const auto bounds = globals->screenBits.bounds;
  const int width = bounds.right.Get() - bounds.left.Get();
  if (width <= 0 || width * 4 > 0x3fff)
    throw std::runtime_error("OpenCPort screen row bytes are unsupported");

  auto& port = *allocator.ToPointer<InterfaceLib::UGrafPort>(address);
  PortResources resources{*globals, port};
  resources.allocations.reserve(14);
  globals->grafPorts.InitializeScreenColorGrafPort(port, bounds);
  resources.registered = true;
  const uint32_t supportPixMap =
      allocator.ToPointer<Common::UInt32>(port.color.portPixMap.Get())->Get();
  const uint32_t colorTable = allocator.ToPointer<InterfaceLib::PixMap>(supportPixMap)->pmTable.Get();

  auto* pixMap = reinterpret_cast<GuestPixMap*>(
      resources.allocate("OpenCPort PixMap", sizeof(GuestPixMap)));
  pixMap->rowBytes = static_cast<int16_t>(0x8000 | width * 4);
  pixMap->bounds = bounds;
  pixMap->hRes = 72 << 16;
  pixMap->vRes = 72 << 16;
  pixMap->pixelType = 16;
  pixMap->pixelSize = 32;
  pixMap->cmpCount = 3;
  pixMap->cmpSize = 8;
  pixMap->pmTable = colorTable;
  port.color.portPixMap.Set(resources.handle("OpenCPort PixMap handle",
      reinterpret_cast<uint8_t*>(pixMap)));

  auto* vars = resources.allocate("OpenCPort GrafVars", 26);
  port.color.grafVars.Set(resources.handle("OpenCPort GrafVars handle", vars));
  port.color.visRgn.Set(resources.region("OpenCPort visible region", bounds));
  InterfaceLib::Rect clip{};
  clip.top = INT16_MIN;
  clip.left = INT16_MIN;
  clip.bottom = INT16_MAX;
  clip.right = INT16_MAX;
  port.color.clipRgn.Set(resources.region("OpenCPort clip region", clip));
  const CGFloat height = CGBitmapContextGetHeight(globals->grafPorts.ContextOfGrafPort(port));
  globals->grafPorts.SetClipRect(port,
      CGRectMake(INT16_MIN, height - INT16_MAX, 65535, 65535));
  auto pattern = [&](bool black) {
    auto* value = reinterpret_cast<GuestPixPat*>(
        resources.allocate("OpenCPort PixPat", sizeof(GuestPixPat)));
    value->expandedValid = -1;
    if (black) std::memset(value->pattern, 0xff, sizeof(value->pattern));
    return resources.handle("OpenCPort PixPat handle", reinterpret_cast<uint8_t*>(value));
  };
  port.color.bkPixPat.Set(pattern(false));
  port.color.pnPixPat.Set(pattern(true));
  port.color.fillPixPat.Set(pattern(true));
  port.color.pnSize.h = 1;
  port.color.pnSize.v = 1;
  port.color.pnMode = 8;
  port.color.txMode = 1;
  port.color.fgColor = 33;
  port.color.bkColor = 30;

  globals->colorPortAllocations.emplace(address, std::move(resources.allocations));
  resources.committed = true;
}

void classix_close_cport(InterfaceLib::Globals* globals, uint32_t address) {
  const auto found = globals->colorPortAllocations.find(address);
  if (found == globals->colorPortAllocations.end())
    throw std::invalid_argument("CloseCPort requires an open color port");
  auto& port = *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(address);
  globals->grafPorts.DestroyGrafPort(port);
  for (uint32_t allocation : found->second)
    globals->allocator.Deallocate(globals->allocator.ToPointer<void>(allocation));
  globals->colorPortAllocations.erase(found);
  globals->penPatterns.erase(address);
  globals->pixPatPens.erase(address);
  globals->pixPatBackgrounds.erase(address);
}
