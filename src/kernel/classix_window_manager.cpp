#include "kernel/classix_window_manager.h"

#include "InterfaceLib.h"
#include "kernel/classix_region.h"
#include "kernel/classix_window_def.h"
#include "kernel/classix_window_invalidation.h"
#include "kernel/classix_window_record.h"
#include "../../cmake/ClassixWindowStyle.h"

#include <CoreGraphics/CoreGraphics.h>
#include <IOSurface/IOSurface.h>

#include <algorithm>
#include <climits>
#include <cstring>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_set>
#include <vector>

namespace {
using InterfaceLib::Globals;
using classic_region::Region;

Region intersect(const Region& a, const Region& b) {
  Region result;
  std::string error;
  if (!classic_region::intersect(a, b, result, &error))
    throw std::runtime_error("cannot intersect window regions: " + error);
  return result;
}

Region subtract(const Region& a, const Region& b) {
  Region result;
  std::string error;
  if (!classic_region::subtract(a, b, result, &error))
    throw std::runtime_error("cannot subtract window regions: " + error);
  return result;
}

Region unite(const Region& a, const Region& b) {
  Region result;
  std::string error;
  if (!classic_region::unite(a, b, result, &error))
    throw std::runtime_error("cannot combine window regions: " + error);
  return result;
}

Region rectangle(int left, int top, int right, int bottom) {
  if (left < INT16_MIN || top < INT16_MIN || right > INT16_MAX || bottom > INT16_MAX ||
      right < INT16_MIN || bottom < INT16_MIN || left > INT16_MAX || top > INT16_MAX)
    throw std::runtime_error("window bounds exceed QuickDraw coordinates");
  if (left >= right || top >= bottom) return {};
  const classic_region::Band band{static_cast<int16_t>(top), static_cast<int16_t>(bottom),
      {{static_cast<int16_t>(left), static_cast<int16_t>(right)}}};
  Region result;
  std::string error;
  if (!classic_region::make_region(std::span<const classic_region::Band>(&band, 1),
                                   result, &error))
    throw std::runtime_error("cannot construct window region: " + error);
  return result;
}

ClassixWindowRecord& window_record(Globals* globals, uint32_t address) {
  if (globals->windowRegionAllocations.find(address) == globals->windowRegionAllocations.end() ||
      !globals->allocator.IsGuestMemoryAccessible(address, sizeof(ClassixWindowRecord)))
    throw std::invalid_argument("invalid Classix window record");
  const auto details = globals->allocator.GetDetails(address);
  if (!details) throw std::invalid_argument("unallocated Classix window record");
  const size_t offset = globals->allocator.GetAllocationOffset(address);
  if (offset > details->Size() || sizeof(ClassixWindowRecord) > details->Size() - offset)
    throw std::invalid_argument("truncated Classix window record");
  return *globals->allocator.ToPointer<ClassixWindowRecord>(address);
}

size_t visible_window_count(Globals* globals) {
  size_t count = 0;
  for (const auto& [address, allocations] : globals->windowRegionAllocations)
    if (window_record(globals, address).visible) ++count;
  return count;
}

Region gray_region(Globals* globals) {
  const uint32_t handle = globals->allocator.ToPointer<Common::UInt32>(0x09ee)->Get();
  if (!handle) throw std::runtime_error("Window Manager gray region is not initialized");
  const auto& bounds = globals->screenBits.bounds;
  return intersect(classix_read_region(globals, handle),
                   rectangle(bounds.left.Get(), bounds.top.Get(),
                             bounds.right.Get(), bounds.bottom.Get()));
}

struct Window {
  uint32_t address;
  Region structure, exposed;
  int dh, dv;
};

Region offset(const Region& region, int dh, int dv) {
  if (dh < INT16_MIN || dh > INT16_MAX || dv < INT16_MIN || dv > INT16_MAX)
    throw std::runtime_error("window origin exceeds QuickDraw coordinates");
  Region result;
  std::string error;
  if (!classic_region::offset(region, static_cast<int16_t>(dh), static_cast<int16_t>(dv),
                              result, &error))
    throw std::runtime_error("cannot convert window region coordinates: " + error);
  return result;
}

std::vector<Window> ordered_windows(Globals* globals, const Region& gray) {
  if (globals->windowRegionAllocations.empty()) return {};
  if (!globals->uiChannel)
    throw std::runtime_error("window visibility requires an initialized window server");
  using Response = std::tuple<uint32_t, InterfaceLib::Point, InterfaceLib::Rect>;
  auto fetch = [&](size_t index) {
    return globals->ipc().PerformComplexAction<Response>(
        InterfaceLib::IPCMessage::GetOrderedWindow, static_cast<uint32_t>(index));
  };
  std::vector<Response> snapshot;
  std::unordered_set<uint32_t> seen;
  size_t visible = 0;
  for (size_t i = 0; i <= globals->windowRegionAllocations.size(); ++i) {
    auto item = fetch(i);
    const uint32_t address = std::get<0>(item);
    if (!address) break;
    if (!seen.insert(address).second)
      throw std::runtime_error("host window order changed during visibility calculation");
    if (window_record(globals, address).visible) ++visible;
    snapshot.push_back(item);
  }
  const size_t count = snapshot.size();
  if (count > globals->windowRegionAllocations.size() ||
      visible != visible_window_count(globals))
    throw std::runtime_error("host and guest window visibility disagree");
  for (size_t i = 0; i < count; ++i) {
    const auto item = fetch(i);
    const auto& a = std::get<1>(snapshot[i]);
    const auto& b = std::get<1>(item);
    const auto& af = std::get<2>(snapshot[i]);
    const auto& bf = std::get<2>(item);
    if (std::get<0>(item) != std::get<0>(snapshot[i]) ||
        a.h.Get() != b.h.Get() || a.v.Get() != b.v.Get() ||
        af.left.Get() != bf.left.Get() || af.top.Get() != bf.top.Get() ||
        af.right.Get() != bf.right.Get() || af.bottom.Get() != bf.bottom.Get())
      throw std::runtime_error("host window order or geometry changed during visibility calculation");
  }
  std::vector<Window> result;
  Region occlusion;
  for (const auto& [address, origin, frame] : snapshot) {
    auto& record = window_record(globals, address);
    if (!record.visible) {
      result.push_back({address, {}, {}, 0, 0});
      continue;
    }
    if (!record.port.IsColor() || !record.port.color.visRgn.Get())
      throw std::invalid_argument("window visibility requires a color window with a visible region");
    const auto& bounds = record.port.color.portRect;
    const int width = bounds.right.Get() - bounds.left.Get();
    const int height = bounds.bottom.Get() - bounds.top.Get();
    Region structure, content;
    if (globals->windowDefinitions.find(address) != globals->windowDefinitions.end()) {
      std::string error;
      if (!classix_window_def_regions(globals, address, origin, structure, content, error))
        throw std::runtime_error("cannot calculate WDEF regions: " + error);
    } else {
      structure = rectangle(frame.left.Get(), frame.top.Get(), frame.right.Get(), frame.bottom.Get());
      content = rectangle(origin.h.Get(), origin.v.Get(),
                          int(origin.h.Get()) + width, int(origin.v.Get()) + height);
    }
    int origin_h, origin_v;
    globals->grafPorts.GetOriginOffset(record.port, origin_h, origin_v);
    const int dh = origin_h - origin.h.Get(), dv = origin_v - origin.v.Get();
    Region exposed = subtract(intersect(content, gray), occlusion);
    result.push_back({address, structure, exposed, dh, dv});
    occlusion = unite(occlusion, structure);
  }
  return result;
}

size_t start_index(const std::vector<Window>& windows, uint32_t address) {
  for (size_t i = 0; i < windows.size(); ++i)
    if (windows[i].address == address) return i;
  throw std::invalid_argument("starting window is not in the Classic window list");
}

void invalidate(Globals* globals, const Window& window, const Region& global_damage) {
  const Region local = offset(global_damage, window.dh, window.dv);
  if (local.bands().empty()) return;
  auto& record = window_record(globals, window.address);
  const auto& bounds = record.port.color.portRect;
  const ClassixInvalidRect window_bounds{bounds.left.Get(), bounds.top.Get(),
                                         bounds.right.Get(), bounds.bottom.Get()};
  for (const auto& band : local.bands())
    for (const auto& span : band.spans)
      classix_invalidate_window(globals->windowInvalidations, window.address, window_bounds,
                               {span.left, band.top, span.right, band.bottom});
  const uint32_t handle = record.updateRgn.Get();
  if (!handle) throw std::invalid_argument("window has no update region");
  classix_write_region(globals, handle, unite(classix_read_region(globals, handle), local));
  globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::InvalidateWindow, window.address);
}

void refresh_window_clip(Globals* globals, ClassixWindowRecord& record) {
  if (!record.port.IsColor()) return;
  const uint32_t clip_handle = record.port.color.clipRgn.Get();
  const uint32_t visible_handle = record.port.color.visRgn.Get();
  if (!clip_handle || !visible_handle) return;
  CGContextRef context = globals->grafPorts.ContextOfGrafPort(record.port);
  if (!context) throw std::runtime_error("window clipping requires a graphics context");
  const CGFloat height = CGBitmapContextGetHeight(context);
  globals->grafPorts.SetClipRects(
      record.port, classix_region_rects(classix_read_region(globals, clip_handle), height),
      classix_region_rects(classix_read_region(globals, visible_handle), height));
}
}

void classix_init_desktop_pattern(Globals* globals) {
  static constexpr uint8_t pattern[8] = {0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55};
  std::memcpy(globals->allocator.ToPointer<void>(0x0a3c), pattern, sizeof(pattern));
  globals->allocator.ToPointer<Common::UInt16>(0x09da)->Set(0xffff);
  globals->allocator.ToPointer<Common::UInt16>(0x09dc)->Set(0xffff);
}

void classix_calc_vis_behind(Globals* globals, PPCVM::MachineState* state) {
  if (!state->r3) return;
  window_record(globals, state->r3);
  const Region damage = classix_read_region(globals, state->r4);
  const auto windows = ordered_windows(globals, gray_region(globals));
  const size_t start = start_index(windows, state->r3);
  for (size_t i = start; i < windows.size(); ++i) {
    const auto& item = windows[i];
    if (!window_record(globals, item.address).visible) {
      auto& record = window_record(globals, item.address);
      classix_write_region(globals, record.port.color.visRgn.Get(), {});
      refresh_window_clip(globals, record);
      continue;
    }
    if (i != start && intersect(item.structure, damage).bands().empty()) continue;
    auto& record = window_record(globals, item.address);
    classix_write_region(globals, record.port.color.visRgn.Get(),
                         offset(item.exposed, item.dh, item.dv));
    refresh_window_clip(globals, record);
  }
}

void classix_recompute_window_visibility(Globals* globals, bool invalidate_exposed,
                                         uint32_t skip_invalidation) {
  const auto windows = ordered_windows(globals, gray_region(globals));
  if (windows.empty()) return;

  std::vector<Region> previous;
  if (invalidate_exposed) {
    previous.reserve(windows.size());
    for (const auto& window : windows)
      previous.push_back(classix_read_region(
          globals, window_record(globals, window.address).port.color.visRgn.Get()));
  }
  PPCVM::MachineState state{};
  state.r3 = windows.front().address;
  state.r4 = globals->allocator.ToPointer<Common::UInt32>(0x09ee)->Get();
  classix_calc_vis_behind(globals, &state);
  if (invalidate_exposed) {
    for (size_t i = 0; i < windows.size(); ++i) {
      const auto& window = windows[i];
      if (window.address == skip_invalidation) continue;
      const Region current = classix_read_region(
          globals, window_record(globals, window.address).port.color.visRgn.Get());
      const Region exposed = subtract(current, previous[i]);
      if (!exposed.bands().empty())
        invalidate(globals, window, offset(exposed, -window.dh, -window.dv));
    }
  }
}

void classix_invalidate_window_content(Globals* globals, uint32_t address) {
  const auto windows = ordered_windows(globals, gray_region(globals));
  const auto& window = windows.at(start_index(windows, address));
  const auto& record = window_record(globals, address);
  const auto& bounds = record.port.color.portRect;
  const Region local = rectangle(bounds.left.Get(), bounds.top.Get(),
                                 bounds.right.Get(), bounds.bottom.Get());
  invalidate(globals, window, offset(local, -window.dh, -window.dv));
}

void classix_draw_grow_icon(Globals* globals, uint32_t address) {
  auto& record = window_record(globals, address);
  const auto proc = globals->windowProcIDs.find(address);
  if (proc == globals->windowProcIDs.end())
    throw std::runtime_error("DrawGrowIcon requires a window definition");
  if (!classix_window_has_grow_box(proc->second)) return;
  auto& port = record.port;
  CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
  if (!context) throw std::runtime_error("DrawGrowIcon requires a window context");
  const auto& bounds = port.color.portRect;
  const int width = bounds.right.Get() - bounds.left.Get();
  const int height = bounds.bottom.Get() - bounds.top.Get();
  if (width <= 0 || height <= 0) return;
  const CGFloat right = bounds.right.Get();
  const CGFloat bottom = CGBitmapContextGetHeight(context) - bounds.bottom.Get();
  const CGRect box = CGRectMake(std::max<int>(bounds.left.Get(), right - 15), bottom,
      std::min(width, 15), std::min(height, 15));
  CGContextSaveGState(context);
  CGContextClipToRect(context, box);
  CGContextSetShouldAntialias(context, false);
  CGContextSetRGBFillColor(context, 1, 1, 1, 1);
  CGContextFillRect(context, box);
  CGContextSetRGBFillColor(context, 0, 0, 0, 1);
  CGContextFillRect(context, CGRectMake(CGRectGetMinX(box), CGRectGetMinY(box),
                                        1, CGRectGetHeight(box)));
  CGContextFillRect(context, CGRectMake(CGRectGetMinX(box), CGRectGetMaxY(box) - 1,
                                        CGRectGetWidth(box), 1));
  for (int offset = 3; offset <= 9; offset += 3)
    for (int i = 0; i < offset; ++i)
      CGContextFillRect(context, CGRectMake(right - offset + i - 1, bottom + i + 1, 1, 1));
  CGContextRestoreGState(context);
  if (!globals->grafPorts.UpdateRegion(port, box))
    globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetDirtyRect, address,
        globals->grafPorts.SurfaceRect(port, box));
}

void classix_paint_behind(Globals* globals, PPCVM::MachineState* state) {
  Region damage = classix_read_region(globals, state->r4);
  if (state->r3) window_record(globals, state->r3);
  if (globals->allocator.ToPointer<Common::UInt32>(0x0a6c)->Get() ||
      globals->allocator.ToPointer<Common::UInt32>(0x0cd8)->Get())
    throw std::runtime_error("PaintBehind does not support desktop drawing hooks");
  damage = intersect(damage, gray_region(globals));
  const auto& screen = globals->screenBits.bounds;
  damage = intersect(damage, rectangle(screen.left.Get(), screen.top.Get(),
                                       screen.right.Get(), screen.bottom.Get()));
  if (globals->windowManagerPortAddress) {
    auto& port = *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(
        globals->windowManagerPortAddress);
    int h, v;
    globals->grafPorts.GetOriginOffset(port, h, v);
    if (h || v) throw std::runtime_error("PaintBehind does not support a shifted window manager port");
    if (port.gray.clipRgn.Get()) damage = intersect(damage, classix_read_region(globals, port.gray.clipRgn.Get()));
    if (port.gray.visRgn.Get()) damage = intersect(damage, classix_read_region(globals, port.gray.visRgn.Get()));
  }
  const auto windows = ordered_windows(globals, gray_region(globals));
  const size_t start = state->r3 ? start_index(windows, state->r3) : windows.size();
  const bool save_update = globals->allocator.ToPointer<Common::UInt16>(0x09da)->Get() != 0;
  for (size_t i = start; i < windows.size(); ++i) {
    const auto& item = windows[i];
    if (intersect(damage, item.structure).bands().empty()) continue;
    globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::RedrawWindowFrame, item.address);
    if (save_update) invalidate(globals, item, intersect(damage, item.exposed));
  }
  for (const auto& window : windows) damage = subtract(damage, window.structure);
  if (!damage.bands().empty()) {
    auto& port = globals->grafPorts.GetScreenPort();
    CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
    if (!context) throw std::runtime_error("PaintBehind requires a screen context");
    CGContextFlush(context);
    IOSurfaceRef surface = IOSurfaceLookup(globals->grafPorts.SurfaceOfGrafPort(port));
    if (!surface) throw std::runtime_error("PaintBehind cannot access the screen surface");
    const IOReturn locked = IOSurfaceLock(surface, 0, nullptr);
    if (locked != kIOReturnSuccess) {
      CFRelease(surface);
      throw std::runtime_error("PaintBehind cannot lock the screen surface");
    }
    auto* pixels = static_cast<uint8_t*>(IOSurfaceGetBaseAddress(surface));
    const size_t stride = IOSurfaceGetBytesPerRow(surface);
    const auto* pattern = globals->allocator.ToPointer<const uint8_t>(0x0a3c);
    for (const auto& band : damage.bands())
      for (int y = band.top; y < band.bottom; ++y)
        for (const auto& span : band.spans)
          for (int x = span.left; x < span.right; ++x) {
            uint8_t* pixel = pixels + (y - screen.top.Get()) * stride +
                             (x - screen.left.Get()) * 4;
            const uint8_t color = (pattern[y & 7] & (0x80 >> (x & 7))) ? 0 : 255;
            pixel[0] = pixel[1] = pixel[2] = pixel[3] = color;
          }
    const IOReturn unlocked = IOSurfaceUnlock(surface, 0, nullptr);
    CFRelease(surface);
    if (unlocked != kIOReturnSuccess)
      throw std::runtime_error("PaintBehind cannot unlock the screen surface");
  }
  globals->allocator.ToPointer<Common::UInt16>(0x09da)->Set(0xffff);
  globals->allocator.ToPointer<Common::UInt16>(0x09dc)->Set(0xffff);
}
