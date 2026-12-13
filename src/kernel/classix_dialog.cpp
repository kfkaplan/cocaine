#include "kernel/classix_dialog.h"
#include "kernel/classix_dialog_text.h"
#include "kernel/classix_control_record.h"
#include "kernel/classix_window_record.h"
#include "macho/classic.h"

#include "InterfaceLib.h"
#include "Prototypes.h"

#include <CoreGraphics/CoreGraphics.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <source_location>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_set>
#include <vector>

InterfaceLib::UGrafPort* classix_allocate_dialog_port(
    InterfaceLib::Globals*, const InterfaceLib::Rect&, const std::string&);
void classix_dispose_dialog_controls(InterfaceLib::Globals*, uint32_t);

void classix_auto_position(InterfaceLib::Globals* globals, InterfaceLib::Rect& rect,
                           uint16_t position, int16_t procedure) {
  if (!position) return;
  const auto& screen_rect = globals->screenBits.bounds;
  const std::array<int16_t, 4> screen{screen_rect.top.Get(), screen_rect.left.Get(),
                                      screen_rect.bottom.Get(), screen_rect.right.Get()};
  if (screen[2] <= screen[0] || screen[3] <= screen[1]) return;
  constexpr int kTitleBarHeight = 19;
  const int menu_bar = globals->allocator.ToPointer<Common::SInt16>(0x0baa)->Get();
  std::array<int16_t, 4> parent{};
  bool has_parent = false;
  if (((position & 0x8000) || ((position >> 11) & 3) == 3) && globals->uiChannel) {
    PPCVM::MachineState front{};
    InterfaceLib_FrontWindow(globals, &front);
    if (front.r3 && globals->allocator.IsGuestMemoryAccessible(
                        front.r3, sizeof(InterfaceLib::UGrafPort))) {
      const auto [known, origin] =
          globals->ipc().PerformComplexAction<std::tuple<bool, InterfaceLib::Point>>(
              InterfaceLib::IPCMessage::GetWindowOrigin, front.r3);
      auto& port = *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(front.r3);
      const auto& port_rect = port.IsColor() ? port.color.portRect : port.gray.portRect;
      if (known) {
        const int v = origin.v.Get(), h = origin.h.Get();
        parent = {static_cast<int16_t>(v), static_cast<int16_t>(h),
                  static_cast<int16_t>(v + port_rect.bottom.Get() - port_rect.top.Get()),
                  static_cast<int16_t>(h + port_rect.right.Get() - port_rect.left.Get())};
        has_parent = true;
      }
    }
  }
  std::array<int16_t, 4> bounds{rect.top.Get(), rect.left.Get(), rect.bottom.Get(),
                                rect.right.Get()};
  if (!classic_auto_position(position, bounds, screen, menu_bar,
                             classic_window_titled(procedure) ? kTitleBarHeight : 0,
                             has_parent ? &parent : nullptr))
    return;
  rect.top = bounds[0];
  rect.left = bounds[1];
  rect.bottom = bounds[2];
  rect.right = bounds[3];
}

namespace {
bool trace_dialog_drawing() {
  const char* value = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
  return value && *value && *value != '0';
}

uint16_t word(const uint8_t* p) {
  return static_cast<uint16_t>((uint16_t{p[0]} << 8) | p[1]);
}

struct Item {
  size_t offset;
  uint8_t type;
  bool enabled;
  InterfaceLib::Rect bounds;
  std::string text;
};

std::vector<Item> parse_items(const uint8_t* data, size_t size) {
  if (size < 2) throw std::runtime_error("Truncated DITL resource");
  const int count = static_cast<int16_t>(word(data)) + 1;
  if (count < 0) throw std::runtime_error("Invalid DITL item count");
  std::vector<Item> items;
  size_t offset = 2;
  for (int i = 0; i < count; ++i) {
    if (offset > size || size - offset < 14)
      throw std::runtime_error("Truncated DITL item");
    const uint8_t type = data[offset + 12] & 0x7f;
    if (type != 0 && type != 4 && type != 5 && type != 6 && type != 8 && type != 16 &&
        type != 32 && type != 64)
      throw std::runtime_error("Unsupported DITL item type " + std::to_string(type));
    const size_t length = data[offset + 13];
    const size_t item_size = 14 + length + (length & 1);
    if (item_size > size - offset)
      throw std::runtime_error("Truncated DITL item data");
    if ((type == 32 || type == 64) && length != 2)
      throw std::runtime_error("Invalid DITL image resource ID");
    Item item{offset, type, (data[offset + 12] & 0x80) == 0, {}, {}};
    std::memcpy(&item.bounds, data + offset + 4, sizeof(item.bounds));
    item.text.assign(reinterpret_cast<const char*>(data + offset + 14), length);
    items.push_back(item);
    offset += item_size;
  }
  return items;
}

struct DialogItems {
  uint32_t handle;
  const uint8_t* bytes;
  std::vector<Item> items;
};

DialogItems dialog_items(InterfaceLib::Globals* globals, uint32_t dialog,
                         std::source_location caller = std::source_location::current()) {
  auto& allocator = globals->allocator;
  Common::SInt16 kind;
  Common::UInt32 list;
  const bool readable_kind = dialog && dialog <= UINT32_MAX - sizeof(ClassixWindowRecord) &&
      allocator.ReadGuestMemory(dialog + offsetof(ClassixWindowRecord, windowKind),
                                &kind, sizeof(kind));
  if (!readable_kind || kind.Get() != 2 ||
      !allocator.ReadGuestMemory(dialog + sizeof(ClassixWindowRecord), &list, sizeof(list))) {
    std::ostringstream error;
    error << "Expected a dialog record in " << caller.function_name()
          << " at 0x" << std::hex << dialog;
    if (readable_kind) error << " (window kind " << std::dec << kind.Get() << ")";
    throw std::invalid_argument(error.str());
  }
  if (!list.Get()) return {0, nullptr, {}};
  Common::UInt32 data;
  if (!allocator.GetDetails(list.Get()) || allocator.GetAllocationOffset(list.Get()) != 0 ||
      !allocator.ReadGuestMemory(list.Get(), &data, sizeof(data)) ||
      data.Get() != list.Get() + sizeof(Common::UInt32))
    throw std::runtime_error("Invalid dialog item list handle");
  const auto details = allocator.GetDetails(data.Get());
  if (!details) throw std::runtime_error("Invalid dialog item list");
  const size_t offset = allocator.GetAllocationOffset(data.Get());
  if (offset > details->Size()) throw std::runtime_error("Invalid dialog item list size");
  const auto* bytes = allocator.ToPointer<const uint8_t>(data.Get());
  return {list.Get(), bytes, parse_items(bytes, details->Size() - offset)};
}

void require_output(Common::Allocator& allocator, uint32_t address, size_t size) {
  if (!allocator.IsGuestMemoryAccessible(address, size))
    throw std::invalid_argument("Invalid dialog output pointer");
}

void store_edited_text(InterfaceLib::Globals* globals, const ClassixDialogTextResult& result) {
  auto item = globals->dialogTextItems.find(result.handle);
  if (!result.success || item == globals->dialogTextItems.end() ||
      result.length > sizeof(result.text))
    throw std::runtime_error("Cannot synchronize dialog edit text");
  auto& allocator = globals->allocator;
  auto* bytes = allocator.Allocate("Dialog edited text", result.length);
  if (result.length) std::memcpy(bytes, result.text, result.length);
  const uint32_t previous = item->second.replacementData;
  item->second.replacementData = allocator.ToIntPtr(bytes);
  allocator.ToPointer<Common::UInt32>(result.handle)->Set(item->second.replacementData);
  if (previous) allocator.Deallocate(allocator.ToPointer<void>(previous));
}

bool editable_text_handle(InterfaceLib::Globals* globals, uint32_t handle) {
  const auto found = globals->dialogTextItems.find(handle);
  if (found == globals->dialogTextItems.end()) return false;
  const auto list = dialog_items(globals, found->second.dialog);
  for (const auto& item : list.items) {
    Common::UInt32 value;
    std::memcpy(&value, list.bytes + item.offset, sizeof(value));
    if (value.Get() == handle) return item.type == 16;
  }
  return false;
}

ClassixDialogTextResult edit_text(InterfaceLib::Globals* globals, uint32_t dialog,
    uint32_t handle, ClassixDialogTextAction action, int16_t start = 0, int16_t end = 0,
    uint32_t message = 0, uint16_t modifiers = 0) {
  return globals->ipc().PerformAction<ClassixDialogTextResult>(
      InterfaceLib::IPCMessage::DialogTextEdit, dialog, handle, action,
      start, end, message, modifiers);
}

void sync_dialog_text(InterfaceLib::Globals* globals, uint32_t dialog) {
  const auto list = dialog_items(globals, dialog);
  for (const auto& item : list.items) {
    if (item.type != 16) continue;
    Common::UInt32 handle;
    std::memcpy(&handle, list.bytes + item.offset, sizeof(handle));
    store_edited_text(globals, edit_text(globals, dialog, handle.Get(), ClassixDialogTextAction::Read));
  }
}

void draw_images(InterfaceLib::Globals* globals, uint32_t dialog,
                 const DialogItems& list) {
  auto& previous = globals->grafPorts.GetCurrentPort();
  auto& port = *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(dialog);
  globals->grafPorts.SetCurrentPort(port);
  struct RestorePort {
    InterfaceLib::Globals* globals;
    InterfaceLib::UGrafPort& previous;
    ~RestorePort() { globals->grafPorts.SetCurrentPort(previous); }
  } restore{globals, previous};
  for (const auto& item : list.items) {
    if (item.type != 32 && item.type != 64) continue;
    Common::UInt32 handle;
    std::memcpy(&handle, list.bytes + item.offset, sizeof(handle));
    if (!handle.Get()) continue;
    if (!globals->allocator.GetDetails(handle.Get()))
      throw std::runtime_error("Invalid dialog image handle");
    if (item.type == 64) {
      PPCVM::MachineState picture{};
      picture.r3 = handle.Get();
      picture.r4 = globals->allocator.ToIntPtr(list.bytes + item.offset + 4);
      InterfaceLib_DrawPicture(globals, &picture);
      continue;
    }
    Common::UInt32 data;
    if (!globals->allocator.ReadGuestMemory(handle.Get(), &data, sizeof(data)))
      throw std::runtime_error("Invalid dialog icon handle");
    const auto details = globals->allocator.GetDetails(data.Get());
    if (!details || globals->allocator.GetAllocationOffset(data.Get()) > details->Size() ||
        details->Size() - globals->allocator.GetAllocationOffset(data.Get()) < 128 ||
        !globals->allocator.IsGuestMemoryAccessible(data.Get(), 128))
      throw std::runtime_error("Invalid dialog ICON resource");
    CFDataRef bytes = CFDataCreate(nullptr, globals->allocator.ToPointer<const uint8_t>(data.Get()), 128);
    if (!bytes) throw std::runtime_error("Cannot copy dialog ICON resource");
    CGDataProviderRef provider = CGDataProviderCreateWithCFData(bytes);
    CFRelease(bytes);
    if (!provider) throw std::runtime_error("Cannot create dialog ICON provider");
    CGColorSpaceRef colors = CGColorSpaceCreateDeviceGray();
    if (!colors) {
      CGDataProviderRelease(provider);
      throw std::runtime_error("Cannot create dialog ICON color space");
    }
    const CGFloat decode[] = {1, 0};
    CGImageRef image = CGImageCreate(32, 32, 1, 1, 4, colors, kCGImageAlphaNone,
                                     provider, decode, false, kCGRenderingIntentDefault);
    CGColorSpaceRelease(colors);
    CGDataProviderRelease(provider);
    if (!image) throw std::runtime_error("Cannot create dialog ICON image");
    CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
    if (!context) {
      CGImageRelease(image);
      throw std::runtime_error("Dialog has no graphics context");
    }
    const auto& rect = item.bounds;
    const CGRect destination = CGRectMake(rect.left.Get(),
        static_cast<CGFloat>(CGBitmapContextGetHeight(context)) - rect.bottom.Get(),
        rect.right.Get() - rect.left.Get(), rect.bottom.Get() - rect.top.Get());
    CGContextSaveGState(context);
    CGContextSetInterpolationQuality(context, kCGInterpolationNone);
    CGContextDrawImage(context, destination, image);
    CGContextRestoreGState(context);
    CGImageRelease(image);
    CGContextFlush(context);
    if (!globals->grafPorts.UpdateRegion(port, destination))
      globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetDirtyRect,
          dialog, globals->grafPorts.SurfaceRect(port, destination));
  }
}

void draw_user_items(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                     uint32_t dialog) {
  auto& previous = globals->grafPorts.GetCurrentPort();
  globals->grafPorts.SetCurrentPort(*globals->allocator.ToPointer<InterfaceLib::UGrafPort>(dialog));
  struct RestorePort {
    InterfaceLib::Globals* globals;
    InterfaceLib::UGrafPort& previous;
    ~RestorePort() { globals->grafPorts.SetCurrentPort(previous); }
  } restore{globals, previous};
  for (size_t i = 0;; ++i) {
    const auto list = dialog_items(globals, dialog);
    if (i >= list.items.size()) break;
    const auto& item = list.items[i];
    if (item.type != 0) continue;
    Common::UInt32 procedure;
    std::memcpy(&procedure, list.bytes + item.offset, sizeof(procedure));
    if (!procedure.Get()) continue;
    if (trace_dialog_drawing()) {
      static unsigned count = 0;
      if (count++ < 256)
        std::fprintf(stderr, "CLASSIX_DIALOG_USER_DRAW dialog=0x%08x item=%zu proc=0x%08x\n",
                     dialog, i + 1, procedure.Get());
    }
    PPCVM::MachineState callback = *state;
    callback.r3 = procedure.Get();
    callback.r4 = 0x02c0;
    callback.r5 = dialog;
    callback.r6 = static_cast<uint32_t>(i + 1);
    InterfaceLib_CallUniversalProc(globals, &callback);
  }
}
}

void classix_draw_dialog(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const uint32_t dialog = state->r3;
  const auto list = dialog_items(globals, dialog);
  if (trace_dialog_drawing()) {
    static unsigned count = 0;
    if (count++ < 128)
      std::fprintf(stderr, "CLASSIX_DIALOG_DRAW dialog=0x%08x items=%zu caller=0x%08x\n",
                   dialog, list.items.size(), state->lr);
  }
  auto& port = *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(dialog);
  const auto& bounds = port.IsColor() ? port.color.portRect : port.gray.portRect;
  const int width = bounds.right.Get() - bounds.left.Get();
  const int height = bounds.bottom.Get() - bounds.top.Get();
  if (width > 0 && height > 0) {
    const CGRect dirty = CGRectMake(0, 0, width, height);
    globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetDirtyRect,
        dialog, globals->grafPorts.SurfaceRect(port, dirty));
  }
  draw_images(globals, dialog, list);
  draw_user_items(globals, state, dialog);
  InterfaceLib_DrawControls(globals, state);
  globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::RefreshWindows);
}

void classix_count_ditl(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  state->r3 = static_cast<uint32_t>(dialog_items(globals, state->r3).items.size());
}

void classix_find_dialog_item(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const auto list = dialog_items(globals, state->r3);
  const int16_t v = static_cast<int16_t>(state->r4 >> 16);
  const int16_t h = static_cast<int16_t>(state->r4);
  state->r3 = static_cast<uint32_t>(-1);
  for (size_t i = 0; i < list.items.size(); ++i) {
    const auto& bounds = list.items[i].bounds;
    if (v >= bounds.top.Get() && v < bounds.bottom.Get() &&
        h >= bounds.left.Get() && h < bounds.right.Get()) {
      state->r3 = static_cast<uint32_t>(i);
      break;
    }
  }
}

void classix_get_dialog_item(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  const auto list = dialog_items(globals, state->r3);
  const int16_t number = static_cast<int16_t>(state->r4);
  if (number <= 0 || static_cast<size_t>(number) > list.items.size())
    throw std::out_of_range("Invalid dialog item number");
  require_output(allocator, state->r5, sizeof(Common::SInt16));
  require_output(allocator, state->r6, sizeof(Common::UInt32));
  require_output(allocator, state->r7, sizeof(InterfaceLib::Rect));
  const Item& item = list.items[number - 1];
  *allocator.ToPointer<Common::SInt16>(state->r5) =
      static_cast<int16_t>(list.bytes[item.offset + 12]);
  std::memcpy(allocator.ToPointer<void>(state->r6), list.bytes + item.offset,
              sizeof(Common::UInt32));
  if (item.type != 0 && std::getenv("COCAINE_FAULT_CODE") &&
      !allocator.ToPointer<Common::UInt32>(state->r6)->Get())
    std::fprintf(stderr,
        "cocaine: GetDialogItem returned a null handle: dialog=0x%08x item=%d type=0x%02x caller=0x%08x\n",
        state->r3, number, list.bytes[item.offset + 12], state->lr);
  *allocator.ToPointer<InterfaceLib::Rect>(state->r7) = item.bounds;
}

void classix_set_dialog_item(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  const auto list = dialog_items(globals, state->r3);
  const int16_t number = static_cast<int16_t>(state->r4);
  if (number <= 0 || static_cast<size_t>(number) > list.items.size())
    throw std::out_of_range("Invalid dialog item number");
  const auto& item = list.items[number - 1];
  if (item.type != 0 || (state->r5 & 0x7f) != 0 || state->r5 > 0xff)
    throw std::runtime_error("SetDialogItem currently supports user items only");
  require_output(allocator, state->r7, sizeof(InterfaceLib::Rect));
  auto* bytes = allocator.ToPointer<uint8_t>(
      allocator.ToIntPtr(list.bytes) + static_cast<uint32_t>(item.offset));
  const Common::UInt32 procedure(state->r6);
  std::memcpy(bytes, &procedure, sizeof(procedure));
  std::memcpy(bytes + 4, allocator.ToPointer<const InterfaceLib::Rect>(state->r7),
              sizeof(InterfaceLib::Rect));
  bytes[12] = static_cast<uint8_t>(state->r5);
  if (trace_dialog_drawing()) {
    static unsigned count = 0;
    if (count++ < 256)
      std::fprintf(stderr,
          "CLASSIX_DIALOG_SET_USER dialog=0x%08x item=%d proc=0x%08x caller=0x%08x\n",
          state->r3, number, state->r6, state->lr);
  }
}

void classix_get_dialog_item_text(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  if (editable_text_handle(globals, state->r3)) {
    const uint32_t dialog = globals->dialogTextItems.at(state->r3).dialog;
    store_edited_text(globals, edit_text(globals, dialog, state->r3, ClassixDialogTextAction::Read));
  }
  Common::UInt32 data;
  if (!allocator.ReadGuestMemory(state->r3, &data, sizeof(data)))
    throw std::invalid_argument("Invalid dialog text handle");
  if (state->r3 <= UINT32_MAX - sizeof(Common::UInt32) &&
      data.Get() == state->r3 + sizeof(Common::UInt32)) {
    const auto handle = allocator.GetDetails(state->r3);
    if (handle && allocator.GetAllocationOffset(state->r3) + sizeof(Common::UInt32) ==
                      handle->Size()) {
      require_output(allocator, state->r4, 1);
      *allocator.ToPointer<uint8_t>(state->r4) = 0;
      return;
    }
  }
  const auto details = allocator.GetDetails(data.Get());
  if (!details) throw std::invalid_argument("Invalid dialog text data");
  const size_t offset = allocator.GetAllocationOffset(data.Get());
  if (offset > details->Size()) throw std::invalid_argument("Invalid dialog text size");
  const size_t length = std::min<size_t>(255, details->Size() - offset);
  require_output(allocator, state->r4, length + 1);
  auto* output = allocator.ToPointer<uint8_t>(state->r4);
  output[0] = static_cast<uint8_t>(length);
  std::memcpy(output + 1, allocator.ToPointer<const uint8_t>(data.Get()), length);
}

void classix_select_dialog_item_text(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const auto list = dialog_items(globals, state->r3);
  const int16_t number = static_cast<int16_t>(state->r4);
  if (number <= 0 || static_cast<size_t>(number) > list.items.size())
    throw std::out_of_range("Invalid dialog item number");
  const auto& item = list.items[number - 1];
  if (item.type != 16 || !item.enabled) return;
  Common::UInt32 handle;
  std::memcpy(&handle, list.bytes + item.offset, sizeof(handle));
  const auto result = edit_text(globals, state->r3, handle.Get(), ClassixDialogTextAction::Select,
      static_cast<int16_t>(state->r5), static_cast<int16_t>(state->r6));
  if (!result.success) throw std::runtime_error("Cannot select dialog edit text");
}

void classix_set_dialog_item_text(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  if (!state->r3) return;
  auto& allocator = globals->allocator;
  const auto item = globals->dialogTextItems.find(state->r3);
  if (item == globals->dialogTextItems.end()) {
    std::ostringstream error;
    error << "SetDialogItemText requires a dialog text handle: handle=0x" << std::hex
          << state->r3 << " caller=0x" << state->lr;
    if (const auto details = allocator.GetDetails(state->r3))
      error << " (" << details->GetAllocationName() << "+0x"
            << allocator.GetAllocationOffset(state->r3) << ")";
    throw std::invalid_argument(error.str());
  }
  Common::UInt32 current;
  if (!allocator.ReadGuestMemory(state->r3, &current, sizeof(current)) ||
      current.Get() != (item->second.replacementData ? item->second.replacementData
                                                     : state->r3 + sizeof(Common::UInt32)))
    throw std::invalid_argument("Invalid dialog text handle");
  uint8_t length;
  if (!allocator.ReadGuestMemory(state->r4, &length, 1) ||
      uint64_t{state->r4} + 1 + length > uint64_t{UINT32_MAX} + 1)
    throw std::invalid_argument("Invalid SetDialogItemText string");
  std::string text(length, '\0');
  if (length && !allocator.ReadGuestMemory(state->r4 + 1, text.data(), length))
    throw std::invalid_argument("Invalid SetDialogItemText string");
  auto* data = allocator.Allocate("Dialog item replacement text", length);
  if (length) std::memcpy(data, text.data(), length);
  try {
    if (!globals->ipc().PerformAction<bool>(InterfaceLib::IPCMessage::DialogItemText,
                                            item->second.dialog, state->r3, false, text))
      throw std::runtime_error("Cannot update dialog text in host window");
  } catch (...) {
    allocator.Deallocate(data);
    throw;
  }
  const uint32_t previous = item->second.replacementData;
  item->second.replacementData = allocator.ToIntPtr(data);
  allocator.ToPointer<Common::UInt32>(state->r3)->Set(item->second.replacementData);
  if (previous) allocator.Deallocate(allocator.ToPointer<void>(previous));
}

void classix_set_dialog_default_item(InterfaceLib::Globals* globals,
                                    PPCVM::MachineState* state) {
  const uint32_t dialog = state->r3;
  const auto list = dialog_items(globals, dialog);
  const int16_t number = static_cast<int16_t>(state->r4);
  if (number <= 0 || static_cast<size_t>(number) > list.items.size() ||
      list.items[number - 1].type != 4) {
    state->r3 = static_cast<uint32_t>(-50);
    return;
  }
  if (!globals->ipc().PerformAction<bool>(InterfaceLib::IPCMessage::SetDialogDefaultItem,
                                          dialog, list.items[number - 1].bounds))
    throw std::runtime_error("Cannot find dialog default button in host window");
  globals->dialogDefaultItems[dialog] = number;
  state->r3 = 0;
}

void classix_set_dialog_cancel_item(InterfaceLib::Globals* globals,
                                   PPCVM::MachineState* state) {
  const uint32_t dialog = state->r3;
  const auto list = dialog_items(globals, dialog);
  const int16_t number = static_cast<int16_t>(state->r4);
  if (number <= 0 || static_cast<size_t>(number) > list.items.size() ||
      list.items[number - 1].type != 4) {
    state->r3 = static_cast<uint32_t>(-50);
    return;
  }
  globals->dialogCancelItems[dialog] = number;
  state->r3 = 0;
}

namespace {
bool selectable_control(InterfaceLib::Globals* globals, const DialogItems& list,
                        int16_t number) {
  if (number <= 0 || static_cast<size_t>(number) > list.items.size()) return false;
  const Item& item = list.items[number - 1];
  if (item.type < 4 || item.type > 6) return false;
  Common::UInt32 handle;
  std::memcpy(&handle, list.bytes + item.offset, sizeof(handle));
  const auto* control = classix_control_record(globals, handle.Get());
  if (!control)
    throw std::runtime_error("Invalid dialog control");
  return control->visible && control->hilite != -1;
}

bool standard_filter(InterfaceLib::Globals* globals, uint32_t dialog,
                     const InterfaceLib::EventRecord& event, uint32_t output) {
  const auto type = event.what.Get();
  if (type != static_cast<uint16_t>(InterfaceLib::EventCode::keyDown) &&
      type != static_cast<uint16_t>(InterfaceLib::EventCode::autoKey))
    return false;
  const uint8_t character = static_cast<uint8_t>(event.message.Get());
  const bool command = (event.modifiers.Get() & 0x100) != 0;
  int16_t number;
  if (!command && (character == '\r' || character == 3)) {
    const auto selected = globals->dialogDefaultItems.find(dialog);
    number = selected == globals->dialogDefaultItems.end() ? 1 : selected->second;
  } else if ((!command && character == 0x1b) || (command && character == '.')) {
    const auto selected = globals->dialogCancelItems.find(dialog);
    number = selected == globals->dialogCancelItems.end() ? 2 : selected->second;
  } else {
    return false;
  }
  const auto list = dialog_items(globals, dialog);
  if (!selectable_control(globals, list, number)) return false;
  *globals->allocator.ToPointer<Common::SInt16>(output) = number;
  return true;
}
}

void classix_standard_dialog_filter(InterfaceLib::Globals* globals,
                                    PPCVM::MachineState* state) {
  require_output(globals->allocator, state->r4, sizeof(InterfaceLib::EventRecord));
  require_output(globals->allocator, state->r5, sizeof(Common::SInt16));
  dialog_items(globals, state->r3);
  const auto event = *globals->allocator.ToPointer<InterfaceLib::EventRecord>(state->r4);
  state->r3 = standard_filter(globals, state->r3, event, state->r5);
}

void classix_modal_dialog(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const uint32_t filter = state->r3;
  const uint32_t output = state->r4;
  require_output(globals->allocator, output, sizeof(Common::SInt16));
  const uint32_t dialog =
      globals->ipc().PerformAction<uint32_t>(InterfaceLib::IPCMessage::FindFrontWindow);
  try {
    dialog_items(globals, dialog);
  } catch (const std::invalid_argument& error) {
    std::ostringstream message;
    message << error.what() << " caller=0x" << std::hex << state->lr
            << " current-port=0x"
            << globals->allocator.ToIntPtr(&globals->grafPorts.GetCurrentPort());
    unsigned count = 0;
    for (const auto& [address, allocations] : globals->windowRegionAllocations) {
      if (count++ == 32) {
        message << " (additional windows omitted)";
        break;
      }
      ClassixWindowRecord record{};
      if (!globals->allocator.ReadGuestMemory(address, &record, sizeof(record))) {
        message << " window=0x" << std::hex << address << " unreadable";
        continue;
      }
      message << " window=0x" << std::hex << address
              << " kind=" << std::dec << record.windowKind.Get()
              << " visible=" << unsigned(record.visible);
    }
    throw std::invalid_argument(message.str());
  }
  auto eventStorage = globals->allocator.AllocateAuto("Modal dialog event",
                                                      sizeof(InterfaceLib::EventRecord));
  const uint32_t eventAddress = globals->allocator.ToIntPtr(eventStorage.ToPointer<void>());
  auto& previous = globals->grafPorts.GetCurrentPort();
  globals->grafPorts.SetCurrentPort(*globals->allocator.ToPointer<InterfaceLib::UGrafPort>(dialog));
  struct RestorePort {
    InterfaceLib::Globals* globals;
    InterfaceLib::UGrafPort& previous;
    ~RestorePort() { globals->grafPorts.SetCurrentPort(previous); }
  } restore{globals, previous};
  std::unordered_set<uint32_t> deferredUpdates;
  auto restoreUpdates = [&] {
    for (uint32_t window : deferredUpdates) {
      if (globals->windowRegionAllocations.count(window))
        globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::InvalidateWindow, window);
    }
  };
  auto finish = [&] {
    sync_dialog_text(globals, dialog);
    restoreUpdates();
  };
  int16_t pressed = 0;
  try {
  for (;;) {
    PPCVM::MachineState wait = *state;
    wait.r3 = static_cast<uint16_t>(InterfaceLib::EventMask::everyEvent);
    wait.r4 = eventAddress;
    wait.r5 = 6;
    wait.r6 = 0;
    InterfaceLib_WaitNextEvent(globals, &wait);
    const auto original = *globals->allocator.ToPointer<InterfaceLib::EventRecord>(eventAddress);
    if (filter) {
      PPCVM::MachineState callback = *state;
      callback.r3 = filter;
      callback.r4 = 0x0fd0;
      callback.r5 = dialog;
      callback.r6 = eventAddress;
      callback.r7 = output;
      InterfaceLib_CallUniversalProc(globals, &callback);
      if (original.what.Get() == static_cast<uint16_t>(InterfaceLib::EventCode::updateEvent) &&
          trace_dialog_drawing()) {
        static unsigned count = 0;
        if (count++ < 128) {
          const auto* after = globals->allocator.ToPointer<InterfaceLib::EventRecord>(eventAddress);
          std::fprintf(stderr,
              "CLASSIX_DIALOG_FILTER dialog=0x%08x filter=0x%08x update=0x%08x handled=%u after=%u,0x%08x\n",
              dialog, filter, original.message.Get(), static_cast<uint8_t>(callback.r3),
              after->what.Get(), after->message.Get());
        }
      }
      if (static_cast<uint8_t>(callback.r3)) {
        finish();
        return;
      }
    } else if (standard_filter(globals, dialog,
                   *globals->allocator.ToPointer<InterfaceLib::EventRecord>(eventAddress),
                   output)) {
      finish();
      return;
    }
    const auto event = *globals->allocator.ToPointer<InterfaceLib::EventRecord>(eventAddress);
    const auto type = static_cast<InterfaceLib::EventCode>(event.what.Get());
    if (original.what.Get() == static_cast<uint16_t>(InterfaceLib::EventCode::updateEvent) &&
        (original.message.Get() != dialog || type != InterfaceLib::EventCode::updateEvent ||
         event.message.Get() != dialog)) {
      const uint32_t window = original.message.Get();
      if (globals->windowRegionAllocations.count(window)) {
        deferredUpdates.insert(window);
        globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::ClearWindowUpdates, window);
      }
    }
    if (type == InterfaceLib::EventCode::updateEvent && event.message.Get() == dialog) {
      PPCVM::MachineState update = *state;
      update.r3 = dialog;
      InterfaceLib_BeginUpdate(globals, &update);
      update.r3 = dialog;
      classix_draw_dialog(globals, &update);
      update.r3 = dialog;
      InterfaceLib_EndUpdate(globals, &update);
    } else if (type == InterfaceLib::EventCode::mouseDown ||
               type == InterfaceLib::EventCode::mouseUp) {
      PPCVM::MachineState point = *state;
      point.r3 = eventAddress + offsetof(InterfaceLib::EventRecord, where);
      InterfaceLib_GlobalToLocal(globals, &point);
      const auto* local = globals->allocator.ToPointer<InterfaceLib::Point>(point.r3);
      const auto list = dialog_items(globals, dialog);
      int16_t hit = 0;
      for (size_t i = 0; i < list.items.size(); ++i) {
        const auto& bounds = list.items[i].bounds;
        if (local->v.Get() >= bounds.top.Get() && local->v.Get() < bounds.bottom.Get() &&
            local->h.Get() >= bounds.left.Get() && local->h.Get() < bounds.right.Get()) {
          hit = static_cast<int16_t>(i + 1);
          break;
        }
      }
      if (type == InterfaceLib::EventCode::mouseDown) {
        pressed = selectable_control(globals, list, hit) ? hit : 0;
        if (hit && list.items[hit - 1].enabled && list.items[hit - 1].type == 16) {
          Common::UInt32 handle;
          std::memcpy(&handle, list.bytes + list.items[hit - 1].offset, sizeof(handle));
          if (!edit_text(globals, dialog, handle.Get(), ClassixDialogTextAction::Focus).success)
            throw std::runtime_error("Cannot focus dialog edit text");
          continue;
        }
        if (hit && list.items[hit - 1].enabled &&
            list.items[hit - 1].type != 4 && list.items[hit - 1].type != 5 &&
            list.items[hit - 1].type != 6) {
          *globals->allocator.ToPointer<Common::SInt16>(output) = hit;
          finish();
          return;
        }
      } else {
        if (pressed && hit == pressed && selectable_control(globals, list, hit)) {
          *globals->allocator.ToPointer<Common::SInt16>(output) = hit;
          finish();
          return;
        }
        pressed = 0;
      }
    } else if (type == InterfaceLib::EventCode::keyDown ||
               type == InterfaceLib::EventCode::autoKey) {
      const auto list = dialog_items(globals, dialog);
      if (std::any_of(list.items.begin(), list.items.end(),
                      [](const Item& item) { return item.type == 16 && item.enabled; })) {
        const auto result = edit_text(globals, dialog, 0, ClassixDialogTextAction::Key,
            0, 0, event.message.Get(), event.modifiers.Get());
        if (result.success) store_edited_text(globals, result);
      }
    }
  }
  } catch (...) {
    restoreUpdates();
    throw;
  }
}

namespace {
uint32_t create_dialog(InterfaceLib::Globals* globals, const InterfaceLib::Rect& bounds,
                       const std::string& title, uint16_t ditl_id, bool visible,
                       int16_t proc_id, uint32_t behind, bool close_box, uint32_t refcon) {
  if (bounds.right.Get() <= bounds.left.Get() || bounds.bottom.Get() <= bounds.top.Get())
    throw std::runtime_error("Invalid dialog bounds");
  auto* ditl = globals->resources().GetRawResource("DITL", ditl_id);
  if (!ditl) {
    return 0;
  }
  const uint8_t* data = ditl->begin();
  const size_t size = static_cast<size_t>(ditl->end() - data);
  auto items = parse_items(data, size);
  if (trace_dialog_drawing()) {
    static unsigned count = 0;
    if (count++ < 128)
      std::fprintf(stderr, "CLASSIX_DIALOG_CREATE ditl=%d size=%dx%d items=%zu visible=%d\n",
                   static_cast<int16_t>(ditl_id), bounds.right.Get() - bounds.left.Get(),
                   bounds.bottom.Get() - bounds.top.Get(), items.size(), visible);
  }
  for (auto& item : items) {
    if (item.type != 8) continue;
    std::string expanded;
    for (size_t i = 0; i < item.text.size(); ++i) {
      if (item.text[i] == '^' && i + 1 < item.text.size() &&
          item.text[i + 1] >= '0' && item.text[i + 1] <= '3') {
        expanded += globals->dialogParams[item.text[++i] - '0'];
      } else {
        expanded += item.text[i];
      }
    }
    item.text = std::move(expanded);
  }
  if (!globals->uiChannel)
    throw std::runtime_error("GetNewDialog requires an initialized UI channel");
  if (!globals->quickdrawGlobalsAddress)
    throw std::runtime_error("GetNewDialog requires initialized QuickDraw");
  auto& allocator = globals->allocator;
  std::vector<uint32_t> text_handles;
  text_handles.reserve(items.size());
  auto arguments = allocator.AllocateAuto("Dialog window arguments", sizeof(bounds) + 256);
  auto* args = arguments.ToPointer<uint8_t>();
  auto* handle = allocator.AllocateVariableSize<Common::UInt32, uint8_t>("Dialog item list", size);
  auto* copy = reinterpret_cast<uint8_t*>(handle + 1);
  std::memcpy(copy, data, size);
  handle->Set(allocator.ToIntPtr(copy));
  InterfaceLib::UGrafPort* port;
  try {
    port = classix_allocate_dialog_port(globals, bounds, title);
  } catch (...) {
    allocator.Deallocate(handle);
    throw;
  }
  const uint32_t dialog = allocator.ToIntPtr(port);
  auto* record = reinterpret_cast<ClassixWindowRecord*>(port);
  record->windowKind = 2;
  Common::UInt32 item_handle(allocator.ToIntPtr(handle));
  std::memcpy(reinterpret_cast<uint8_t*>(port) + sizeof(ClassixWindowRecord),
              &item_handle, sizeof(item_handle));
  std::memcpy(args, &bounds, sizeof(bounds));
  args[sizeof(bounds)] = static_cast<uint8_t>(title.size());
  std::memcpy(args + sizeof(bounds) + 1, title.data(), title.size());
  PPCVM::MachineState window{};
  window.r3 = dialog;
  window.r4 = allocator.ToIntPtr(args);
  window.r5 = allocator.ToIntPtr(args + sizeof(bounds));
  window.r6 = visible;
  window.r7 = proc_id;
  window.r8 = behind;
  window.r9 = close_box;
  window.r10 = refcon;
  try {
    InterfaceLib_NewCWindow(globals, &window);
  } catch (...) {
    auto regions = globals->windowRegionAllocations.find(dialog);
    if (regions != globals->windowRegionAllocations.end()) {
      for (uint32_t address : regions->second)
        allocator.Deallocate(allocator.ToPointer<void>(address));
      globals->windowRegionAllocations.erase(regions);
    }
    globals->windowDefinitions.erase(dialog);
    globals->windowInvalidations.erase(dialog);
    globals->windowRefCons.erase(dialog);
    globals->grafPorts.DestroyGrafPort(*port);
    allocator.Deallocate(port);
    allocator.Deallocate(handle);
    throw;
  }
  try {
    for (const auto& item : items) {
      if (item.type == 4 || item.type == 5 || item.type == 6) {
        PPCVM::MachineState control{};
        control.r3 = dialog;
        control.r4 = allocator.ToIntPtr(copy + item.offset + 4);
        control.r5 = allocator.ToIntPtr(copy + item.offset + 13);
        control.r6 = 0;
        control.r7 = 0;
        control.r8 = 0;
        control.r9 = 1;
        control.r10 = item.type - 4;
        classix_new_control(globals, &control, 0);
        classix_control_record(globals, control.r3)->visible = 1;
        globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::CreateControl,
            dialog, static_cast<InterfaceLib::Control::Type>(item.type), item.enabled,
            item.bounds, item.text);
        if (!item.enabled) {
          PPCVM::MachineState hilite{};
          hilite.r3 = control.r3;
          hilite.r4 = 255;
          InterfaceLib_HiliteControl(globals, &hilite);
        }
        Common::UInt32 item_control(control.r3);
        std::memcpy(copy + item.offset, &item_control, sizeof(item_control));
      } else if (item.type == 32 || item.type == 64) {
        const uint16_t resource_id = word(
            reinterpret_cast<const uint8_t*>(item.text.data()));
        auto* resource = globals->resources().GetRawResource(
            item.type == 32 ? "ICON" : "PICT", resource_id);
        if (!resource)
          std::fprintf(stderr, "cocaine: dialog %s resource %d is unavailable\n",
              item.type == 32 ? "ICON" : "PICT", static_cast<int16_t>(resource_id));
        Common::UInt32 item_image(resource ? allocator.ToIntPtr(&resource->handle()) : 0);
        std::memcpy(copy + item.offset, &item_image, sizeof(item_image));
      } else if (item.type == 0) {
        std::memset(copy + item.offset, 0, sizeof(Common::UInt32));
      } else {
        auto* text = allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
            "Dialog item text", item.text.size());
        text_handles.push_back(allocator.ToIntPtr(text));
        auto* bytes = reinterpret_cast<uint8_t*>(text + 1);
        std::memcpy(bytes, item.text.data(), item.text.size());
        text->Set(allocator.ToIntPtr(bytes));
        Common::UInt32 item_text(allocator.ToIntPtr(text));
        std::memcpy(copy + item.offset, &item_text, sizeof(item_text));
        globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::CreateControl,
            dialog, static_cast<InterfaceLib::Control::Type>(item.type), item.enabled,
            item.bounds, item.text);
        const uint32_t text_address = allocator.ToIntPtr(text);
        if (!globals->ipc().PerformAction<bool>(InterfaceLib::IPCMessage::DialogItemText,
                                                dialog, text_address, true, item.text))
          throw std::runtime_error("Cannot bind dialog text to host window");
        globals->dialogTextItems.emplace(text_address,
            InterfaceLib::Globals::DialogTextItem{dialog, 0});
      }
    }
    draw_images(globals, dialog, dialog_items(globals, dialog));
  } catch (...) {
    classix_dispose_dialog_controls(globals, dialog);
    for (uint32_t address : text_handles) {
      globals->dialogTextItems.erase(address);
      allocator.Deallocate(allocator.ToPointer<void>(address));
    }
    allocator.Deallocate(handle);
    PPCVM::MachineState dispose{};
    dispose.r3 = dialog;
    InterfaceLib_DisposeWindow(globals, &dispose);
    throw;
  }
  return dialog;
}
}

void classix_get_new_dialog(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto* dlog = globals->resources().GetRawResource("DLOG", static_cast<uint16_t>(state->r3));
  if (!dlog) {
    state->r3 = 0;
    return;
  }
  if (state->r4)
    throw std::runtime_error("GetNewDialog with caller-supplied storage is not supported");
  const uint8_t* data = dlog->begin();
  const size_t size = static_cast<size_t>(dlog->end() - data);
  if (size < 21 || data[20] > size - 21)
    throw std::runtime_error("Truncated DLOG resource");
  InterfaceLib::Rect bounds{};
  std::memcpy(&bounds, data, sizeof(bounds));
  classix_auto_position(globals, bounds,
      classic_resource_position(std::span<const uint8_t>(data, size), 20),
      static_cast<int16_t>(word(data + 8)));
  state->r3 = create_dialog(globals, bounds,
      std::string(reinterpret_cast<const char*>(data + 21), data[20]),
      word(data + 18), data[10] != 0, static_cast<int16_t>(word(data + 8)),
      state->r5, data[12] != 0, (uint32_t{word(data + 14)} << 16) | word(data + 16));
}

void classix_dispose_dialog(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  auto& allocator = globals->allocator;
  const uint32_t dialog = state->r3;
  const auto list = dialog_items(globals, dialog);
  std::vector<uint32_t> text_handles;
  std::unordered_set<uint32_t> seen_text;
  for (const auto& item : list.items) {
    if (item.type == 8 || item.type == 16) {
      Common::UInt32 text;
      std::memcpy(&text, list.bytes + item.offset, sizeof(text));
      if (!allocator.GetDetails(text.Get()) || allocator.GetAllocationOffset(text.Get()) != 0 ||
          !seen_text.insert(text.Get()).second ||
          !globals->dialogTextItems.count(text.Get()))
        throw std::runtime_error("Invalid dialog text handle");
      text_handles.push_back(text.Get());
    }
  }
  classix_dispose_dialog_controls(globals, dialog);
  globals->dialogDefaultItems.erase(dialog);
  globals->dialogCancelItems.erase(dialog);
  for (uint32_t address : text_handles) {
    const auto item = globals->dialogTextItems.find(address);
    if (item->second.replacementData)
      allocator.Deallocate(allocator.ToPointer<void>(item->second.replacementData));
    globals->dialogTextItems.erase(item);
    allocator.Deallocate(allocator.ToPointer<void>(address));
  }
  allocator.Deallocate(allocator.ToPointer<void>(list.handle));
  InterfaceLib_DisposeWindow(globals, state);
}

void classix_get_alert_stage(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  state->r3 = globals->alertStage;
}

void classix_reset_alert_stage(InterfaceLib::Globals* globals, PPCVM::MachineState*) {
  globals->alertNumber = -1;
  globals->alertStage = 0;
}

void classix_alert(InterfaceLib::Globals* globals, PPCVM::MachineState* state) {
  const uint16_t id = static_cast<uint16_t>(state->r3);
  const uint32_t filter = state->r4;
  auto* resource = globals->resources().GetRawResource("ALRT", id);
  if (!resource) {
    state->r3 = static_cast<uint32_t>(-1);
    return;
  }
  const uint8_t* data = resource->begin();
  if (resource->end() - data < 12)
    throw std::runtime_error("Truncated ALRT resource");
  InterfaceLib::Rect bounds{};
  std::memcpy(&bounds, data, sizeof(bounds));
  // Alerts use the dBoxProc frame; the position word ends the resource.
  if (resource->end() - data >= 14) classix_auto_position(globals, bounds, word(data + 12), 1);
  const uint16_t ditl = word(data + 8);
  if (globals->alertNumber == id)
    globals->alertStage = std::min<int16_t>(3, globals->alertStage + 1);
  else {
    globals->alertNumber = id;
    globals->alertStage = 0;
  }
  const uint16_t stage = (word(data + 10) >> (4 * globals->alertStage)) & 15;
  for (unsigned i = 0; i < (stage & 3); ++i) {
    PPCVM::MachineState beep{};
    beep.r3 = 1;
    InterfaceLib_SysBeep(globals, &beep);
  }
  if (!(stage & 4)) {
    state->r3 = static_cast<uint32_t>(-1);
    return;
  }
  auto& previous = globals->grafPorts.GetCurrentPort();
  const uint32_t dialog = create_dialog(globals, bounds, "", ditl, true, 1,
                                        UINT32_MAX, false, 0);
  if (!dialog) {
    state->r3 = static_cast<uint32_t>(-1);
    return;
  }
  int16_t result;
  try {
    PPCVM::MachineState call{};
    call.r3 = dialog;
    call.r4 = (stage & 8) ? 2 : 1;
    classix_set_dialog_default_item(globals, &call);
    auto output = globals->allocator.AllocateAuto("Alert item hit", sizeof(Common::SInt16));
    call = *state;
    call.r3 = filter;
    call.r4 = globals->allocator.ToIntPtr(output.ToPointer<void>());
    classix_modal_dialog(globals, &call);
    result = output.ToPointer<Common::SInt16>()->Get();
  } catch (...) {
    PPCVM::MachineState dispose{};
    dispose.r3 = dialog;
    classix_dispose_dialog(globals, &dispose);
    globals->grafPorts.SetCurrentPort(previous);
    throw;
  }
  PPCVM::MachineState dispose{};
  dispose.r3 = dialog;
  classix_dispose_dialog(globals, &dispose);
  globals->grafPorts.SetCurrentPort(previous);
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(result));
}
