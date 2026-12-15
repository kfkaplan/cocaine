#include "kernel/hooks.h"
#include "kernel/process.h"
#include "viewer/integrate.h"

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cmath>
#include <cstring>
#include <map>
#include <algorithm>
#include <chrono>
#include <set>
#include <string>
#include <vector>

namespace {
struct Selection {
  u32 object = 0, index = 0;
  bool cocoa = false;
  bool operator==(const Selection&) const = default;
};
struct Bridge {
  bool installing = false, installed = false, busy = false;
  u32 scratch = 0, app = 0;
  u32 descriptor = 0;
  int socket = -1;
  std::string path;
  std::map<std::string, u32> selectors;
  IntegratedMenus published;
  std::vector<Selection> selections;
  // Each window's frame as last described to the viewer, by window id, with
  // what it was worked out from (Cocoa's style mask or Carbon's attributes
  // and class), so it is worked out again only when that changes.
  struct Described {
    u32 key = 0, frame = 0, parent = 0;
  };
  std::map<u32, Described> described;
  std::chrono::steady_clock::time_point walked{}, menus_due{};
};
Bridge bridge;

u32 selector(GuestCall& c, const char* name) {
  auto found = bridge.selectors.find(name);
  if (found != bridge.selectors.end()) return found->second;
  const u32 text = c.scratch((u32)strlen(name) + 1);
  if (!text) return 0;
  c.mem.copy_out(text, name, strlen(name) + 1);
  const u32 sel = c.call(c.symbol("sel_registerName"), {text});
  bridge.selectors[name] = sel;
  return sel;
}
u32 message(GuestCall& c, u32 object, const char* name,
            std::initializer_list<u32> args = {}) {
  std::vector<Process::GuestArg> words = {{object}, {selector(c, name)}};
  for (u32 arg : args) words.push_back({arg});
  return c.process.call_guest_args(c.thread, c.symbol("objc_msgSend"), words);
}
// A message returning a structure (an NSRect) at `out`.
void message_stret(GuestCall& c, u32 out, u32 object, const char* name,
                   std::initializer_list<u32> args = {}) {
  std::vector<Process::GuestArg> words = {{out}, {object}, {selector(c, name)}};
  for (u32 arg : args) words.push_back({arg});
  c.process.call_guest_args(c.thread, c.symbol("objc_msgSend_stret"), words);
}
float word_float(u32 word) {
  float value;
  memcpy(&value, &word, 4);
  return value;
}
u32 float_word(float value) {
  u32 word;
  memcpy(&word, &value, 4);
  return word;
}
std::string cf_string(GuestCall& c, u32 value) {
  if (!value) return {};
  const u32 at = bridge.scratch;
  if (!c.call(c.symbol("CFStringGetCString"), {value, at, 4096, 0x08000100})) {
    log_warn("integrated menu title cannot be converted to UTF-8");
    return {};
  }
  std::string text;
  c.mem.read_cstr(at, text, 4096);
  return text;
}
void cocoa_menu(GuestCall& c, u32 menu, u32 parent, IntegratedMenus& result,
                std::vector<Selection>& selections, unsigned depth) {
  if (!menu || depth > 16 || result.items.size() >= 4096) return;
  message(c, menu, "update");
  const u32 count = message(c, menu, "numberOfItems");
  for (u32 index = 0; index < count && result.items.size() < 4096; ++index) {
    const u32 item = message(c, menu, "itemAtIndex:", {index});
    if (!item || message(c, item, "isHidden")) continue;
    IntegratedMenuItem record;
    record.id = (u32)result.items.size() + 1;
    record.parent = parent;
    record.title = cf_string(c, message(c, item, "title"));
    if (message(c, item, "isEnabled")) record.flags |= kIntegratedMenuEnabled;
    if (message(c, item, "state")) record.flags |= kIntegratedMenuChecked;
    if (message(c, item, "isSeparatorItem")) record.flags |= kIntegratedMenuSeparator;
    const u32 key = message(c, item, "keyEquivalent");
    if (key && message(c, key, "length") == 1)
      record.key = message(c, key, "characterAtIndex:", {0});
    const u32 modifiers = message(c, item, "keyEquivalentModifierMask");
    record.modifiers = ((modifiers >> 20) & 1) | (((modifiers >> 17) & 1) << 1) |
                       (((modifiers >> 19) & 1) << 2) | (((modifiers >> 18) & 1) << 3);
    result.items.push_back(record);
    selections.push_back({item, 0, true});
    cocoa_menu(c, message(c, item, "submenu"), record.id, result, selections, depth + 1);
  }
}
void carbon_menu(GuestCall& c, u32 menu, u32 parent, IntegratedMenus& result,
                 std::vector<Selection>& selections, unsigned depth) {
  if (!menu || depth > 16 || result.items.size() >= 4096) return;
  const u32 count = c.call(c.symbol("CountMenuItems"), {menu});
  const u32 at = bridge.scratch + 4096;
  for (u32 index = 1; index <= count && result.items.size() < 4096; ++index) {
    c.mem.w32(at, 0);
    c.call(c.symbol("GetMenuItemAttributes"), {menu, index, at});
    const u32 attributes = c.mem.r32(at);
    if (attributes & (1 << 5)) continue;
    IntegratedMenuItem record;
    record.id = (u32)result.items.size() + 1;
    record.parent = parent;
    c.mem.w32(at, 0);
    if (!c.call(c.symbol("CopyMenuItemTextAsCFString"), {menu, index, at})) {
      const u32 text = c.mem.r32(at);
      record.title = cf_string(c, text);
      if (text) c.call(c.symbol("CFRelease"), {text});
    }
    if (c.call(c.symbol("IsMenuItemEnabled"), {menu, index}))
      record.flags |= kIntegratedMenuEnabled;
    if (attributes & (1 << 6)) record.flags |= kIntegratedMenuSeparator;
    c.mem.w16(at, 0);
    c.call(c.symbol("GetItemMark"), {menu, index, at});
    if (c.mem.r16(at)) record.flags |= kIntegratedMenuChecked;
    c.mem.w16(at, 0);
    c.call(c.symbol("GetMenuItemCommandKey"), {menu, index, 0, at});
    record.key = c.mem.r16(at);
    c.mem.w8(at, 0);
    c.call(c.symbol("GetMenuItemModifiers"), {menu, index, at});
    const u32 mods = c.mem.r8(at);
    record.modifiers = ((mods & 8) ? 0 : 1) | ((mods & 1) << 1) |
                       ((mods & 2) << 1) | ((mods & 4) << 1);
    result.items.push_back(record);
    selections.push_back({menu, index, false});
    c.mem.w32(at, 0);
    c.call(c.symbol("GetMenuItemHierarchicalMenu"), {menu, index, at});
    carbon_menu(c, c.mem.r32(at), record.id, result, selections, depth + 1);
  }
}

void publish(GuestCall& c) {
  IntegratedMenus next;
  std::vector<Selection> selections;
  const u32 nsapp = c.symbol("NSApp");
  if (nsapp && c.mem.range_ok(nsapp, 4) && c.symbol("objc_msgSend")) {
    bridge.app = c.mem.r32(nsapp);
    if (bridge.app) {
      next.active = message(c, bridge.app, "isActive") != 0;
      cocoa_menu(c, message(c, bridge.app, "mainMenu"), 0, next, selections, 0);
    }
  }
  if (next.items.empty() && c.symbol("GetMenuBar")) {
    const u32 at = bridge.scratch + 4096;
    c.call(c.symbol("GetCurrentProcess"), {at});
    c.call(c.symbol("GetFrontProcess"), {at + 8});
    next.active = c.call(c.symbol("SameProcess"), {at, at + 8, at + 16}) == 0 &&
                  c.mem.r8(at + 16) != 0;
    const u32 handle = c.call(c.symbol("GetMenuBar"), {});
    if (handle && c.mem.range_ok(handle, 4)) {
      const u32 bar = c.mem.r32(handle);
      if (c.mem.range_ok(bar, 6)) {
        const u32 last = c.mem.r16(bar);
        for (u32 offset = 6; offset <= last && offset < 4096; offset += 6) {
          if (!c.mem.range_ok(bar + offset, 6)) break;
          const u32 menu = c.mem.r32(bar + offset);
          c.mem.w32(at, 0);
          c.call(c.symbol("CopyMenuTitleAsCFString"), {menu, at});
          const u32 title = c.mem.r32(at);
          IntegratedMenuItem root{(u32)next.items.size() + 1, 0, kIntegratedMenuEnabled,
                                  0, 0, cf_string(c, title)};
          if (title) c.call(c.symbol("CFRelease"), {title});
          next.items.push_back(root);
          selections.push_back({menu, 0, false});
          carbon_menu(c, menu, root.id, next, selections, 0);
        }
      }
      c.call(c.symbol("DisposeHandle"), {handle});
    }
  }
  // Full screen in Leopard (Carbon's SetSystemUIMode, which Cocoa's full
  // screen uses too) hides the menu bar and Dock: the viewer does the same
  // on the Mac while this program is the active one.
  if (const u32 get = c.symbol("GetSystemUIMode")) {
    const u32 at = bridge.scratch + 4096;
    c.mem.w32(at, 0);
    c.mem.w32(at + 4, 0);
    c.call(get, {at, at + 4});
    next.ui_mode = c.mem.r32(at);
    next.ui_options = c.mem.r32(at + 4);
    if (next.ui_mode > 255) next.ui_mode = 0;
  }
  if (next.items.empty() && bridge.published.items.empty()) return;
  if (next.items == bridge.published.items && next.active == bridge.published.active &&
      next.ui_mode == bridge.published.ui_mode &&
      next.ui_options == bridge.published.ui_options && selections == bridge.selections) return;
  next.revision = bridge.published.revision + 1;
  if (!next.revision) next.revision = 1;
  const std::string text = integrated_menu_records(next);
  const std::string temporary = bridge.path + ".tmp";
  const int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
  bool ok = fd >= 0;
  size_t written = 0;
  while (ok && written < text.size()) {
    const ssize_t n = write(fd, text.data() + written, text.size() - written);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) ok = false;
    else written += (size_t)n;
  }
  if (fd >= 0) close(fd);
  if (ok) ok = rename(temporary.c_str(), bridge.path.c_str()) == 0;
  if (!ok) {
    log_warn("cannot publish integrated menus: %s", strerror(errno));
    unlink(temporary.c_str());
  } else {
    bridge.published = std::move(next);
    bridge.selections = std::move(selections);
  }
}

// The viewer asks for one of this program's windows to come to the front
// before passing a click to it: native windows the user arranged on the Mac
// can overlap differently in the guest's display, where the click lands.
void order_front(GuestCall& c, u32 window) {
  if (bridge.app) {
    const u32 found = message(c, bridge.app, "windowWithWindowNumber:", {window});
    if (found) {
      message(c, found, "orderFront:", {0});
      return;
    }
  }
  if (const u32 lookup = c.symbol("HIWindowFromCGWindowID")) {
    if (const u32 ref = c.call(lookup, {window})) {
      c.call(c.symbol("SelectWindow"), {ref});
      return;
    }
  }
  const u32 order = c.symbol("CGSOrderWindow"), main = c.symbol("CGSMainConnectionID");
  if (order && main) c.call(order, {c.call(main, {}), window, 1, 0});
}

// Where in the bridge's scratch memory window rectangles go.
u32 rects() { return bridge.scratch + 7168; }

void describe(u32 window, u32 key, u32 frame, u32 title, u32 parent) {
  bridge.described[window] = {key, frame, parent};
  integrated_window_framed(window, frame, title, parent);
}

// Tells the window bridge how Cocoa frames each of the program's windows:
// whether it has a title bar (whose height is the frame's top less the
// content's, as -contentRectForFrameRect: has it; a toolbar is content),
// which buttons, and what it is attached to.
void describe_cocoa(GuestCall& c, std::set<u32>& seen) {
  const u32 list = message(c, bridge.app, "windows");
  const u32 count = list ? message(c, list, "count") : 0;
  struct Window {
    u32 object, number, mask, sheet, parent;
  };
  std::vector<Window> windows;
  for (u32 index = 0; index < count && index < 256; ++index) {
    const u32 w = message(c, list, "objectAtIndex:", {index});
    const s32 number = w ? (s32)message(c, w, "windowNumber") : 0;
    if (number <= 0) continue;
    seen.insert((u32)number);
    const u32 parent = message(c, w, "parentWindow");
    windows.push_back({w, (u32)number, message(c, w, "styleMask"),
                       message(c, w, "isSheet") & 0xFF,
                       parent ? message(c, parent, "windowNumber") : 0});
  }
  for (const Window& w : windows) {
    const u32 attached = message(c, w.object, "attachedSheet");
    if (!attached) continue;
    for (Window& sheet : windows)
      if (sheet.object == attached) {
        sheet.sheet = 1;
        sheet.parent = w.number;
      }
  }
  for (const Window& w : windows) {
    const auto known = bridge.described.find(w.number);
    if (known != bridge.described.end() && known->second.key == w.mask &&
        known->second.parent == w.parent && ((known->second.frame & kIntegratedFrameSheet) != 0) == (w.sheet != 0))
      continue;
    u32 frame = 0, title = 0;
    if (w.sheet) {
      frame = kIntegratedFrameSheet;
    } else if (w.mask & 1) {  // NSTitledWindowMask
      const u32 at = rects();
      message_stret(c, at, w.object, "frame");
      const u32 fx = c.mem.r32(at), fy = c.mem.r32(at + 4), fw = c.mem.r32(at + 8), fh = c.mem.r32(at + 12);
      message_stret(c, at + 16, w.object, "contentRectForFrameRect:", {fx, fy, fw, fh});
      const float top = word_float(fy) + word_float(fh);
      const float content = word_float(c.mem.r32(at + 20)) + word_float(c.mem.r32(at + 28));
      const float height = top - content;
      if (std::isfinite(height) && height >= 1 && height <= 128) {
        title = (u32)std::lround(height);
        frame = kIntegratedFrameTitled;
        if (w.mask & 2) frame |= kIntegratedFrameClosable;
        if (w.mask & 4) frame |= kIntegratedFrameMiniaturizable;
        if (w.mask & 8) frame |= kIntegratedFrameResizable;
        if (w.mask & ((1 << 4) | (1 << 13))) frame |= kIntegratedFrameUtility;  // utility, HUD
      }
    }
    describe(w.number, w.mask, frame, title, w.parent);
  }
}

// The same for Carbon's windows, from their attributes, class and title bar
// region.
void describe_carbon(GuestCall& c, const std::set<u32>& cocoa) {
  const u32 front = c.symbol("GetFrontWindowOfClass"), next = c.symbol("GetNextWindowOfClass");
  const u32 cg_id = c.symbol("HIWindowGetCGWindowID");
  if (!front || !next || !cg_id) return;
  const u32 at = rects();
  u32 window = c.call(front, {0xFFFFFFFF, 0});
  for (unsigned n = 0; window && n < 256; ++n, window = c.call(next, {window, 0xFFFFFFFF, 0})) {
    c.mem.w32(at, 0);
    if (c.call(cg_id, {window, at}) || !c.mem.r32(at)) continue;
    const u32 id = c.mem.r32(at);
    if (cocoa.count(id)) continue;
    c.mem.w32(at, 0);
    c.call(c.symbol("GetWindowAttributes"), {window, at});
    const u32 attributes = c.mem.r32(at);
    c.mem.w32(at, 0);
    c.call(c.symbol("GetWindowClass"), {window, at});
    const u32 window_class = c.mem.r32(at);
    const u32 key = attributes ^ (window_class << 24);
    const auto known = bridge.described.find(id);
    if (known != bridge.described.end() && known->second.key == key) continue;
    u32 frame = 0, title = 0, parent = 0;
    if (window_class == 11) {  // kSheetWindowClass
      frame = kIntegratedFrameSheet;
      c.mem.w32(at, 0);
      c.call(c.symbol("GetSheetWindowParent"), {window, at});
      if (const u32 owner = c.mem.r32(at)) {
        c.mem.w32(at, 0);
        if (!c.call(cg_id, {owner, at})) parent = c.mem.r32(at);
      }
    } else {
      // kWindowTitleBarRgn and kWindowStructureRgn: {top, left, bottom, right}.
      for (u32 k = 0; k < 4; ++k) c.mem.w32(at + 4 * k, 0);
      c.call(c.symbol("GetWindowBounds"), {window, 0, at});
      c.call(c.symbol("GetWindowBounds"), {window, 32, at + 8});
      const s32 bar_top = (s16)c.mem.r16(at), bar_bottom = (s16)c.mem.r16(at + 4);
      const s32 top = (s16)c.mem.r16(at + 8);
      if (bar_bottom > bar_top && bar_bottom - top <= 128) {
        title = (u32)(bar_bottom - top);
        frame = kIntegratedFrameTitled;
        if (attributes & 1) frame |= kIntegratedFrameClosable;
        if (attributes & 8) frame |= kIntegratedFrameMiniaturizable;
        if (attributes & 16) frame |= kIntegratedFrameResizable;
        if (window_class == 5 || window_class == 8) frame |= kIntegratedFrameUtility;
      }
    }
    describe(id, key, frame, title, parent);
  }
}

// The Carbon window for a window id, if it has one.
u32 carbon_window(GuestCall& c, u32 window) {
  const u32 lookup = c.symbol("HIWindowFromCGWindowID");
  return lookup ? c.call(lookup, {window}) : 0;
}

// The viewer's requests about one window: the Mac's close button was
// clicked, or its native window was moved or resized there.
void close_window(GuestCall& c, u32 window) {
  if (bridge.app) {
    if (const u32 w = message(c, bridge.app, "windowWithWindowNumber:", {window})) {
      message(c, w, "performClose:", {0});
      return;
    }
  }
  const u32 ref = carbon_window(c, window);
  if (!ref) return;
  // A kEventWindowClose, as the close box sends. CreateEvent's EventTime is a
  // double: a zero float and a zero word make one on both CPUs.
  const u32 at = rects();
  c.mem.w32(at, 0);
  c.process.call_guest_args(c.thread, c.symbol("CreateEvent"),
      {{0}, {0x77696E64}, {72}, {0, true}, {0}, {0}, {at}});
  const u32 event = c.mem.r32(at);
  if (!event) {
    log_warn("integrated windows: cannot make a Carbon close event");
    return;
  }
  c.mem.w32(at + 4, ref);
  c.call(c.symbol("SetEventParameter"), {event, 0x2D2D2D2D, 0x77696E64, 4, at + 4});
  c.call(c.symbol("SendEventToEventTarget"), {event, c.call(c.symbol("GetWindowEventTarget"), {ref})});
  c.call(c.symbol("ReleaseEvent"), {event});
}

void move_window(GuestCall& c, u32 window, s32 x, s32 y) {
  if (bridge.app) {
    if (const u32 w = message(c, bridge.app, "windowWithWindowNumber:", {window})) {
      // Cocoa counts up from the bottom of the main display.
      const u32 display = c.call(c.symbol("CGMainDisplayID"), {});
      const s32 height = (s32)c.call(c.symbol("CGDisplayPixelsHigh"), {display});
      message(c, w, "setFrameTopLeftPoint:", {float_word((float)x), float_word((float)(height - y))});
      // AppKit moves it with CGSMoveWindowWithGroup, which the window bridge
      // doesn't see: without this the published place stayed where it was
      // until the window was next drawn, and catching up then looked like a
      // move of the guest's own (the native window jumped).
      const u32 at = rects();
      message_stret(c, at, w, "frame");
      const float fx = word_float(c.mem.r32(at)), fy = word_float(c.mem.r32(at + 4));
      const float fh = word_float(c.mem.r32(at + 12));
      if (std::isfinite(fx) && std::isfinite(fy) && std::isfinite(fh))
        integrated_window_placed(window, (s32)std::lround(fx), (s32)std::lround((float)height - (fy + fh)));
      return;
    }
  }
  if (const u32 ref = carbon_window(c, window))
    c.call(c.symbol("MoveWindowStructure"), {ref, (u32)x, (u32)y});
}

void resize_window(GuestCall& c, u32 window, u32 width, u32 height) {
  if (!width || !height) return;
  if (bridge.app) {
    if (const u32 w = message(c, bridge.app, "windowWithWindowNumber:", {window})) {
      const u32 at = rects();
      message_stret(c, at, w, "frame");
      const float x = word_float(c.mem.r32(at)), y = word_float(c.mem.r32(at + 4));
      const float top = y + word_float(c.mem.r32(at + 12));
      if (!std::isfinite(x) || !std::isfinite(top)) return;
      message(c, w, "setFrame:display:",
              {float_word(x), float_word(top - (float)height), float_word((float)width),
               float_word((float)height), 1});
      return;
    }
  }
  const u32 ref = carbon_window(c, window);
  if (!ref) return;
  const u32 at = rects();
  if (c.call(c.symbol("GetWindowBounds"), {ref, 32, at})) return;
  const s32 top = (s16)c.mem.r16(at), left = (s16)c.mem.r16(at + 2);
  c.mem.w16(at + 4, (u16)(top + (s32)height));
  c.mem.w16(at + 6, (u16)(left + (s32)width));
  c.call(c.symbol("SetWindowBounds"), {ref, 32, at});
}

void observe_now(GuestCall& c, bool walk) {
  if (bridge.busy) return;
  bridge.busy = true;
  // Walking the menus and windows costs guest calls, and the observer runs
  // every run-loop turn: during movie playback that is every frame. Windows
  // are described at most every tenth of a second. The menus (Cocoa's
  // validates every item: a big menu bar costs tens of milliseconds) are
  // walked at most every tenth of a second too, but then no sooner than 50
  // times the last walk took, so they never take more than about 2% of the
  // main thread. A request from the viewer (a menu chosen, a window moved)
  // walks them at once.
  const auto now = std::chrono::steady_clock::now();
  if (walk || now - bridge.walked >= std::chrono::milliseconds(100)) {
    bridge.walked = now;
    if (walk || now >= bridge.menus_due) {
      publish(c);
      const auto took = std::chrono::steady_clock::now() - now;
      bridge.menus_due = now + std::clamp<std::chrono::steady_clock::duration>(
                                   took * 50, std::chrono::milliseconds(100), std::chrono::seconds(2));
    }
    std::set<u32> cocoa;
    if (bridge.app) describe_cocoa(c, cocoa);
    describe_carbon(c, cocoa);
  }
  u32 request[3];
  for (;;) {
    const ssize_t n = recv(bridge.socket, request, sizeof request, MSG_DONTWAIT);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
    if (n == 12) {
      switch (request[0]) {
        case kIntegratedOrderFront: order_front(c, request[1]); break;
        case kIntegratedClose: close_window(c, request[1]); break;
        case kIntegratedMove:
          move_window(c, request[1], integrated_high(request[2]), integrated_low(request[2]));
          break;
        case kIntegratedResize:
          resize_window(c, request[1], request[2] >> 16, request[2] & 0xFFFF);
          break;
        default: log_warn("invalid integrated window request");
      }
      continue;
    }
    if (n != 8) {
      log_warn("invalid integrated menu request");
      break;
    }
    if (request[0] != bridge.published.revision || !request[1] ||
        request[1] > bridge.selections.size() || !bridge.published.active) {
      log_warn("integrated menu selection is stale");
      continue;
    }
    const auto& item = bridge.published.items[request[1] - 1];
    const Selection selection = bridge.selections[request[1] - 1];
    if (!(item.flags & kIntegratedMenuEnabled) || (item.flags & kIntegratedMenuSeparator))
      continue;
    if (selection.cocoa) {
      const u32 action = message(c, selection.object, "action");
      const u32 target = message(c, selection.object, "target");
      if (!action || !message(c, bridge.app, "sendAction:to:from:",
                              {action, target, selection.object}))
        log_warn("guest did not handle integrated menu action");
    } else {
      const u32 at = bridge.scratch + 4096;
      c.mem.w32(at, 1);  // kHICommandFromMenu
      c.mem.w32(at + 4, 0);
      c.call(c.symbol("GetMenuItemCommandID"), {selection.object, selection.index, at + 4});
      c.mem.w32(at + 8, selection.object);
      c.mem.w16(at + 12, (u16)selection.index);
      c.mem.w16(at + 14, 0);
      const s32 status = (s32)c.call(c.symbol("ProcessHICommand"), {at});
      if (status) log_warn("guest did not handle integrated menu command: %d", status);
    }
    publish(c);
  }
  bridge.busy = false;
}

void observe(GuestCall& c) { observe_now(c, false); }

void menu_input_ready(GuestCall& c) {
  observe_now(c, true);
  c.call(c.symbol("CFFileDescriptorEnableCallBacks"), {bridge.descriptor, 1});
}

void current_loop(GuestCall& c) {
  const u32 loop = c.call(c.original(), {});
  const char* enabled = getenv("COCAINE_INTEGRATED");
  if (!bridge.installed && !bridge.installing && enabled && !strcmp(enabled, "1") &&
      c.thread.number == 0 && !c.process.session_name().empty()) {
    bridge.installing = true;
    if (loop == c.call(c.symbol("CFRunLoopGetMain"), {})) {
      bridge.path = integrated_menu_path(c.process.session_name(), getpid());
      const std::string socket_path = bridge.path + ".input";
      sockaddr_un address{};
      address.sun_family = AF_UNIX;
      if (!bridge.path.empty() && socket_path.size() < sizeof address.sun_path) {
        memcpy(address.sun_path, socket_path.c_str(), socket_path.size() + 1);
        bridge.socket = socket(AF_UNIX, SOCK_DGRAM, 0);
        if (bridge.socket >= 0 && bind(bridge.socket, (sockaddr*)&address, sizeof address) == 0) {
          fcntl(bridge.socket, F_SETFD, FD_CLOEXEC);
          fcntl(bridge.socket, F_SETFL, O_NONBLOCK);
          chmod(socket_path.c_str(), 0600);
          bridge.scratch = c.scratch(8192);
          const u32 callback = native_function(c.process, "cocaine_menu_observer", observe);
          const u32 observer = c.call(c.symbol("CFRunLoopObserverCreate"),
                                     {0, 0x60, 1, 0, callback, 0});
          const u32 constant = c.symbol("kCFRunLoopCommonModes");
          const u32 modes = constant && c.mem.range_ok(constant, 4) ? c.mem.r32(constant) : 0;
          const u32 input_callback = native_function(c.process, "cocaine_menu_input", menu_input_ready);
          bridge.descriptor = c.call(c.symbol("CFFileDescriptorCreate"),
                                      {0, (u32)bridge.socket, 0, input_callback, 0});
          const u32 source = bridge.descriptor
              ? c.call(c.symbol("CFFileDescriptorCreateRunLoopSource"), {0, bridge.descriptor, 0})
              : 0;
          if (observer && modes && bridge.scratch && source) {
            c.call(c.symbol("CFRunLoopAddObserver"), {loop, observer, modes});
            c.call(c.symbol("CFRunLoopAddSource"), {loop, source, modes});
            c.call(c.symbol("CFFileDescriptorEnableCallBacks"), {bridge.descriptor, 1});
            bridge.installed = true;
          } else log_warn("cannot create integrated menu run-loop observer");
          if (observer) c.call(c.symbol("CFRelease"), {observer});
          if (source) c.call(c.symbol("CFRelease"), {source});
        } else log_warn("cannot bind integrated menu input: %s", strerror(errno));
      } else log_warn("invalid integrated menu channel path");
      if (!bridge.installed) {
        if (bridge.socket >= 0) close(bridge.socket);
        bridge.socket = -1;
        unlink(socket_path.c_str());
      }
    }
    bridge.installing = false;
  }
  c.ret(loop);
}
const HookSpec specs[] = {{"CFRunLoopGetCurrent", current_loop, true}};
const HookLibrary libraries[] = {
    {"/CoreFoundation.framework/Versions/A/CoreFoundation", "", specs, 1, true},
};
}  // namespace

const HookLibrary* menu_hook_libraries(size_t& n) {
  const char* enabled = getenv("COCAINE_INTEGRATED");
  n = enabled && !strcmp(enabled, "1") ? 1 : 0;
  return libraries;
}
