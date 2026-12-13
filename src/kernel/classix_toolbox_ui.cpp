#include "kernel/classix_toolbox_internal.h"

#include "kernel/classix_control_record.h"
#include "kernel/classix_dialog.h"
#include "kernel/classix_dialog_text.h"
#include "kernel/classix_region.h"
#include "kernel/classix_scrollbar.h"
#include "kernel/classix_window_def.h"
#include "kernel/classix_window_manager.h"
#include "kernel/classix_window_record.h"
#include "macho/classic.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

InterfaceLib::UGrafPort* classix_allocate_dialog_port(
    InterfaceLib::Globals*, const InterfaceLib::Rect&, const std::string&);
void classix_dispose_dialog_controls(InterfaceLib::Globals*, uint32_t);

namespace {
using namespace classix_tb;
using Region = classic_region::Region;

constexpr int16_t kHelpManagerNotInited = -850;
constexpr uint32_t kMouseDown = 1;
constexpr uint32_t kUpdateEvent = 6;
constexpr uint32_t kWindowUpdateOffset = offsetof(ClassixWindowRecord, updateRgn);
constexpr uint32_t kDialogItemsOffset = sizeof(ClassixWindowRecord);


std::unordered_map<uint32_t, std::string> window_titles;
std::unordered_map<uint32_t, std::string> control_titles;
std::unordered_map<uint32_t, uint16_t> control_variants;
std::unordered_map<uint32_t, QRect> zoomed_windows;
std::unordered_map<uint32_t, uint32_t> zoom_origins;

InterfaceLib::UGrafPort* window_port(Globals* globals, uint32_t window) {
  return valid(globals, window, sizeof(InterfaceLib::UGrafPort))
             ? globals->allocator.ToPointer<InterfaceLib::UGrafPort>(window)
             : nullptr;
}
ClassixControlRecord* control_record(Globals* globals, uint32_t control) {
  return classix_control_record(globals, control);
}

uint32_t window_handle(Globals* globals, uint32_t window, uint32_t offset) {
  return valid(globals, window + offset, 4) ? r32(globals, window + offset) : 0;
}

Region rect_region(const QRect& rect) {
  classic_region::Span span{rect.left, rect.right};
  classic_region::Band band{rect.top, rect.bottom, {span}};
  Region region;
  classic_region::make_region({&band, 1}, region);
  return region;
}

void update_pending(Globals* globals, uint32_t window, const Region& region) {
  classix_write_region(globals, window_handle(globals, window, kWindowUpdateOffset), region);
  ClassixInvalidRegion pending{};
  bool first = true;
  for (const auto& band : region.bands()) {
    for (const auto& span : band.spans) {
      const ClassixInvalidRect rect{span.left, band.top, span.right, band.bottom};
      if (first) {
        pending.bounds = rect;
        first = false;
      } else {
        pending.bounds.left = std::min(pending.bounds.left, rect.left);
        pending.bounds.top = std::min(pending.bounds.top, rect.top);
        pending.bounds.right = std::max(pending.bounds.right, rect.right);
        pending.bounds.bottom = std::max(pending.bounds.bottom, rect.bottom);
      }
      pending.rectangles.push_back(rect);
    }
  }
  if (first) globals->windowInvalidations.erase(window);
  else globals->windowInvalidations[window] = std::move(pending);
}

void invalidate_region(Globals* globals, uint32_t window, const Region& region) {
  const uint32_t handle = window_handle(globals, window, kWindowUpdateOffset);
  if (!handle) return;
  Region combined;
  classic_region::unite(classix_read_region(globals, handle), region, combined);
  update_pending(globals, window, combined);
  globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::InvalidateWindow, window);
}

void validate_region(Globals* globals, uint32_t window, const Region& region) {
  const uint32_t handle = window_handle(globals, window, kWindowUpdateOffset);
  if (!handle) return;
  Region remaining;
  classic_region::subtract(classix_read_region(globals, handle), region, remaining);
  update_pending(globals, window, remaining);
}

uint32_t current_window(Globals* globals) {
  const uint32_t port = current_port_address(globals);
  return globals->windowRegionAllocations.count(port) ? port : 0;
}

uint32_t stack_argument(Globals* globals, State* state, unsigned index) {
  // PPC parameters beyond r3-r10 follow the eight register home slots.
  const uint64_t address = uint64_t(state->r1) + 56 + uint64_t(index) * 4;
  return address <= UINT32_MAX && valid(globals, uint32_t(address), 4)
      ? r32(globals, uint32_t(address)) : 0;
}

InterfaceLib::Point local_mouse(Globals* globals, State* state) {
  Scratch point(globals, 4);
  call(InterfaceLib_GetMouse, globals, state, {point.address()});
  InterfaceLib::Point result{};
  result.v = static_cast<int16_t>(r16(globals, point.address()));
  result.h = static_cast<int16_t>(r16(globals, point.address() + 2));
  return result;
}

InterfaceLib::Point to_local(Globals* globals, State* state, uint32_t window,
                             uint32_t packed) {
  InterfaceLib::Point point{};
  point.v = point_v(packed);
  point.h = point_h(packed);
  if (auto* port = window_port(globals, window)) {
    auto& previous = current_port(globals);
    globals->grafPorts.SetCurrentPort(*port);
    Scratch storage(globals, sizeof(point));
    std::memcpy(ptr(globals, storage.address()), &point, sizeof(point));
    call(InterfaceLib_GlobalToLocal, globals, state, {storage.address()});
    std::memcpy(&point, ptr(globals, storage.address()), sizeof(point));
    globals->grafPorts.SetCurrentPort(previous);
  }
  return point;
}

InterfaceLib::Point mouse_in_window(Globals* globals, State* state, uint32_t window) {
  auto* port = window_port(globals, window);
  if (!port) return {};
  auto& previous = current_port(globals);
  globals->grafPorts.SetCurrentPort(*port);
  InterfaceLib::Point point = local_mouse(globals, state);
  globals->grafPorts.SetCurrentPort(previous);
  return point;
}

InterfaceLib::Point track_mouse(Globals* globals, State* state, uint32_t window,
                                uint32_t start) {
  InterfaceLib::Point point = to_local(globals, state, window, start);
  while (call(InterfaceLib_StillDown, globals, state) != 0)
    point = mouse_in_window(globals, state, window);
  return mouse_in_window(globals, state, window);
}

struct WindowHit { uint32_t window; uint32_t part; };
WindowHit window_hit(Globals* globals, State* state, uint32_t point) {
  Scratch output(globals, 4);
  State find = *state;
  find.r3 = point;
  find.r4 = output.address();
  InterfaceLib_FindWindow(globals, &find);
  return {r32(globals, output.address()), find.r3};
}

uint32_t mouse_global(Globals* globals, State* state, uint32_t window) {
  auto* port = window_port(globals, window);
  if (!port) return 0;
  auto& previous = current_port(globals);
  globals->grafPorts.SetCurrentPort(*port);
  const auto point = local_mouse(globals, state);
  Scratch storage(globals, 4);
  std::memcpy(ptr(globals, storage.address()), &point, sizeof(point));
  call(InterfaceLib_LocalToGlobal, globals, state, {storage.address()});
  const uint32_t packed = r32(globals, storage.address());
  globals->grafPorts.SetCurrentPort(previous);
  return packed;
}

bool track_window_part(Globals* globals, State* state, uint32_t window,
                       uint32_t start, uint32_t part) {
  const auto initial = window_hit(globals, state, start);
  if (initial.window != window || initial.part != part) return false;
  uint32_t point = start;
  while (call(InterfaceLib_StillDown, globals, state) != 0)
    point = mouse_global(globals, state, window);
  const auto final = window_hit(globals, state, point);
  return final.window == window && final.part == part;
}

bool control_visible(const ClassixControlRecord& control) {
  return control.visible != 0;
}

struct DitlItem {
  size_t offset;
  uint8_t type;
  bool enabled;
  QRect bounds;
  std::string text;
};

bool parse_ditl(Globals* globals, State* state, uint32_t handle, std::vector<uint8_t>& bytes,
                std::vector<DitlItem>& items) {
  const uint32_t data = deref(globals, handle);
  const uint32_t size = handle_size(globals, state, handle);
  if (!valid(globals, data, size) || size < 2) return false;
  bytes.assign(ptr(globals, data), ptr(globals, data) + size);
  const int count = static_cast<int16_t>(r16(globals, data)) + 1;
  if (count < 0) return false;
  size_t offset = 2;
  for (int i = 0; i < count; ++i) {
    if (offset > size || size - offset < 14) return false;
    const uint8_t raw_type = bytes[offset + 12];
    const uint8_t type = raw_type & 0x7f;
    const size_t length = bytes[offset + 13];
    const size_t item_size = 14 + length + (length & 1);
    if (item_size > size - offset) return false;
    DitlItem item{offset, type, (raw_type & 0x80) == 0,
                  {s16(globals, data + offset + 4), s16(globals, data + offset + 2),
                   s16(globals, data + offset + 8), s16(globals, data + offset + 6)},
                  std::string(reinterpret_cast<const char*>(bytes.data() + offset + 14), length)};
    items.push_back(std::move(item));
    offset += item_size;
  }
  return true;
}

void instantiate_ditl_item(Globals* globals, State* state, uint32_t window,
                           uint32_t ditl_data, const DitlItem& item) {
  const uint32_t address = ditl_data + static_cast<uint32_t>(item.offset);
  if (item.type >= 4 && item.type <= 6) {
    State control{};
    control.r3 = window;
    control.r4 = address + 4;
    control.r5 = address + 13;
    control.r6 = 0;
    control.r7 = 0;
    control.r8 = 0;
    control.r9 = 1;
    control.r10 = item.type - 4;
    classix_new_control(globals, &control, 0);
    if (auto* record = control_record(globals, control.r3)) record->visible = 1;
    control_titles[control.r3] = item.text;
    control_variants[control.r3] = static_cast<uint16_t>(item.type - 4);
    w32(globals, address, control.r3);
    if (globals->uiChannel) {
      const auto bounds = *globals->allocator.ToPointer<InterfaceLib::Rect>(address + 4);
      globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::CreateControl,
          window, static_cast<InterfaceLib::Control::Type>(item.type), item.enabled,
          bounds, item.text);
    }
  } else if (item.type == 8 || item.type == 16) {
    auto* text = globals->allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
        "Dialog item text", item.text.size());
    if (!item.text.empty()) std::memcpy(text + 1, item.text.data(), item.text.size());
    text->Set(globals->allocator.ToIntPtr(text + 1));
    const uint32_t handle = globals->allocator.ToIntPtr(text);
    w32(globals, address, handle);
    globals->dialogTextItems.emplace(handle,
        InterfaceLib::Globals::DialogTextItem{window, 0});
    if (globals->uiChannel) {
      const auto bounds = *globals->allocator.ToPointer<InterfaceLib::Rect>(address + 4);
      globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::CreateControl,
          window, static_cast<InterfaceLib::Control::Type>(item.type), item.enabled,
          bounds, item.text);
      globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::DialogItemText,
          window, handle, true, item.text);
    }
  } else if (item.type == 32 || item.type == 64) {
    const uint32_t type = item.type == 32 ? 0x49434f4e : 0x50494354;
    w32(globals, address, call(InterfaceLib_GetResource, globals, state,
                                {type, r16(globals, address + 14)}));
  } else {
    w32(globals, address, 0);
  }
}

uint32_t create_dialog(Globals* globals, State* state, uint32_t storage,
                       uint32_t bounds_address, uint32_t title_address, bool visible,
                       int16_t proc_id, uint32_t behind, bool go_away,
                       uint32_t refcon, uint32_t ditl_handle) {
  if (!valid(globals, bounds_address, 8) ||
      (ditl_handle && !valid(globals, ditl_handle, 4))) return 0;
  const QRect bounds = read_rect(globals, bounds_address);
  if (bounds.empty()) return 0;
  std::vector<uint8_t> ditl_bytes;
  std::vector<DitlItem> items;
  uint32_t item_list_address = 0;
  if (ditl_handle) {
    if (!parse_ditl(globals, state, ditl_handle, ditl_bytes, items)) return 0;
    auto* item_list = globals->allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
        "Dialog item list", ditl_bytes.size());
    std::memcpy(item_list + 1, ditl_bytes.data(), ditl_bytes.size());
    item_list->Set(globals->allocator.ToIntPtr(item_list + 1));
    item_list_address = globals->allocator.ToIntPtr(item_list);
  }

  const std::string title = pstring(globals, title_address);
  uint32_t window = storage;
  if (!window) {
    InterfaceLib::Rect rect{};
    std::memcpy(&rect, ptr(globals, bounds_address), sizeof(rect));
    window = globals->allocator.ToIntPtr(classix_allocate_dialog_port(globals, rect, title));
  }
  State new_window = *state;
  new_window.r3 = window;
  new_window.r4 = bounds_address;
  new_window.r5 = title_address;
  new_window.r6 = visible;
  new_window.r7 = static_cast<uint16_t>(proc_id);
  new_window.r8 = behind;
  new_window.r9 = go_away;
  new_window.r10 = refcon;
  InterfaceLib_NewCWindow(globals, &new_window);
  window = new_window.r3;
  w16(globals, window + offsetof(ClassixWindowRecord, windowKind), 2);
  w32(globals, window + kDialogItemsOffset, item_list_address);

  const uint32_t ditl_data = deref(globals, item_list_address);
  for (const auto& item : items)
    instantiate_ditl_item(globals, state, window, ditl_data, item);
  window_titles[window] = title;
  State draw = *state;
  draw.r3 = window;
  InterfaceLib_DrawDialog(globals, &draw);
  return window;
}

void dialog_text_command(Globals* globals, State* state, uint32_t dialog,
                         uint32_t key, uint16_t modifiers) {
  if (!globals->uiChannel) return;
  const auto result = globals->ipc().PerformAction<ClassixDialogTextResult>(
      InterfaceLib::IPCMessage::DialogTextEdit, dialog, 0,
      ClassixDialogTextAction::Key, 0, 0, key, modifiers);
  const auto item = globals->dialogTextItems.find(result.handle);
  if (!result.success || item == globals->dialogTextItems.end() ||
      item->second.dialog != dialog || result.length > sizeof(result.text)) return;
  auto* bytes = globals->allocator.Allocate("Dialog edited text", result.length);
  if (result.length) std::memcpy(bytes, result.text, result.length);
  const uint32_t previous = item->second.replacementData;
  item->second.replacementData = globals->allocator.ToIntPtr(bytes);
  w32(globals, result.handle, item->second.replacementData);
  if (previous) globals->allocator.Deallocate(globals->allocator.ToPointer<void>(previous));
  (void)state;
}

void dialog_item_visibility(Globals* globals, State* state, uint32_t dialog,
                            uint32_t item_number, bool visible) {
  if (item_number >= 16384) item_number -= 16384;
  if (item_number == 0) return;
  const uint32_t list = window_handle(globals, dialog, kDialogItemsOffset);
  const uint32_t data = deref(globals, list);
  const uint32_t size = handle_size(globals, state, list);
  if (!valid(globals, data, size) || size < 2) return;
  const int count = static_cast<int16_t>(r16(globals, data)) + 1;
  size_t offset = 2;
  for (int i = 1; i <= count; ++i) {
    if (offset > size || size - offset < 14) return;
    const size_t item_size = 14 + r8(globals, data + offset + 13) +
                             (r8(globals, data + offset + 13) & 1);
    if (item_size > size - offset) return;
    if (static_cast<uint32_t>(i) == item_number) {
      const uint8_t type = r8(globals, data + offset + 12) & 0x7f;
      const uint32_t control = r32(globals, data + offset);
      if (type >= 4 && type <= 6) {
        if (auto* record = control_record(globals, control)) record->visible = visible;
        if (globals->uiChannel)
          globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::RefreshWindows);
      }
      return;
    }
    offset += item_size;
  }
}

void balloon_error(Globals*, State* state) { state->r3 = err(kHelpManagerNotInited); }
void balloon_output_error(Globals* globals, State* state, uint32_t output) {
  out32(globals, output, 0);
  state->r3 = err(kHelpManagerNotInited);
}
}  // namespace

namespace {
constexpr uint32_t kAuxHead = 0x0cd0;
constexpr uint32_t kAuxSize = 28;

void dispose_aux_handle(Globals* globals, uint32_t handle) {
  if (!handle) return;
  State call{};
  call.r3 = handle;
  InterfaceLib_DisposeHandle(globals, &call);
}

void dispose_nonresource_color(Globals* globals, uint32_t table) {
  if (!table) return;
  State call{};
  call.r3 = table;
  InterfaceLib_HGetState(globals, &call);
  if (call.r3 != uint32_t(-109) && call.r3 != uint32_t(-111) &&
      !(call.r3 & 0x20)) dispose_aux_handle(globals, table);
}

void dispose_window_color(Globals* globals, uint32_t table) {
  const uint32_t defaultTable = r32(globals, deref(globals, globals->auxWindowDefault) + 8);
  if (table != defaultTable && table != globals->auxWindowDefaultTable)
    dispose_nonresource_color(globals, table);
}

void init_aux_windows(Globals* globals) {
  if (globals->auxWindowDefault) return;
  State call{};
  // System 7's default wctb 0; user-selected Classic colors are unavailable.
  constexpr bool white[] = {true, false, false, false, true, true, false,
                            true, false, false, false, false, false};
  const uint32_t table = new_handle(globals, &call, 8 + 13 * 8);
  if (!table) throw std::bad_alloc();
  const uint32_t data = deref(globals, table);
  w16(globals, data + 6, 12);
  for (uint32_t i = 0; i < 13; ++i) {
    w16(globals, data + 8 + i * 8, i);
    for (uint32_t c = 0; c < 3; ++c)
      w16(globals, data + 10 + i * 8 + c * 2,
          i == 9 || i == 11 ? (c == 2 ? 0xffff : 0xcccc) :
          i == 12 ? (c == 2 ? 0x6666 : 0x3333) : white[i] ? 0xffff : 0);
  }
  const uint32_t aux = new_handle(globals, &call, kAuxSize);
  if (!aux) {
    dispose_aux_handle(globals, table);
    throw std::bad_alloc();
  }
  w32(globals, deref(globals, aux) + 8, table);
  globals->auxWindowDefaultTable = table;
  globals->auxWindowDefault = aux;
  low_memory_set(globals, kAuxHead, aux, 4);
}

uint32_t checked_table(Globals* globals, State* state, uint32_t table, uint32_t& size) {
  const uint32_t data = deref(globals, table);
  if (!data || !valid(globals, data, 8))
    throw std::invalid_argument("invalid window color table");
  const int16_t count_minus_one = s16(globals, data + 6);
  if (count_minus_one < -1)
    throw std::invalid_argument("invalid window color table size");
  size = 8 + (static_cast<uint32_t>(count_minus_one + 1) * 8);
  if (handle_size(globals, state, table) < size || !valid(globals, data, size))
    throw std::invalid_argument("truncated window color table");
  return data;
}
}

void classix_init_aux_windows(InterfaceLib::Globals* globals) {
  init_aux_windows(globals);
}

bool classix_get_aux_window(InterfaceLib::Globals* globals, uint32_t window, uint32_t& handle) {
  init_aux_windows(globals);
  uint32_t cursor = low_memory_get(globals, kAuxHead, 4);
  size_t remaining = globals->auxWindows.size() + 1;
  while (cursor && remaining--) {
    const uint32_t record = deref(globals, cursor);
    if (!record || !valid(globals, record, kAuxSize))
      throw std::runtime_error("invalid auxiliary window list");
    const uint32_t owner = r32(globals, record + 4);
    const uint32_t next = r32(globals, record);
    if (owner == window || !next) {
      handle = cursor;
      const uint32_t table = r32(globals, record + 8);
      if (table && !deref(globals, table)) {
        State load{};
        load.r3 = table;
        InterfaceLib_LoadResource(globals, &load);
      }
      return owner == window;
    }
    cursor = next;
  }
  throw std::runtime_error("invalid auxiliary window list");
}

void classix_create_aux_window(InterfaceLib::Globals* globals, uint32_t window, uint16_t proc_id) {
  if (!window || globals->auxWindows.count(window)) return;
  init_aux_windows(globals);
  State call{};
  const uint32_t handle = new_handle(globals, &call, kAuxSize);
  if (!handle) throw std::bad_alloc();
  const uint32_t data = deref(globals, handle);
  w32(globals, data, low_memory_get(globals, kAuxHead, 4));
  w32(globals, data + 4, window);
  w32(globals, data + 8, r32(globals, deref(globals, globals->auxWindowDefault) + 8));
  w32(globals, data + 16, uint32_t(proc_id & 15) << 24);
  globals->auxWindows.emplace(window, handle);
  low_memory_set(globals, kAuxHead, handle, 4);
}

void classix_dispose_aux_window(InterfaceLib::Globals* globals, uint32_t window) {
  const auto entry = globals->auxWindows.find(window);
  if (entry == globals->auxWindows.end()) return;
  const uint32_t target = entry->second;
  uint32_t previous = 0;
  uint32_t cursor = low_memory_get(globals, kAuxHead, 4);
  size_t remaining = globals->auxWindows.size() + 1;
  while (cursor && cursor != target && remaining--) {
    const uint32_t data = deref(globals, cursor);
    if (!data || !valid(globals, data, 4)) break;
    previous = cursor;
    cursor = r32(globals, data);
  }
  if (cursor == target) {
    const uint32_t data = deref(globals, target);
    const uint32_t next = data && valid(globals, data, 4) ? r32(globals, data) : 0;
    const uint32_t table = data && valid(globals, data, kAuxSize) ? r32(globals, data + 8) : 0;
    dispose_window_color(globals, table);
    if (previous) w32(globals, deref(globals, previous), next);
    else low_memory_set(globals, kAuxHead, next, 4);
  }
  globals->auxWindows.erase(entry);
  dispose_aux_handle(globals, target);
}

void classix_release_aux_windows(InterfaceLib::Globals* globals) {
  while (!globals->windowTitleHandles.empty())
    classix_dispose_window_title(globals, globals->windowTitleHandles.begin()->first);
  while (!globals->auxWindows.empty())
    classix_dispose_aux_window(globals, globals->auxWindows.begin()->first);
  if (globals->auxWindowDefault) {
    const uint32_t table = r32(globals, deref(globals, globals->auxWindowDefault) + 8);
    if (table != globals->auxWindowDefaultTable) dispose_nonresource_color(globals, table);
  }
  dispose_aux_handle(globals, globals->auxWindowDefault);
  dispose_aux_handle(globals, globals->auxWindowDefaultTable);
  globals->auxWindowDefault = globals->auxWindowDefaultTable = 0;
  low_memory_set(globals, kAuxHead, 0, 4);
}

void classix_apply_window_resource_color(InterfaceLib::Globals* globals, uint32_t window,
                                        uint16_t resource_id) {
  State call{};
  call.r3 = 0x77637462;  // 'wctb'
  call.r4 = resource_id;
  InterfaceLib_GetResource(globals, &call);
  if (!call.r3) return;
  call.r4 = call.r3;
  call.r3 = window;
  InterfaceLib_SetWinColor(globals, &call);
}

// MacWindows
CLASSIX_TOOLBOX(NewWindow) {
  State copy = *state;
  InterfaceLib_NewCWindow(globals, &copy);
  state->r3 = copy.r3;
  if (state->r3 && valid(globals, state->r5)) window_titles[state->r3] = pstring(globals, state->r5);
}
CLASSIX_TOOLBOX(GetNewWindow) {
  const uint16_t resource_id = state->r3;
  const uint32_t handle = call(InterfaceLib_GetResource, globals, state, {0x57494e44, state->r3 & 0xffff});
  const uint32_t data = deref(globals, handle);
  const uint32_t size = handle_size(globals, state, handle);
  if (!data || size < 19 || r8(globals, data + 18) > size - 19) { state->r3 = 0; return; }
  const uint32_t title = data + 18;
  const uint32_t behind = state->r5;
  Scratch bounds(globals, sizeof(InterfaceLib::Rect));
  InterfaceLib::Rect rect;
  std::memcpy(&rect, ptr(globals, data), sizeof(rect));
  classix_auto_position(globals, rect,
      classic_resource_position(std::span<const uint8_t>(ptr(globals, data), size), 18),
      static_cast<int16_t>(r16(globals, data + 8)));
  std::memcpy(bounds.data(), &rect, sizeof(rect));
  State create = *state;
  create.r3 = state->r4;
  create.r4 = bounds.address();
  create.r5 = title;
  create.r6 = r16(globals, data + 10) != 0;
  create.r7 = r16(globals, data + 8);
  create.r8 = behind;
  create.r9 = r16(globals, data + 12) != 0;
  create.r10 = r32(globals, data + 14);
  InterfaceLib_NewCWindow(globals, &create);
  if (create.r3) classix_apply_window_resource_color(globals, create.r3, resource_id);
  state->r3 = create.r3;
  if (state->r3) window_titles[state->r3] = pstring(globals, title);
}
CLASSIX_TOOLBOX(GrowWindow) {
  auto* port = window_port(globals, state->r3);
  if (!port || !valid(globals, state->r5, 8)) { state->r3 = 0; return; }
  const auto bounds = read_rect(globals, state->r5);
  if (bounds.left > bounds.right || bounds.top > bounds.bottom) { state->r3 = 0; return; }
  const uint32_t window = state->r3;
  const InterfaceLib::Point start = to_local(globals, state, state->r3, state->r4);
  const int originalWidth = port->color.portRect.right - port->color.portRect.left;
  const int originalHeight = port->color.portRect.bottom - port->color.portRect.top;
  const auto dimensions = [&](const InterfaceLib::Point& point) {
    return std::pair{
        std::clamp<int>(originalWidth + point.h - start.h, bounds.left, bounds.right),
        std::clamp<int>(originalHeight + point.v - start.v, bounds.top, bounds.bottom)};
  };
  struct OutlineGuard {
    Globals* globals;
    uint32_t window;
    ~OutlineGuard() noexcept {
      try {
        globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetGrowOutline,
            window, int16_t{0}, int16_t{0}, false);
      } catch (const std::exception& error) {
        std::fprintf(stderr, "Classix: could not remove grow outline: %s\n", error.what());
      }
    }
  } outline{globals, window};
  auto last = dimensions(start);
  globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetGrowOutline, window,
      static_cast<int16_t>(last.first), static_cast<int16_t>(last.second), true);
  while (call(InterfaceLib_StillDown, globals, state) != 0) {
    const auto size = dimensions(mouse_in_window(globals, state, window));
    if (size != last) {
      globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetGrowOutline, window,
          static_cast<int16_t>(size.first), static_cast<int16_t>(size.second), true);
      last = size;
    }
  }
  const InterfaceLib::Point end = mouse_in_window(globals, state, window);
  if (end.h == start.h && end.v == start.v) { state->r3 = 0; return; }
  const auto [width, height] = dimensions(end);
  state->r3 = static_cast<uint32_t>(static_cast<uint16_t>(height)) << 16 |
              static_cast<uint16_t>(width);
}
CLASSIX_TOOLBOX(TrackBox) {
  state->r3 = track_window_part(globals, state, state->r3, state->r4, state->r5 & 0xffff);
}
CLASSIX_TOOLBOX(TrackGoAway) {
  state->r3 = track_window_part(globals, state, state->r3, state->r4, 6);
}
CLASSIX_TOOLBOX(GetWTitle) {
  const auto title = window_titles.find(state->r3);
  const uint32_t title_handle = window_handle(globals, state->r3,
      offsetof(ClassixWindowRecord, titleHandle));
  if (title_handle && deref(globals, title_handle))
    write_pascal(globals, state->r4, pstring(globals, deref(globals, title_handle)));
  else if (title != window_titles.end()) write_pascal(globals, state->r4, title->second);
  else if (state->r4) write_pascal(globals, state->r4, {});
}
CLASSIX_TOOLBOX(DragGrayRgn) {
  if (!valid(globals, state->r3, 4)) { state->r3 = 0; return; }
  const auto start = to_local(globals, state, current_window(globals), state->r4);
  const auto end = track_mouse(globals, state, current_window(globals), state->r4);
  int dh = end.h - start.h, dv = end.v - start.v;
  if ((state->r7 & 0xffff) == 1) dh = 0;
  if ((state->r7 & 0xffff) == 2) dv = 0;
  state->r3 = make_point(dv, dh);
}
CLASSIX_TOOLBOX(DragTheRgn) { classix_toolbox_DragGrayRgn(globals, state); }
CLASSIX_TOOLBOX(ZoomWindow) {
  const uint32_t window = state->r3;
  auto* port = window_port(globals, window);
  if (!port) return;
  const auto found = zoomed_windows.find(window);
  State move = *state;
  move.r3 = window;
  move.r6 = state->r5;
  if (found != zoomed_windows.end()) {
    const QRect old = found->second;
    const uint32_t origin = zoom_origins[window];
    move.r4 = point_h(origin);
    move.r5 = point_v(origin);
    InterfaceLib_MoveWindow(globals, &move);
    State size = *state;
    size.r3 = window; size.r4 = old.right - old.left; size.r5 = old.bottom - old.top;
    InterfaceLib_SizeWindow(globals, &size);
    zoomed_windows.erase(found);
    zoom_origins.erase(window);
  } else {
    const auto& rect = port->color.portRect;
    zoomed_windows[window] = {rect.top, rect.left, rect.bottom, rect.right};
    Scratch origin(globals, 4);
    w16(globals, origin.address(), static_cast<uint16_t>(rect.top));
    w16(globals, origin.address() + 2, static_cast<uint16_t>(rect.left));
    call(InterfaceLib_LocalToGlobal, globals, state, {origin.address()});
    zoom_origins[window] = r32(globals, origin.address());
    const int width = std::max<int>(1, globals->screenBits.bounds.right - globals->screenBits.bounds.left - 20);
    const int height = std::max<int>(1, globals->screenBits.bounds.bottom - globals->screenBits.bounds.top - 20);
    move.r4 = globals->screenBits.bounds.left + 10;
    move.r5 = globals->screenBits.bounds.top + 10;
    InterfaceLib_MoveWindow(globals, &move);
    State size = *state;
    size.r3 = window; size.r4 = width; size.r5 = height;
    InterfaceLib_SizeWindow(globals, &size);
  }
}
CLASSIX_TOOLBOX(InvalRgn) {
  const uint32_t window = current_window(globals);
  if (window && state->r3) invalidate_region(globals, window, classix_read_region(globals, state->r3));
}
CLASSIX_TOOLBOX(ValidRect) {
  const uint32_t window = current_window(globals);
  if (window && valid(globals, state->r3, 8)) validate_region(globals, window, rect_region(read_rect(globals, state->r3)));
}
CLASSIX_TOOLBOX(ValidRgn) {
  const uint32_t window = current_window(globals);
  if (window && state->r3) validate_region(globals, window, classix_read_region(globals, state->r3));
}
CLASSIX_TOOLBOX(BringToFront) { call(InterfaceLib_SelectWindow, globals, state, {state->r3}); }
CLASSIX_TOOLBOX(CheckUpdate) {
  if (!valid(globals, state->r3, 16) || r16(globals, state->r3) != kUpdateEvent) { state->r3 = 0; return; }
  const uint32_t window = r32(globals, state->r3 + 2);
  call(InterfaceLib_BeginUpdate, globals, state, {window});
  state->r3 = 1;
}
CLASSIX_TOOLBOX(ShowHide) {
  if (state->r4) call(InterfaceLib_ShowWindow, globals, state, {state->r3});
  else call(InterfaceLib_HideWindow, globals, state, {state->r3});
}
CLASSIX_TOOLBOX(GetWVariant) {
  const auto found = globals->windowDefinitions.find(state->r3);
  state->r3 = found == globals->windowDefinitions.end() ? 0 : found->second.procID & 0x0f;
}
CLASSIX_TOOLBOX(SetWinColor) {
  const uint32_t window = state->r3;
  init_aux_windows(globals);
  const uint32_t defaultRecord = deref(globals, globals->auxWindowDefault);
  const uint32_t defaultTable = r32(globals, defaultRecord + 8);
  const bool forceDefault = state->r4 == 0xffffffff;
  uint32_t size;
  uint32_t data = checked_table(globals, state, forceDefault ? defaultTable : state->r4, size);
  const bool emptyTable = size == 8;
  const uint32_t table = forceDefault || emptyTable ? defaultTable : state->r4;
  if (emptyTable) data = checked_table(globals, state, defaultTable, size);
  if (!window) {
    w32(globals, defaultRecord + 8, table);
    if (globals->uiChannel) {
      std::vector<uint32_t> windows;
      for (const auto& entry : globals->windowDefinitions) windows.push_back(entry.first);
      for (uint32_t key : windows) classix_draw_window_def(globals, key);
    }
    return;
  }
  if (!valid(globals, window, sizeof(InterfaceLib::UGrafPort)))
    throw std::invalid_argument("invalid window for SetWinColor");
  classix_create_aux_window(globals, window, 0);
  const uint32_t auxRecord = deref(globals, globals->auxWindows.at(window));
  const uint32_t oldTable = r32(globals, auxRecord + 8);
  if (state->r4 == defaultTable && oldTable != table)
    dispose_window_color(globals, oldTable);
  w32(globals, auxRecord + 8, table);
  auto* port = window_port(globals, window);
  if (port->IsColor() && size > 8) {
    uint32_t offset = size - 8;
    while (offset > 8 && r16(globals, data + offset) != 0) offset -= 8;
    std::memcpy(&port->color.rgbBgColor, ptr(globals, data + offset + 2), 6);
  }
  if (globals->uiChannel) classix_draw_window_def(globals, window);
}
CLASSIX_TOOLBOX(GetAuxWin) {
  if (!valid(globals, state->r4, 4))
    throw std::invalid_argument("invalid GetAuxWin output");
  uint32_t handle;
  const bool found = classix_get_aux_window(globals, state->r3, handle);
  w32(globals, state->r4, handle);
  state->r3 = found;
}
CLASSIX_TOOLBOX(GetWindowPic) { state->r3 = window_handle(globals, state->r3, offsetof(ClassixWindowRecord, windowPic)); }
CLASSIX_TOOLBOX(SetWindowPic) { w32(globals, state->r3 + offsetof(ClassixWindowRecord, windowPic), state->r4); }
CLASSIX_TOOLBOX(GetCWMgrPort) {
  if (!valid(globals, state->r3, sizeof(Common::UInt32)))
    throw std::invalid_argument("GetCWMgrPort requires a valid output pointer");
  if (!globals->quickdrawGlobalsAddress)
    throw std::runtime_error("GetCWMgrPort requires initialized QuickDraw");
  if (!globals->colorWindowManagerPortAddress) {
    auto& previous = globals->grafPorts.GetCurrentPort();
    auto* port = static_cast<Common::Allocator&>(globals->allocator)
        .Allocate<InterfaceLib::UGrafPort>("Color Window Manager port");
    State open{};
    open.r3 = globals->allocator.ToIntPtr(port);
    try {
      InterfaceLib_OpenCPort(globals, &open);
    } catch (...) {
      globals->allocator.Deallocate(port);
      throw;
    }
    globals->grafPorts.SetCurrentPort(previous);
    globals->colorWindowManagerPortAddress = globals->allocator.ToIntPtr(port);
  }
  out32(globals, state->r3, globals->colorWindowManagerPortAddress);
}
CLASSIX_TOOLBOX(SetDeskCPat) {}
CLASSIX_TOOLBOX(PaintOne) {
  if (state->r4) {
    State paint = *state;
    classix_paint_behind(globals, &paint);
  } else {
    classix_draw_window_def(globals, state->r3);
  }
}
CLASSIX_TOOLBOX(ClipAbove) {
  auto* port = window_port(globals, state->r3);
  if (!port || !port->IsColor() || !port->color.visRgn.Get()) return;
  auto& previous = current_port(globals);
  globals->grafPorts.SetCurrentPort(*port);
  call(InterfaceLib_CalcVis, globals, state, {state->r3});
  call(InterfaceLib_SetClip, globals, state, {port->color.visRgn.Get()});
  globals->grafPorts.SetCurrentPort(previous);
}
CLASSIX_TOOLBOX(SaveOld) {}
CLASSIX_TOOLBOX(DrawNew) { classix_draw_window_def(globals, state->r3); }

// Controls
CLASSIX_TOOLBOX(DisposeControl) {
  if (auto* control = control_record(globals, state->r3)) {
    control->visible = 0;
    control->owner = 0;
  }
  control_titles.erase(state->r3);
  control_variants.erase(state->r3);
}
CLASSIX_TOOLBOX(TrackControl) {
  const uint32_t control_address = state->r3;
  auto* control = control_record(globals, control_address);
  if (!control || !control_visible(*control)) { state->r3 = 0; return; }
  State test = *state;
  test.r3 = control_address;
  test.r4 = state->r4;
  InterfaceLib_TestControl(globals, &test);
  uint32_t part = test.r3;
  if (!part) { state->r3 = 0; return; }
  if (classix_control_procedure(control_address) == 16 && part == 129) {
    const auto geometry = classix_scrollbar_geometry(*control);
    const int travel = geometry.end - geometry.start - 2 * geometry.button -
                       (geometry.thumbEnd - geometry.thumbStart);
    const int minimum = control->minimum.Get(), maximum = control->maximum.Get();
    const int origin = geometry.vertical ? point_v(state->r4) : point_h(state->r4);
    const int original = control->value.Get();
    const auto move_thumb = [&](const InterfaceLib::Point& point) {
      if (travel <= 0 || maximum <= minimum) return;
      const int position = geometry.vertical ? point.v.Get() : point.h.Get();
      const int value = std::clamp<int>(original +
          int(int64_t(position - origin) * (maximum - minimum) / travel), minimum, maximum);
      if (value != control->value.Get()) {
        State set = *state;
        set.r3 = control_address;
        set.r4 = static_cast<uint16_t>(value);
        InterfaceLib_SetControlValue(globals, &set);
      }
    };
    while (call(InterfaceLib_StillDown, globals, state) != 0)
      move_thumb(mouse_in_window(globals, state, control->owner.Get()));
    move_thumb(mouse_in_window(globals, state, control->owner.Get()));
    state->r3 = 129;
    return;
  }
  if (classix_control_procedure(control_address) == 16) {
    const uint32_t action = state->r5 == UINT32_MAX ? control->action.Get() : state->r5;
    const uint32_t initialPart = part;
    if (action) {
      classix_toolbox_call_guest(globals, state, action, 0x2c0, {control_address, part});
    }
    auto nextAction = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
    while (call(InterfaceLib_StillDown, globals, state) != 0) {
      const auto point = mouse_in_window(globals, state, control->owner.Get());
      part = classix_scrollbar_part(*control, point.h.Get(), point.v.Get());
      const auto now = std::chrono::steady_clock::now();
      if (action && part == initialPart && now >= nextAction) {
        classix_toolbox_call_guest(globals, state, action, 0x2c0, {control_address, part});
        nextAction = now + std::chrono::milliseconds(100);
      }
    }
    const auto point = mouse_in_window(globals, state, control->owner.Get());
    part = classix_scrollbar_part(*control, point.h.Get(), point.v.Get());
    state->r3 = part == initialPart ? part : 0;
    return;
  }
  while (call(InterfaceLib_StillDown, globals, state) != 0) {
    const auto point = mouse_in_window(globals, state, control->owner.Get());
    State check = *state;
    check.r3 = control_address;
    check.r4 = make_point(point.v, point.h);
    InterfaceLib_TestControl(globals, &check);
    part = check.r3;
  }
  if (part == 10 || part == 11) control->value.Set(control->value.Get() == 0 ? 1 : 0);
  const auto action = control->action.Get();
  if (part && action) classix_toolbox_call_guest(globals, state, action, 0x2c0, {control_address, part});
  state->r3 = part;
}
CLASSIX_TOOLBOX(TestControl) {
  auto* control = control_record(globals, state->r3);
  if (!control || !control_visible(*control)) { state->r3 = 0; return; }
  const int16_t v = point_v(state->r4), h = point_h(state->r4);
  if (classix_control_procedure(state->r3) == 16) {
    state->r3 = classix_scrollbar_part(*control, h, v);
    return;
  }
  const auto& r = control->bounds;
  if (v < r.top.Get() || v >= r.bottom.Get() || h < r.left.Get() || h >= r.right.Get()) {
    state->r3 = 0; return;
  }
  const uint32_t type = control_variants.count(state->r3) ? control_variants[state->r3] : 0;
  state->r3 = type == 1 || type == 2 ? 11 : 10;
}
CLASSIX_TOOLBOX(DragControl) {
  auto* control = control_record(globals, state->r3);
  if (!control) return;
  const uint32_t owner = control->owner.Get();
  const auto start = to_local(globals, state, owner, state->r4);
  const auto end = track_mouse(globals, state, owner, state->r4);
  State move = *state;
  move.r3 = state->r3;
  move.r4 = static_cast<uint16_t>(control->bounds.left.Get() + end.h - start.h);
  move.r5 = static_cast<uint16_t>(control->bounds.top.Get() + end.v - start.v);
  InterfaceLib_MoveControl(globals, &move);
}
CLASSIX_TOOLBOX(HideControl) {
  if (auto* c = control_record(globals, state->r3)) {
    c->visible = 0;
    if (classix_control_procedure(state->r3) == 16 && c->owner.Get())
      classix_invalidate_window_content(globals, c->owner.Get());
    if (globals->uiChannel) globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::RefreshWindows);
  }
}
CLASSIX_TOOLBOX(ShowControl) {
  if (auto* c = control_record(globals, state->r3)) {
    c->visible = 1;
    if (classix_control_procedure(state->r3) == 16) classix_draw_scrollbar(globals, *c);
    if (globals->uiChannel) globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::RefreshWindows);
  }
}
CLASSIX_TOOLBOX(MoveControl) {
  if (auto* c = control_record(globals, state->r3)) {
    const bool scrollbar = classix_control_procedure(state->r3) == 16;
    if (scrollbar && c->visible && c->owner.Get())
      classix_invalidate_window_content(globals, c->owner.Get());
    const int16_t width = c->bounds.right.Get() - c->bounds.left.Get();
    const int16_t height = c->bounds.bottom.Get() - c->bounds.top.Get();
    c->bounds.left = static_cast<int16_t>(state->r4);
    c->bounds.top = static_cast<int16_t>(state->r5);
    c->bounds.right = static_cast<int16_t>(state->r4 + width);
    c->bounds.bottom = static_cast<int16_t>(state->r5 + height);
    if (scrollbar) classix_draw_scrollbar(globals, *c);
  }
}
CLASSIX_TOOLBOX(SizeControl) {
  if (auto* c = control_record(globals, state->r3)) {
    const bool scrollbar = classix_control_procedure(state->r3) == 16;
    if (scrollbar && c->visible && c->owner.Get())
      classix_invalidate_window_content(globals, c->owner.Get());
    c->bounds.right = static_cast<int16_t>(c->bounds.left.Get() + static_cast<int16_t>(state->r4));
    c->bounds.bottom = static_cast<int16_t>(c->bounds.top.Get() + static_cast<int16_t>(state->r5));
    if (scrollbar) classix_draw_scrollbar(globals, *c);
  }
}
CLASSIX_TOOLBOX(GetControlMinimum) { auto* c = control_record(globals, state->r3); state->r3 = c ? static_cast<uint32_t>(static_cast<int32_t>(c->minimum.Get())) : 0; }
CLASSIX_TOOLBOX(GetControlMaximum) { auto* c = control_record(globals, state->r3); state->r3 = c ? static_cast<uint32_t>(static_cast<int32_t>(c->maximum.Get())) : 0; }
CLASSIX_TOOLBOX(SetControlMinimum) {
  if (auto* c = control_record(globals, state->r3)) {
    c->minimum = static_cast<int16_t>(state->r4);
    if (classix_control_procedure(state->r3) == 16) classix_draw_scrollbar(globals, *c);
  }
}
CLASSIX_TOOLBOX(SetControlMaximum) {
  if (auto* c = control_record(globals, state->r3)) {
    c->maximum = static_cast<int16_t>(state->r4);
    if (classix_control_procedure(state->r3) == 16) classix_draw_scrollbar(globals, *c);
  }
}
CLASSIX_TOOLBOX(GetControlReference) { auto* c = control_record(globals, state->r3); state->r3 = c ? static_cast<uint32_t>(c->reference.Get()) : 0; }
CLASSIX_TOOLBOX(SetControlReference) { if (auto* c = control_record(globals, state->r3)) c->reference = static_cast<int32_t>(state->r4); }
CLASSIX_TOOLBOX(GetControlAction) { auto* c = control_record(globals, state->r3); state->r3 = c ? c->action.Get() : 0; }
CLASSIX_TOOLBOX(SetControlAction) { if (auto* c = control_record(globals, state->r3)) c->action = state->r4; }
CLASSIX_TOOLBOX(GetControlTitle) {
  const auto found = control_titles.find(state->r3);
  write_pascal(globals, state->r4, found == control_titles.end() ? std::string{} : found->second);
}
CLASSIX_TOOLBOX(SetControlTitle) {
  if (!control_record(globals, state->r3)) return;
  control_titles[state->r3] = pstring(globals, state->r4);
}
CLASSIX_TOOLBOX(GetNewControl) {
  const uint32_t resource = call(InterfaceLib_GetResource, globals, state, {0x434e544c, state->r3 & 0xffff});
  const uint32_t data = deref(globals, resource);
  const uint32_t size = handle_size(globals, state, resource);
  if (!data || size < 23 || r8(globals, data + 22) > size - 23) { state->r3 = 0; return; }
  const uint32_t title = data + 22;
  State create = *state;
  create.r3 = state->r4;
  create.r4 = data;
  create.r5 = title;
  create.r6 = r8(globals, data + 10);
  create.r7 = r16(globals, data + 8);
  create.r8 = r16(globals, data + 14);
  create.r9 = r16(globals, data + 12);
  create.r10 = r16(globals, data + 16);
  classix_new_control(globals, &create, r32(globals, data + 18));
  state->r3 = create.r3;
  if (state->r3) {
    control_titles[state->r3] = pstring(globals, title);
    control_variants[state->r3] = static_cast<uint16_t>(r16(globals, data + 16));
  }
}
CLASSIX_TOOLBOX(KillControls) { classix_dispose_dialog_controls(globals, state->r3); }
CLASSIX_TOOLBOX(UpdateControls) {
  if (globals->uiChannel) globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::RefreshWindows);
}
CLASSIX_TOOLBOX(GetControlVariant) { state->r3 = control_variants.count(state->r3) ? control_variants[state->r3] : 0; }
CLASSIX_TOOLBOX(GetAuxiliaryControlRecord) { out32(globals, state->r4, 0); state->r3 = 0; }
CLASSIX_TOOLBOX(SetControlColor) {}

// Dialogs
CLASSIX_TOOLBOX(NewDialog) {
  state->r3 = create_dialog(globals, state, state->r3, state->r4, state->r5,
      state->r6 != 0, static_cast<int16_t>(state->r7), state->r8, state->r9 != 0,
      state->r10, stack_argument(globals, state, 0));
}
CLASSIX_TOOLBOX(NewColorDialog) { classix_toolbox_NewDialog(globals, state); }
CLASSIX_TOOLBOX(CloseDialog) { call(InterfaceLib_HideWindow, globals, state, {state->r3}); }
CLASSIX_TOOLBOX(DialogSelect) {
  const uint32_t event = state->r3;
  const uint32_t dialog_out = state->r4;
  const uint32_t item_out = state->r5;
  out32(globals, dialog_out, 0);
  out16(globals, item_out, 0);
  state->r3 = 0;
  if (!valid(globals, event, 16)) return;
  const uint16_t what = r16(globals, event);
  uint32_t window = what == kUpdateEvent ? r32(globals, event + 2) : 0;
  InterfaceLib::Point local{};
  if (what == kMouseDown) {
    const uint32_t packed = make_point(s16(globals, event + 10), s16(globals, event + 12));
    Scratch result(globals, 4);
    State find = *state;
    find.r3 = packed;
    find.r4 = result.address();
    InterfaceLib_FindWindow(globals, &find);
    window = find.r3 == 3 ? r32(globals, result.address()) : 0;
    local = to_local(globals, state, window, packed);
  }
  if (!window || !valid(globals, window + kDialogItemsOffset, 4) ||
      s16(globals, window + offsetof(ClassixWindowRecord, windowKind)) != 2) return;
  out32(globals, dialog_out, window);
  state->r3 = 1;
  if (what != kMouseDown) return;
  const uint32_t list = window_handle(globals, window, kDialogItemsOffset);
  const uint32_t data = deref(globals, list);
  const uint32_t size = handle_size(globals, state, list);
  size_t offset = 2;
  const int count = data && size >= 2 ? static_cast<int16_t>(r16(globals, data)) + 1 : 0;
  for (int i = 1; i <= count; ++i) {
    if (offset > size || size - offset < 14) break;
    const auto rect = read_rect(globals, data + offset + 4);
    if (local.v.Get() >= rect.top && local.v.Get() < rect.bottom &&
        local.h.Get() >= rect.left && local.h.Get() < rect.right) {
      out16(globals, item_out, static_cast<uint16_t>(i));
      break;
    }
    const size_t item_size = 14 + r8(globals, data + offset + 13) +
                             (r8(globals, data + offset + 13) & 1);
    if (item_size > size - offset) break;
    offset += item_size;
  }
}
CLASSIX_TOOLBOX(IsDialogEvent) {
  if (!valid(globals, state->r3, 16)) { state->r3 = 0; return; }
  const uint16_t what = r16(globals, state->r3);
  uint32_t window = 0;
  if (what == kUpdateEvent) window = r32(globals, state->r3 + 2);
  else if (what == kMouseDown) {
    Scratch result(globals, 4);
    State find = *state;
    find.r3 = make_point(s16(globals, state->r3 + 10), s16(globals, state->r3 + 12));
    find.r4 = result.address();
    InterfaceLib_FindWindow(globals, &find);
    window = find.r3 == 3 ? r32(globals, result.address()) : 0;
  } else if (what == 3 || what == 5) {
    window = current_window(globals);
  }
  state->r3 = window && valid(globals, window + offsetof(ClassixWindowRecord, windowKind), 2) &&
      s16(globals, window + offsetof(ClassixWindowRecord, windowKind)) == 2;
}
CLASSIX_TOOLBOX(StopAlert) { state->r3 = call(InterfaceLib_Alert, globals, state, {state->r3, state->r4}); }
CLASSIX_TOOLBOX(NoteAlert) { state->r3 = call(InterfaceLib_Alert, globals, state, {state->r3, state->r4}); }
CLASSIX_TOOLBOX(CautionAlert) { state->r3 = call(InterfaceLib_Alert, globals, state, {state->r3, state->r4}); }
CLASSIX_TOOLBOX(HideDialogItem) { dialog_item_visibility(globals, state, state->r3, state->r4, false); }
CLASSIX_TOOLBOX(ShowDialogItem) { dialog_item_visibility(globals, state, state->r3, state->r4, true); }
CLASSIX_TOOLBOX(DialogCut) { dialog_text_command(globals, state, state->r3, 'x', 0x0100); }
CLASSIX_TOOLBOX(DialogCopy) { dialog_text_command(globals, state, state->r3, 'c', 0x0100); }
CLASSIX_TOOLBOX(DialogPaste) { dialog_text_command(globals, state, state->r3, 'v', 0x0100); }
CLASSIX_TOOLBOX(DialogDelete) { dialog_text_command(globals, state, state->r3, 0x7f, 0); }
CLASSIX_TOOLBOX(AppendDITL) {
  const uint32_t dialog = state->r3;
  const uint32_t target = window_handle(globals, dialog, kDialogItemsOffset);
  const uint32_t source = state->r4;
  const uint32_t target_size = handle_size(globals, state, target);
  const uint32_t source_size = handle_size(globals, state, source);
  const uint32_t dst = deref(globals, target), src = deref(globals, source);
  const uint16_t source_count = src ? r16(globals, src) : 0;
  std::vector<uint8_t> source_bytes;
  std::vector<DitlItem> items;
  if (!dst || !src || target_size < 2 || source_size < 2 ||
      !parse_ditl(globals, state, source, source_bytes, items) ||
      set_handle_size(globals, state, target, target_size + source_size - 2) != 0) return;
  const uint32_t moved = deref(globals, target);
  std::memcpy(ptr(globals, moved + target_size), source_bytes.data() + 2, source_size - 2);
  w16(globals, moved, static_cast<uint16_t>(r16(globals, moved) + source_count + 1));
  const uint32_t data = deref(globals, target);
  for (auto& item : items) {
    item.offset += target_size - 2;
    instantiate_ditl_item(globals, state, dialog, data, item);
  }
  if (globals->uiChannel) globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::RefreshWindows);
}
CLASSIX_TOOLBOX(ShortenDITL) {
  const uint32_t handle = window_handle(globals, state->r3, kDialogItemsOffset);
  const uint32_t data = deref(globals, handle), size = handle_size(globals, state, handle);
  if (!data || size < 2) return;
  int remove = static_cast<int16_t>(state->r4);
  int count = static_cast<int16_t>(r16(globals, data)) + 1;
  if (remove <= 0 || count <= 0) return;
  std::vector<uint8_t> bytes;
  std::vector<DitlItem> items;
  if (!parse_ditl(globals, state, handle, bytes, items)) return;
  remove = std::min(remove, count);
  for (int i = count - remove; i < count; ++i) {
    const auto& item = items[static_cast<size_t>(i)];
    const uint32_t item_address = data + static_cast<uint32_t>(item.offset);
    const uint32_t item_handle = r32(globals, item_address);
    if (item.type >= 4 && item.type <= 6) {
      if (auto* control = control_record(globals, item_handle)) {
        control->visible = 0;
        control->owner = 0;
      }
      control_titles.erase(item_handle);
      control_variants.erase(item_handle);
    } else if (item.type == 8 || item.type == 16) {
      const auto text = globals->dialogTextItems.find(item_handle);
      if (text != globals->dialogTextItems.end()) {
        if (text->second.replacementData)
          globals->allocator.Deallocate(globals->allocator.ToPointer<void>(text->second.replacementData));
        globals->dialogTextItems.erase(text);
        globals->allocator.Deallocate(globals->allocator.ToPointer<void>(item_handle));
      }
    }
  }
  size_t offset = 2;
  for (int i = 0; i < count - remove; ++i) {
    if (offset + 14 > size) return;
    const size_t item_size = 14 + r8(globals, data + offset + 13) +
                             (r8(globals, data + offset + 13) & 1);
    if (item_size > size - offset) return;
    offset += item_size;
  }
  if (set_handle_size(globals, state, handle, static_cast<uint32_t>(offset)) == 0) {
    w16(globals, deref(globals, handle), static_cast<uint16_t>(count - remove - 1));
    if (globals->uiChannel) globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::RefreshWindows);
  }
}
CLASSIX_TOOLBOX(ErrorSound) { call(InterfaceLib_SysBeep, globals, state, {1}); }
CLASSIX_TOOLBOX(SetDialogFont) {}
CLASSIX_TOOLBOX(GetStdFilterProc) { out32(globals, state->r3, 0); state->r3 = 0; }
CLASSIX_TOOLBOX(SetDialogTracksCursor) { state->r3 = 0; }

// Help Manager balloon support is intentionally disabled.
CLASSIX_TOOLBOX(HMGetBalloons) { state->r3 = 0; }
CLASSIX_TOOLBOX(HMSetBalloons) { state->r3 = 0; }
CLASSIX_TOOLBOX(HMIsBalloon) { state->r3 = 0; }
CLASSIX_TOOLBOX(HMBalloonPict) { out32(globals, state->r4, 0); balloon_error(globals, state); }
CLASSIX_TOOLBOX(HMBalloonRect) { if (valid(globals, state->r4, 8)) std::memset(ptr(globals, state->r4), 0, 8); balloon_error(globals, state); }
CLASSIX_TOOLBOX(HMExtractHelpMsg) { balloon_error(globals, state); }
CLASSIX_TOOLBOX(HMGetBalloonWindow) { balloon_output_error(globals, state, state->r3); }
CLASSIX_TOOLBOX(HMGetDialogResID) { out16(globals, state->r3, 0); balloon_error(globals, state); }
CLASSIX_TOOLBOX(HMGetFont) { out16(globals, state->r3, 0); balloon_error(globals, state); }
CLASSIX_TOOLBOX(HMGetFontSize) { out16(globals, state->r3, 0); balloon_error(globals, state); }
CLASSIX_TOOLBOX(HMGetHelpMenuHandle) { balloon_output_error(globals, state, state->r3); }
CLASSIX_TOOLBOX(HMGetIndHelpMsg) { balloon_error(globals, state); }
CLASSIX_TOOLBOX(HMGetMenuResID) { out16(globals, state->r4, 0); balloon_error(globals, state); }
CLASSIX_TOOLBOX(HMRemoveBalloon) { state->r3 = 0; }
CLASSIX_TOOLBOX(HMScanTemplateItems) { state->r3 = 0; }
CLASSIX_TOOLBOX(HMSetDialogResID) { state->r3 = 0; }
CLASSIX_TOOLBOX(HMSetFont) { state->r3 = 0; }
CLASSIX_TOOLBOX(HMSetFontSize) { state->r3 = 0; }
CLASSIX_TOOLBOX(HMSetMenuResID) { state->r3 = 0; }
CLASSIX_TOOLBOX(HMShowBalloon) { balloon_error(globals, state); }
CLASSIX_TOOLBOX(HMShowMenuBalloon) { balloon_error(globals, state); }
