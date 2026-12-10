#include "kernel/classix_window_def.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>

#include <IOSurface/IOSurface.h>

#include "InterfaceLib.h"
#include "kernel/classix_sound.h"

namespace {
using namespace InterfaceLib;

struct __attribute__((packed)) HitWindowRecord {
  UGrafPort port;
  // Classix's packed port is one byte shorter than the Classic ABI.
  uint8_t port_padding[108 - sizeof(UGrafPort)];
  Common::SInt16 kind;
  uint8_t visible, hilited, go_away, spare;
  Common::UInt32 structure, content, update, definition;
};
static_assert(offsetof(HitWindowRecord, structure) == 114);
static_assert(offsetof(HitWindowRecord, content) == 118);

struct HitWorkspace {
  HitWindowRecord window;
  struct Region {
    Common::UInt32 handle;
    MacRegion header;
    uint8_t extra[1014];
  };
  Region structure, content, scratch;
  uint8_t manager_port[108];
  Common::UInt32 aux_handle, color_table_handle;
  Common::UInt32 aux_record[3];
  uint8_t color_table[8];
  alignas(4) uint8_t stack[8192];
};

template <typename Body>
bool with_window_shape(Globals* globals, uint32_t window, const InterfaceLib::Point& origin,
                       const Globals::WindowDefinition& definition,
                       Body body, std::string& error) {
  const uint16_t proc_id = definition.procID;
  const auto fail = [&](const char* reason) {
    error = reason;
    return false;
  };
  auto* resource = globals->resources().GetRawResource("WDEF", proc_id >> 4);
  if (!resource || globals->allocator.ToIntPtr(&resource->handle()) != definition.resource)
    return fail("original WDEF resource is no longer available");
  if ((resource->attributes & 1) || resource->end() - resource->begin() < 2)
    return fail("compressed or truncated WDEF resource");
  auto* port = globals->allocator.ToPointer<UGrafPort>(window);
  if (!port->IsColor()) return fail("not a color window");
  const auto& rect = port->color.portRect;
  const int width = rect.right.Get() - rect.left.Get();
  const int height = rect.bottom.Get() - rect.top.Get();
  const int right = origin.h.Get() + width;
  const int bottom = origin.v.Get() + height;
  if (width <= 0 || height <= 0 || width > INT16_MAX || height > INT16_MAX ||
      right > INT16_MAX || bottom > INT16_MAX)
    return fail("content bounds are not representable");

  auto* storage = globals->allocator.Allocate("68k WDEF workspace", sizeof(HitWorkspace));
  const auto deallocate = [globals](uint8_t* bytes) { globals->allocator.Deallocate(bytes); };
  const std::unique_ptr<uint8_t, decltype(deallocate)> guard(storage, deallocate);
  std::memset(storage, 0, sizeof(HitWorkspace));
  auto* workspace = new (storage) HitWorkspace{};
  auto& record = workspace->window;
  record.port.color.portVersion = port->color.portVersion.Get();
  record.port.color.portRect.right = width;
  record.port.color.portRect.bottom = height;
  record.kind = 8;  // userKind
  record.visible = 1;
  record.hilited = definition.hilited;
  record.go_away = definition.goAway;
  const auto init_region = [&](HitWorkspace::Region& region) {
    region.header.rgnSize = sizeof(MacRegion);
    region.header.rgnBBox.top = origin.v;
    region.header.rgnBBox.left = origin.h;
    region.header.rgnBBox.bottom = bottom;
    region.header.rgnBBox.right = right;
    const uint32_t data = globals->allocator.ToIntPtr(&region.header);
    region.handle = data;
    return Classic68kWDefRegion{globals->allocator.ToIntPtr(&region.handle), data,
                               sizeof(region.header) + sizeof(region.extra)};
  };
  const std::array regions{init_region(workspace->structure),
                           init_region(workspace->content),
                           init_region(workspace->scratch)};
  record.structure = regions[0].handle;
  record.content = regions[1].handle;
  record.definition = definition.resource;
  const uint32_t base = globals->allocator.ToIntPtr(storage);
  const uint32_t stack_top = base + offsetof(HitWorkspace, stack) + sizeof(workspace->stack);
  Classix68kMemoryBridge bridge(globals);
  const uint32_t procedure = globals->allocator.ToIntPtr(resource->begin());
  if (!run_classic68k_wdef_shape(procedure, stack_top, bridge.memory(), proc_id & 15,
                                base, origin.h.Get(), origin.v.Get(), regions, error)) return false;
  return body(*workspace, procedure, stack_top, bridge.memory(), uint16_t(proc_id & 15), base);
}

IOSurfaceRef make_surface(int width, int height) {
  const int bytes_per_element = 4;
  const void* keys[] = {kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement,
                        kIOSurfaceIsGlobal};
  const CFNumberRef numbers[] = {
      CFNumberCreate(nullptr, kCFNumberIntType, &width),
      CFNumberCreate(nullptr, kCFNumberIntType, &height),
      CFNumberCreate(nullptr, kCFNumberIntType, &bytes_per_element)};
  const void* values[] = {numbers[0], numbers[1], numbers[2], kCFBooleanTrue};
  auto properties = CFDictionaryCreate(nullptr, keys, values, 4,
      &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  const IOSurfaceRef surface = IOSurfaceCreate(properties);
  CFRelease(properties);
  for (auto value : numbers) CFRelease(value);
  return surface;
}
}

void classix_register_window_def(InterfaceLib::Globals* globals, uint32_t window,
                                 uint16_t proc_id, bool go_away, bool hilited) {
  globals->windowProcIDs[window] = proc_id;
  if ((proc_id >> 4) == 0) return;
  if (auto* resource = globals->resources().GetRawResource("WDEF", proc_id >> 4))
    globals->windowDefinitions[window] = {
        globals->allocator.ToIntPtr(&resource->handle()), proc_id, go_away, hilited};
}

bool classix_window_def_regions(InterfaceLib::Globals* globals, uint32_t window,
                               const InterfaceLib::Point& origin,
                               classic_region::Region& structure,
                               classic_region::Region& content, std::string& error) {
  const auto entry = globals->windowDefinitions.find(window);
  if (entry == globals->windowDefinitions.end()) {
    error = "window has no registered WDEF";
    return false;
  }
  const auto read = [&](HitWorkspace& workspace, uint32_t, uint32_t,
                        const Classic68kMemory&, uint16_t, uint32_t) {
    const auto decode = [&](const HitWorkspace::Region& region, classic_region::Region& out) {
      const size_t size = region.header.rgnSize.Get();
      if (size > sizeof(region.header) + sizeof(region.extra)) {
        error = "WDEF region exceeds its workspace";
        return false;
      }
      return classic_region::decode(
          {reinterpret_cast<const uint8_t*>(&region.header), size}, out, &error);
    };
    return decode(workspace.structure, structure) && decode(workspace.content, content);
  };
  return with_window_shape(globals, window, origin, entry->second, read, error);
}

void classix_draw_window_def(InterfaceLib::Globals* globals, uint32_t window) {
  using namespace InterfaceLib;
  const auto entry = globals->windowDefinitions.find(window);
  if (entry == globals->windowDefinitions.end() || entry->second.drawingFailed) return;
  std::string error;
  InterfaceLib::Rect frame{};
  IOSurfaceRef surface = nullptr;
  const auto release_surface = [](IOSurfaceRef value) { CFRelease(value); };
  std::unique_ptr<std::remove_pointer_t<IOSurfaceRef>, decltype(release_surface)>
      surface_owner(nullptr, release_surface);
  const auto render = [&](HitWorkspace& work, uint32_t procedure, uint32_t stack_top,
                          const Classic68kMemory& memory, uint16_t variant, uint32_t base) {
    const auto& bounds = work.structure.header.rgnBBox;
    const auto& content = work.window.port.color.portRect;
    const int width = bounds.right.Get() - bounds.left.Get();
    const int height = bounds.bottom.Get() - bounds.top.Get();
    if (bounds.left.Get() > 0 || bounds.top.Get() > 0 ||
        bounds.right.Get() < content.right.Get() || bounds.bottom.Get() < content.bottom.Get() ||
        width <= 0 || height <= 0 || int64_t(width) * height > 16 * 1024 * 1024) {
      error = "WDEF structure does not contain a representable content rectangle";
      return false;
    }
    frame = bounds;
    surface_owner.reset(make_surface(width, height));
    surface = surface_owner.get();
    if (!surface || IOSurfaceLock(surface, 0, nullptr) != kIOReturnSuccess) {
      error = "cannot allocate or lock the WDEF frame surface";
      return false;
    }
    const size_t stride = IOSurfaceGetBytesPerRow(surface) / sizeof(uint32_t);
    auto* pixels = static_cast<uint32_t*>(IOSurfaceGetBaseAddress(surface));
    std::fill_n(pixels, stride * height, 0);
    work.aux_handle = globals->allocator.ToIntPtr(work.aux_record);
    work.color_table_handle = globals->allocator.ToIntPtr(work.color_table);
    work.aux_record[2] = globals->allocator.ToIntPtr(&work.color_table_handle);
    const Classic68kWDefCanvas canvas{bounds.left.Get(), bounds.top.Get(),
        bounds.right.Get(), bounds.bottom.Get(), static_cast<uint32_t>(stride),
        {pixels, stride * height}, globals->allocator.ToIntPtr(work.manager_port),
        globals->allocator.ToIntPtr(&work.aux_handle)};
    bool ok = run_classic68k_wdef_draw(procedure, stack_top, memory, variant, base, canvas, error);
    if (IOSurfaceUnlock(surface, 0, nullptr) != kIOReturnSuccess) {
      error = "cannot unlock the WDEF frame surface";
      ok = false;
    }
    return ok;
  };
  const bool rendered = with_window_shape(globals, window, InterfaceLib::Point{},
                                          entry->second, render, error);
  if (!rendered) {
    std::fprintf(stderr, "Classix: WDEF %u variant %u draw for 0x%08x: %s; using host frame\n",
                 entry->second.procID >> 4, entry->second.procID & 15, window, error.c_str());
    entry->second.drawingFailed = true;
  }
  globals->ipc().PerformAction<void>(IPCMessage::SetWindowDecoration, window,
      rendered ? IOSurfaceGetID(surface) : IOSurfaceID{0}, frame);
}

void classix_hilite_window_def(InterfaceLib::Globals* globals, uint32_t window, bool hilited) {
  const auto entry = globals->windowDefinitions.find(window);
  if (entry != globals->windowDefinitions.end() && entry->second.hilited != hilited) {
    entry->second.hilited = hilited;
    classix_draw_window_def(globals, window);
  }
}

InterfaceLib::WindowPartCode classix_hit_window_def(
    InterfaceLib::Globals* globals, uint32_t& window, const InterfaceLib::Point& point,
    InterfaceLib::WindowPartCode host_part) {
  using namespace InterfaceLib;
  if (host_part != WindowPartCode::inContent && host_part != WindowPartCode::inDrag)
    return host_part;
  const auto entry = globals->windowDefinitions.find(window);
  if (entry == globals->windowDefinitions.end() || entry->second.hitFailed) return host_part;
  const auto [has_origin, origin] =
      globals->ipc().PerformComplexAction<std::tuple<bool, InterfaceLib::Point>>(
          IPCMessage::GetWindowOrigin, window);
  const uint32_t packed_point = (uint32_t(uint16_t(point.v.Get())) << 16) | uint16_t(point.h.Get());
  uint32_t hit;
  std::string error;
  const auto test = [&](HitWorkspace&, uint32_t procedure, uint32_t stack_top,
                        const Classic68kMemory& memory, uint16_t variant, uint32_t base) {
    return run_classic68k_wdef_hit(procedure, stack_top, memory, variant, base, packed_point,
                                  origin.h.Get(), origin.v.Get(), hit, error);
  };
  const auto fallback = [&](const char* reason) {
    std::fprintf(stderr, "Classix: WDEF %u variant %u hit test for 0x%08x: %s; using host hit testing\n",
                 entry->second.procID >> 4, entry->second.procID & 15, window, reason);
    entry->second.hitFailed = true;
    return host_part;
  };
  if (!has_origin) return fallback("host did not return the content origin");
  if (!with_window_shape(globals, window, origin, entry->second, test, error))
    return fallback(error.c_str());
  switch (hit) {
    case 0:
      window = 0;
      return WindowPartCode::inDesk;
    case 1: return WindowPartCode::inContent;
    case 2: return WindowPartCode::inDrag;
    case 3: return WindowPartCode::inGrow;
    case 4: return WindowPartCode::inGoAway;
    case 5: return WindowPartCode::inZoomIn;
    case 6: return WindowPartCode::inZoomOut;
    case 9: return WindowPartCode::inCollapseBox;
    case 10: return WindowPartCode::inProxyIcon;
    default: return fallback("unsupported WDEF part code");
  }
}
