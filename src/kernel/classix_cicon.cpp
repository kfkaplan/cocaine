#include "InterfaceLib.h"
#include "kernel/classix_cicon.h"
#include "kernel/classic_cicon.h"
#include "kernel/classix_copybits.h"
#include "kernel/classic_region.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <vector>

extern "C" void InterfaceLib_GetResource(InterfaceLib::Globals*, PPCVM::MachineState*);

namespace {
using namespace InterfaceLib;

struct __attribute__((packed)) CIcon {
  PixMap pixmap;
  BitMap mask;
  BitMap bitmap;
  Common::UInt32 data;
};
static_assert(sizeof(CIcon) == 82);

void require(Common::Allocator& a, uint32_t address, size_t size) {
  const auto details = a.GetDetails(address);
  if (!address || !details || size > uint64_t{UINT32_MAX} + 1 - address)
    throw std::invalid_argument("invalid CIcon address");
  const size_t offset = a.GetAllocationOffset(address);
  if (offset > details->Size() || size > details->Size() - offset ||
      !a.IsGuestMemoryAccessible(address, size))
    throw std::invalid_argument("incomplete CIcon memory");
}

uint32_t deref(Common::Allocator& a, uint32_t handle, size_t size) {
  require(a, handle, 4);
  const uint32_t address = a.ToPointer<Common::UInt32>(handle)->Get();
  require(a, address, size);
  return address;
}

struct Allocations {
  Common::Allocator& allocator;
  std::vector<uint32_t> handles;
  bool committed = false;
  ~Allocations() {
    if (!committed)
      for (uint32_t h : handles) allocator.Deallocate(allocator.ToPointer<void>(h));
  }
  uint32_t make(const char* label, const void* bytes, size_t size) {
    auto* p = allocator.Allocate(label, size + 4);
    uint32_t h = allocator.ToIntPtr(p);
    try { handles.push_back(h); } catch (...) { allocator.Deallocate(p); throw; }
    reinterpret_cast<Common::UInt32*>(p)->Set(h + 4);
    if (size) std::memcpy(p + 4, bytes, size);
    return h;
  }
};

size_t bitmap_size(const BitMap& map, unsigned depth, bool allowEmpty = false) {
  const int width = map.bounds.right.Get() - map.bounds.left.Get();
  const int height = map.bounds.bottom.Get() - map.bounds.top.Get();
  const unsigned stride = uint16_t(map.rowBytes.Get()) & 0x3fff;
  if (allowEmpty && !stride && width >= 0 && height >= 0) return 0;
  if (width <= 0 || height <= 0 || stride < (size_t(width) * depth + 7) / 8)
    throw std::invalid_argument("invalid CIcon bitmap");
  return size_t(stride) * height;
}

}

void classix_get_cicon(Globals* globals, PPCVM::MachineState* state) {
  const uint16_t id = state->r3;
  PPCVM::MachineState get = *state;
  get.r3 = 0x6369636e;
  get.r4 = id;
  InterfaceLib_GetResource(globals, &get);
  if (!get.r3) { state->r3 = 0; return; }
  auto* resource = globals->resources().GetRawResource(Common::FourCharCode("cicn"), id);
  if (!resource) throw std::runtime_error("GetCIcon lost its resource");
  const auto* bytes = resource->begin();
  classic_cicon::Layout sizes;
  if (!classic_cicon::layout({bytes, size_t(resource->end() - bytes)}, sizes))
    throw std::invalid_argument("invalid or unsupported cicn resource");
  auto& a = globals->allocator;
  Allocations allocations{a};
  const size_t parentSize = sizeof(CIcon) + sizes.mask + sizes.mono;
  const uint32_t parent = allocations.make("CIcon", bytes, parentSize);
  const uint32_t table = allocations.make("CIcon color table", bytes + parentSize, sizes.table);
  const uint32_t data = allocations.make("CIcon pixels", bytes + parentSize + sizes.table, sizes.pixels);
  auto& icon = *a.ToPointer<CIcon>(deref(a, parent, parentSize));
  icon.pixmap.baseAddr = 0;
  icon.pixmap.pmTable = table;
  icon.pixmap.pmExt = 0;
  icon.mask.baseAddr = 0;
  icon.bitmap.baseAddr = 0;
  icon.data = data;
  allocations.committed = true;
  state->r3 = parent;
}

void classix_dispose_cicon(Globals* globals, PPCVM::MachineState* state) {
  if (!state->r3) return;
  auto& a = globals->allocator;
  const auto& icon = *a.ToPointer<CIcon>(deref(a, state->r3, sizeof(CIcon)));
  const uint32_t handles[] = {state->r3, icon.pixmap.pmTable.Get(), icon.data.Get()};
  for (size_t i = 0; i < 3; ++i) {
    require(a, handles[i], 4);
    if (a.GetAllocationOffset(handles[i]) ||
        a.ToPointer<Common::UInt32>(handles[i])->Get() != handles[i] + 4)
      throw std::invalid_argument("DisposeCIcon requires owned handles");
    for (size_t j = 0; j < i; ++j)
      if (handles[i] == handles[j])
        throw std::invalid_argument("DisposeCIcon received aliased handles");
  }
  for (uint32_t handle : handles) a.Deallocate(a.ToPointer<void>(handle));
}

void classix_plot_cicon(Globals* globals, PPCVM::MachineState* state) {
  if (!state->r4) return;
  auto& a = globals->allocator;
  require(a, state->r3, sizeof(Rect));
  const Rect dest = *a.ToPointer<Rect>(state->r3);
  const int width = dest.right.Get() - dest.left.Get();
  const int height = dest.bottom.Get() - dest.top.Get();
  if (width <= 0 || height <= 0) return;
  const uint32_t address = deref(a, state->r4, sizeof(CIcon));
  const CIcon icon = *a.ToPointer<CIcon>(address);
  const size_t maskSize = bitmap_size(icon.mask, 1);
  const size_t monoSize = bitmap_size(icon.bitmap, 1, true);
  require(a, address, sizeof(CIcon) + maskSize + monoSize);
  const int mw = icon.mask.bounds.right.Get() - icon.mask.bounds.left.Get();
  const int mh = icon.mask.bounds.bottom.Get() - icon.mask.bounds.top.Get();
  const unsigned stride = uint16_t(icon.mask.rowBytes.Get()) & 0x3fff;
  const uint8_t* mask = a.ToPointer<uint8_t>(address + sizeof(CIcon));
  std::vector<classic_region::Band> bands;
  for (int y = 0; y < height; ++y) {
    std::vector<classic_region::Span> spans;
    const uint8_t* row = mask + size_t(y * int64_t(mh) / height) * stride;
    int start = -1;
    for (int x = 0; x <= width; ++x) {
      const int mx = int(x * int64_t(mw) / width);
      const bool opaque = x < width && (row[mx / 8] & (0x80 >> (mx % 8)));
      if (opaque && start < 0) start = x;
      if (!opaque && start >= 0) {
        spans.push_back({int16_t(dest.left.Get() + start), int16_t(dest.left.Get() + x)});
        start = -1;
      }
    }
    if (!spans.empty())
      bands.push_back({int16_t(dest.top.Get() + y), int16_t(dest.top.Get() + y + 1), std::move(spans)});
  }
  classic_region::Region region;
  std::vector<uint8_t> encoded;
  if (!classic_region::make_region(bands, region) || !classic_region::encode(region, encoded))
    throw std::invalid_argument("CIcon mask region too complex");
  auto& port = globals->grafPorts.GetCurrentPort();
  const bool mono = !port.IsColor() && monoSize;
  Allocations temporary{a};
  const uint32_t maskHandle = temporary.make("CIcon mask region", encoded.data(), encoded.size());
  uint32_t source;
  Rect bounds;
  if (mono) {
    BitMap bitmap = icon.bitmap;
    bitmap.baseAddr = address + sizeof(CIcon) + maskSize;
    bounds = bitmap.bounds;
    source = temporary.make("CIcon mono bitmap", &bitmap, sizeof(bitmap)) + 4;
  } else {
    PixMap pixmap = icon.pixmap;
    const unsigned depth = pixmap.pixelSize.Get();
    const size_t pixelSize = bitmap_size(*reinterpret_cast<const BitMap*>(&pixmap), depth);
    pixmap.baseAddr = deref(a, icon.data.Get(), pixelSize);
    bounds = pixmap.bounds;
    source = temporary.make("CIcon pixmap", &pixmap, sizeof(pixmap)) + 4;
  }
  const uint32_t sourceRect = temporary.make("CIcon bounds", &bounds, sizeof(bounds)) + 4;
  PPCVM::MachineState copy = *state;
  copy.r3 = source;
  copy.r4 = a.ToIntPtr(&port.gray.portBits);
  copy.r5 = sourceRect;
  copy.r6 = state->r3;
  copy.r7 = 0;
  copy.r8 = maskHandle;
  classix_copy_bits(globals, &copy);
}

void classix_plot_cicon_handle(Globals* globals, PPCVM::MachineState* state) {
  if (state->r4 || state->r5)
    throw std::invalid_argument("PlotCIconHandle alignment and transforms unsupported");
  PPCVM::MachineState plot = *state;
  plot.r4 = state->r6;
  classix_plot_cicon(globals, &plot);
  state->r3 = 0;
}
