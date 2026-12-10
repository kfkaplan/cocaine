#include "kernel/classix_region.h"

#include "InterfaceLib.h"
#include "kernel/classic_region.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using InterfaceLib::Globals;
using InterfaceLib::UGrafPort;
using classic_region::Band;
using classic_region::Region;

struct Edge {
  Common::SInt16 x, top, bottom;
};

struct Recording {
  Common::UInt32 count;
};
constexpr size_t header_size = sizeof(Recording);
static_assert(sizeof(Edge) == 6);

const Edge* recording_edges(const Recording& rec) {
  return reinterpret_cast<const Edge*>(reinterpret_cast<const uint8_t*>(&rec) + header_size);
}

uint32_t saved(UGrafPort& port) {
  return port.IsColor() ? port.color.rgnSave.Get() : port.gray.rgnSave.Get();
}

void set_saved(UGrafPort& port, uint32_t value) {
  if (port.IsColor()) port.color.rgnSave.Set(value);
  else port.gray.rgnSave.Set(value);
}

int16_t visibility(UGrafPort& port) {
  return port.IsColor() ? port.color.pnVis.Get() : port.gray.pnVis.Get();
}

void set_visibility(UGrafPort& port, int16_t value) {
  if (port.IsColor()) port.color.pnVis = value;
  else port.gray.pnVis = value;
}

void require_range(Globals* globals, uint32_t address, size_t size, const char* message) {
  if (!address || !globals->allocator.IsGuestMemoryAccessible(address, size))
    throw std::invalid_argument(message);
  const auto details = globals->allocator.GetDetails(address);
  if (!details) throw std::invalid_argument(message);
  const size_t offset = globals->allocator.GetAllocationOffset(address);
  if (offset > details->Size() || size > details->Size() - offset)
    throw std::invalid_argument(message);
}

uint32_t target(Globals* globals, uint32_t handle) {
  require_range(globals, handle, 4, "invalid QuickDraw region handle");
  return globals->allocator.ToPointer<Common::UInt32>(handle)->Get();
}

void replace_data(Globals* globals, uint32_t handle, const uint8_t* bytes, size_t size) {
  auto& allocator = globals->allocator;
  const uint32_t old = target(globals, handle);
  require_range(globals, old, 1, "invalid QuickDraw handle target");
  const auto details = allocator.GetDetails(old);
  if (!details) throw std::invalid_argument("unallocated QuickDraw handle target");
  const uint32_t offset = allocator.GetAllocationOffset(old);
  const uint32_t handleBase = handle - allocator.GetAllocationOffset(handle);
  if (offset == 0 && old == handleBase)
    throw std::invalid_argument("QuickDraw handle overlaps its data");
  auto* replacement = allocator.Allocate("QuickDraw region data", size);
  std::memcpy(replacement, bytes, size);
  const uint32_t replacementAddress = allocator.ToIntPtr(replacement);
  allocator.ToPointer<Common::UInt32>(handle)->Set(replacementAddress);
  if (offset == 0) {
    for (auto& [window, allocations] : globals->windowRegionAllocations)
      for (uint32_t& address : allocations)
        if (address == old) address = replacementAddress;
    for (auto& [port, allocations] : globals->colorPortAllocations)
      for (uint32_t& address : allocations)
        if (address == old) address = replacementAddress;
    for (auto& [port, allocations] : globals->grayPortAllocations)
      for (uint32_t& address : allocations)
        if (address == old) address = replacementAddress;
  }
  if (offset == 0) allocator.Deallocate(allocator.ToPointer<void>(old));
}

Region read_region(Globals* globals, uint32_t handle) {
  const uint32_t address = target(globals, handle);
  require_range(globals, address, 2, "invalid QuickDraw region data");
  const auto* data = globals->allocator.ToPointer<const uint8_t>(address);
  const size_t size = (size_t(data[0]) << 8) | data[1];
  require_range(globals, address, size, "truncated QuickDraw region");
  Region region;
  std::string error;
  if (!classic_region::decode({data, size}, region, &error))
    throw std::invalid_argument("invalid QuickDraw region: " + error);
  return region;
}

void write_region(Globals* globals, uint32_t handle, const Region& region) {
  std::vector<uint8_t> bytes;
  std::string error;
  if (!classic_region::encode(region, bytes, &error))
    throw std::runtime_error("cannot encode QuickDraw region: " + error);
  replace_data(globals, handle, bytes.data(), bytes.size());
}

Region rectangle(int16_t left, int16_t top, int16_t right, int16_t bottom) {
  Region result;
  if (left < right && top < bottom) {
    const Band band{top, bottom, {{left, right}}};
    std::string error;
    if (!classic_region::make_region(std::span<const Band>(&band, 1), result, &error))
      throw std::runtime_error("cannot construct QuickDraw region: " + error);
  }
  return result;
}

const InterfaceLib::Rect& read_rect(Globals* globals, uint32_t address) {
  require_range(globals, address, sizeof(InterfaceLib::Rect), "invalid QuickDraw rectangle");
  return *globals->allocator.ToPointer<InterfaceLib::Rect>(address);
}

const Recording* recording(Globals* globals, uint32_t handle) {
  const uint32_t address = target(globals, handle);
  require_range(globals, address, header_size, "invalid QuickDraw region recording");
  auto* rec = globals->allocator.ToPointer<const Recording>(address);
  const size_t count = rec->count.Get();
  if (count > classic_region::max_spans)
    throw std::invalid_argument("invalid QuickDraw region recording size");
  require_range(globals, address, header_size + count * sizeof(Edge),
                "invalid QuickDraw region recording size");
  return rec;
}

void append_edges(Globals* globals, uint32_t handle, const std::vector<Edge>& edges) {
  if (edges.empty()) return;
  const Recording* rec = recording(globals, handle);
  const size_t count = rec->count.Get();
  if (edges.size() > classic_region::max_spans - count)
    throw std::runtime_error("QuickDraw region recording is too complex");
  const size_t size = header_size + (count + edges.size()) * sizeof(Edge);
  std::vector<uint8_t> bytes(size);
  std::memcpy(bytes.data(), rec, header_size + count * sizeof(Edge));
  std::memcpy(bytes.data() + header_size + count * sizeof(Edge),
              edges.data(), edges.size() * sizeof(Edge));
  reinterpret_cast<Recording*>(bytes.data())->count.Set(count + edges.size());
  replace_data(globals, handle, bytes.data(), bytes.size());
}

Edge edge(int16_t x, int16_t top, int16_t bottom) {
  Edge result{};
  result.x = x;
  result.top = top;
  result.bottom = bottom;
  return result;
}

Region finish_recording(const Recording& rec) {
  struct Event { int16_t y, x; };
  std::vector<Event> events;
  const size_t count = rec.count.Get();
  const Edge* edges = recording_edges(rec);
  events.reserve(count * 2);
  for (size_t i = 0; i < count; ++i) {
    const int16_t top = edges[i].top.Get(), bottom = edges[i].bottom.Get();
    if (top >= bottom) throw std::invalid_argument("invalid QuickDraw recording edge");
    events.push_back({top, edges[i].x.Get()});
    events.push_back({bottom, edges[i].x.Get()});
  }
  std::sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
    return a.y < b.y || (a.y == b.y && a.x < b.x);
  });
  std::map<int16_t, bool> active;
  std::vector<Band> bands;
  size_t total_spans = 0;
  for (size_t i = 0; i < events.size();) {
    const int16_t top = events[i].y;
    do {
      const auto [it, inserted] = active.emplace(events[i].x, true);
      if (!inserted) active.erase(it);
      ++i;
    } while (i < events.size() && events[i].y == top);
    if (i == events.size()) break;
    std::vector<int16_t> xs;
    for (const auto& [x, unused] : active) xs.push_back(x);
    if (xs.size() % 2)
      throw std::runtime_error("QuickDraw region contains an unclosed outline");
    Band band{top, events[i].y, {}};
    for (size_t j = 0; j < xs.size(); j += 2)
      band.spans.push_back({xs[j], xs[j + 1]});
    if (!band.spans.empty()) {
      if (bands.size() >= classic_region::max_bands ||
          band.spans.size() > classic_region::max_spans - total_spans)
        throw std::runtime_error("QuickDraw region recording is too complex");
      total_spans += band.spans.size();
      bands.push_back(std::move(band));
    }
  }
  if (!active.empty())
    throw std::runtime_error("QuickDraw region contains an unclosed outline");
  Region result;
  std::string error;
  if (!classic_region::make_region(bands, result, &error))
    throw std::runtime_error("cannot construct QuickDraw recording: " + error);
  return result;
}
}  // namespace

classic_region::Region classix_read_region(Globals* globals, uint32_t handle) {
  return read_region(globals, handle);
}

void classix_write_region(Globals* globals, uint32_t handle, const Region& region) {
  write_region(globals, handle, region);
}

std::vector<CGRect> classix_region_rects(const Region& region, CGFloat context_height) {
  std::vector<CGRect> result;
  for (const auto& band : region.bands())
    for (const auto& span : band.spans)
      result.push_back(CGRectMake(span.left, context_height - band.bottom,
                                  span.right - span.left, band.bottom - band.top));
  return result;
}

void classix_bitmap_to_region(Globals* globals, PPCVM::MachineState* state) {
  constexpr int32_t param_err = -50, mem_full_err = -108, region_too_big = -147;
  int32_t result = param_err;
  try {
    auto& allocator = globals->allocator;
    const uint32_t handle = state->r3;
    InterfaceLib::BitMap bitmap{};
    if (allocator.ReadGuestMemory(state->r4, &bitmap, sizeof(bitmap))) {
      const uint32_t data = target(globals, handle);
      require_range(globals, data, 1, "invalid QuickDraw region data");
      Region region;
      const uint32_t base = bitmap.baseAddr.Get();
      const auto status = classic_region::from_bitmap(
          static_cast<uint16_t>(bitmap.rowBytes.Get()), bitmap.bounds.top.Get(),
          bitmap.bounds.left.Get(), bitmap.bounds.bottom.Get(), bitmap.bounds.right.Get(),
          [&](size_t offset, std::span<uint8_t> row) {
            const uint64_t address = uint64_t(base) + offset;
            return base && address + row.size() <= uint64_t(UINT32_MAX) + 1 &&
                   allocator.ReadGuestMemory(static_cast<uint32_t>(address), row.data(),
                                             row.size());
          }, region);
      if (status == classic_region::BitmapResult::too_complex) result = region_too_big;
      else if (status == classic_region::BitmapResult::ok) {
        std::vector<uint8_t> bytes;
        if (!classic_region::encode(region, bytes)) result = region_too_big;
        else {
          replace_data(globals, handle, bytes.data(), bytes.size());
          result = 0;
        }
      }
    }
  } catch (const std::bad_alloc&) {
    result = mem_full_err;
  } catch (const std::invalid_argument&) {
    result = param_err;
  }
  state->r3 = static_cast<uint32_t>(result);
}

bool classix_region_pen_visible(UGrafPort& port) { return visibility(port) >= 0; }

void classix_region_hide_pen(Globals* globals, PPCVM::MachineState*) {
  auto& port = globals->grafPorts.GetCurrentPort();
  set_visibility(port, static_cast<int16_t>(static_cast<uint16_t>(visibility(port)) - 1));
}

void classix_region_show_pen(Globals* globals, PPCVM::MachineState*) {
  auto& port = globals->grafPorts.GetCurrentPort();
  set_visibility(port, static_cast<int16_t>(static_cast<uint16_t>(visibility(port)) + 1));
}

void classix_region_open(Globals* globals, PPCVM::MachineState*) {
  auto& port = globals->grafPorts.GetCurrentPort();
  if (saved(port) || (port.IsColor() ? port.color.polySave.Get() : port.gray.polySave.Get()))
    throw std::runtime_error("OpenRgn cannot nest region or polygon recording");
  auto* data = globals->allocator.Allocate("QuickDraw region recording", header_size);
  struct AllocationGuard {
    Globals* globals;
    void* data;
    ~AllocationGuard() { if (data) globals->allocator.Deallocate(data); }
  } guard{globals, data};
  std::memset(data, 0, header_size);
  auto* handle = globals->allocator.Allocate<Common::UInt32>("QuickDraw recording handle");
  handle->Set(globals->allocator.ToIntPtr(data));
  set_saved(port, globals->allocator.ToIntPtr(handle));
  guard.data = nullptr;
  classix_region_hide_pen(globals, nullptr);
}

void classix_region_close(Globals* globals, PPCVM::MachineState* state) {
  auto& port = globals->grafPorts.GetCurrentPort();
  const uint32_t handle = saved(port);
  if (!handle) throw std::runtime_error("CloseRgn without OpenRgn");
  const Region result = finish_recording(*recording(globals, handle));
  write_region(globals, state->r3, result);
  const uint32_t data = target(globals, handle);
  set_saved(port, 0);
  globals->allocator.Deallocate(globals->allocator.ToPointer<void>(data));
  globals->allocator.Deallocate(globals->allocator.ToPointer<void>(handle));
  classix_region_show_pen(globals, nullptr);
}

void classix_init_gray_region(Globals* globals) {
  if (!globals->quickdrawGlobalsAddress)
    throw std::runtime_error("InitWindows requires initialized QuickDraw");
  auto& allocator = globals->allocator;
  auto* lowmem = allocator.ToPointer<Common::UInt32>(0x09ee);
  uint32_t handle = lowmem->Get();
  if (!handle) {
    auto* data = allocator.Allocate<InterfaceLib::MacRegion>("Window Manager gray region");
    struct AllocationGuard {
      Globals* globals;
      void* data;
      ~AllocationGuard() { if (data) globals->allocator.Deallocate(data); }
    } guard{globals, data};
    std::memset(data, 0, sizeof(*data));
    data->rgnSize = sizeof(*data);
    auto* newHandle = allocator.Allocate<Common::UInt32>("Window Manager gray region handle");
    newHandle->Set(allocator.ToIntPtr(data));
    handle = allocator.ToIntPtr(newHandle);
    lowmem->Set(handle);
    guard.data = nullptr;
  }
  const auto& bounds = globals->screenBits.bounds;
  const int height = std::max<int>(0, allocator.ToPointer<Common::SInt16>(0x0baa)->Get());
  const int16_t top = static_cast<int16_t>(
      std::min<int>(bounds.bottom.Get(), int(bounds.top.Get()) + height));
  write_region(globals, handle,
               rectangle(bounds.left.Get(), top, bounds.right.Get(), bounds.bottom.Get()));
}

void classix_get_gray_region(Globals* globals, PPCVM::MachineState* state) {
  auto* lowmem = globals->allocator.ToPointer<Common::UInt32>(0x09ee);
  if (!lowmem->Get() && globals->quickdrawGlobalsAddress)
    classix_init_gray_region(globals);
  state->r3 = lowmem->Get();
}

bool classix_region_record_line(Globals* globals, UGrafPort& port,
                               int16_t x1, int16_t y1, int16_t x2, int16_t y2) {
  const uint32_t handle = saved(port);
  if (!handle) return false;
  if (y1 != y2 && x1 != x2)
    throw std::runtime_error("QuickDraw region recording of diagonal lines is unsupported");
  if (y1 != y2)
    append_edges(globals, handle, {edge(x1, std::min(y1, y2), std::max(y1, y2))});
  return true;
}

bool classix_region_record_rect(Globals* globals, UGrafPort& port,
                               const InterfaceLib::Rect& rect) {
  const uint32_t handle = saved(port);
  if (!handle) return false;
  const int16_t left = rect.left.Get(), right = rect.right.Get();
  const int16_t top = rect.top.Get(), bottom = rect.bottom.Get();
  if (left < right && top < bottom)
    append_edges(globals, handle, {edge(left, top, bottom), edge(right, top, bottom)});
  return true;
}

void classix_region_call(Globals* globals, PPCVM::MachineState* state, const char* name) {
  const std::string op(name);
  auto& allocator = globals->allocator;
  if (op == "DisposeRgn") {
    if (!state->r3) return;
    const uint32_t data = target(globals, state->r3);
    require_range(globals, data, 1, "invalid QuickDraw region data");
    if (allocator.GetAllocationOffset(state->r3) != 0 ||
        (allocator.GetAllocationOffset(data) == 0 && data == state->r3))
      throw std::invalid_argument("invalid QuickDraw region allocation");
    if (allocator.GetAllocationOffset(data) == 0)
      allocator.Deallocate(allocator.ToPointer<void>(data));
    allocator.Deallocate(allocator.ToPointer<void>(state->r3));
  } else if (op == "SetEmptyRgn") {
    write_region(globals, state->r3, Region{});
  } else if (op == "SetRectRgn") {
    write_region(globals, state->r3,
        rectangle(state->r4, state->r5, state->r6, state->r7));
  } else if (op == "RectRgn") {
    const auto& r = read_rect(globals, state->r4);
    write_region(globals, state->r3, rectangle(r.left, r.top, r.right, r.bottom));
  } else if (op == "CopyRgn") {
    write_region(globals, state->r4, read_region(globals, state->r3));
  } else if (op == "EmptyRgn") {
    state->r3 = read_region(globals, state->r3).bands().empty();
  } else if (op == "EqualRgn") {
    state->r3 = read_region(globals, state->r3).bands() ==
                read_region(globals, state->r4).bands();
  } else if (op == "PtInRgn") {
    const auto point = InterfaceLib::Point::FromWord(state->r3);
    state->r3 = classic_region::contains_point(read_region(globals, state->r4),
                                              point.h, point.v);
  } else if (op == "RectInRgn") {
    const auto& r = read_rect(globals, state->r3);
    state->r3 = classic_region::intersects_rect(read_region(globals, state->r4),
                                                r.top, r.left, r.bottom, r.right);
  } else if (op == "OffsetRgn") {
    const Region source = read_region(globals, state->r3);
    Region result;
    std::string error;
    if (!classic_region::offset_pinned(source, static_cast<int16_t>(state->r4),
                                       static_cast<int16_t>(state->r5), result, &error))
      throw std::runtime_error("cannot offset QuickDraw region: " + error);
    write_region(globals, state->r3, result);
  } else {
    const Region a = read_region(globals, state->r3);
    const Region b = read_region(globals, state->r4);
    Region result;
    std::string error;
    bool ok;
    if (op == "SectRgn") ok = classic_region::intersect(a, b, result, &error);
    else if (op == "UnionRgn") ok = classic_region::unite(a, b, result, &error);
    else if (op == "DiffRgn") ok = classic_region::subtract(a, b, result, &error);
    else if (op == "XorRgn") ok = classic_region::exclusive_or(a, b, result, &error);
    else throw std::logic_error("unknown QuickDraw region operation: " + op);
    if (!ok) throw std::runtime_error("cannot combine QuickDraw regions: " + error);
    write_region(globals, state->r5, result);
  }
}
