#include "kernel/classix_toolbox_internal.h"
#include "kernel/classix_sound.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <vector>
#include <unordered_map>

using namespace classix_tb;

namespace {
uint32_t menu_data(Globals* g, uint32_t h) { return deref(g, h); }
std::vector<uint32_t> menu_items(Globals* g, State* s, uint32_t h) {
  std::vector<uint32_t> items;
  uint32_t p = menu_data(g, h), n = h ? handle_size(g, s, h) : 0;
  if (!valid(g, p, n) || n < 16) return items;
  uint32_t off = 15 + r8(g, p + 14);
  while (off < n && r8(g, p + off)) {
    uint32_t len = r8(g, p + off);
    if (len + 5 > n - off) break;
    items.push_back(off);
    off += len + 5;
  }
  return items;
}
uint32_t menu_item(Globals* g, State* s, uint32_t h, uint32_t item) {
  auto offsets = menu_items(g, s, h);
  return item && item <= offsets.size() ? menu_data(g, h) + offsets[item - 1] : 0;
}
bool menu_replace(Globals* g, State* s, uint32_t h, uint32_t off, uint32_t oldsize,
                  const std::vector<uint8_t>& replacement) {
  uint32_t p = deref(g, h), size = handle_size(g, s, h);
  if (!valid(g, p, size) || off > size || oldsize > size - off) return false;
  std::vector<uint8_t> bytes(ptr(g, p), ptr(g, p) + size);
  bytes.erase(bytes.begin() + off, bytes.begin() + off + oldsize);
  bytes.insert(bytes.begin() + off, replacement.begin(), replacement.end());
  auto old = g->allocator.ToPointer<InterfaceLib::Resources::MENU>(p);
  std::vector<size_t> positions;
  for (size_t i = 0; i < g->menus.size(); ++i) if (g->menus[i] == old) positions.push_back(i);
  if (set_handle_size(g, s, h, static_cast<uint32_t>(bytes.size()))) return false;
  p = deref(g, h);
  std::memcpy(ptr(g, p), bytes.data(), bytes.size());
  auto current = g->allocator.ToPointer<InterfaceLib::Resources::MENU>(p);
  for (auto i : positions) g->menus[i] = current;
  if (!positions.empty()) call(InterfaceLib_DrawMenuBar, g, s);
  return true;
}
uint32_t palette_entry(Globals* g, State* s, uint32_t h, int index) {
  uint32_t p = deref(g, h);
  if (index < 0 || !valid(g, p, 16) || index >= s16(g, p)) return 0;
  uint32_t off = 16 + 16 * index;
  return handle_size(g, s, h) >= off + 16 && valid(g, p + off, 16) ? p + off : 0;
}
std::unordered_map<uint32_t, uint16_t> palette_updates;
std::unordered_map<uint32_t, uint32_t> window_palettes;
}

CLASSIX_TOOLBOX(NewMenu) {
  std::string title = pstring(globals, state->r4);
  uint32_t h = new_handle(globals, state, 16 + title.size());
  uint32_t p = deref(globals, h);
  if (p) { w16(globals, p, state->r3); w32(globals, p + 10, 0xffffffff); write_pascal(globals, p + 14, title); }
  state->r3 = h;
}
CLASSIX_TOOLBOX(CountMItems) { state->r3 = menu_items(globals, state, state->r3).size(); }
CLASSIX_TOOLBOX(GetMenuItemText) {
  uint32_t p = menu_item(globals, state, state->r3, state->r4);
  if (valid(globals, state->r5)) write_pascal(globals, state->r5, p ? pstring(globals, p) : "");
}
CLASSIX_TOOLBOX(SetMenuItemText) {
  uint32_t h = state->r3, p = menu_item(globals, state, h, state->r4);
  if (!p) return;
  std::string text = pstring(globals, state->r5);
  if (text.empty()) text = " ";
  std::vector<uint8_t> v{static_cast<uint8_t>(text.size())};
  v.insert(v.end(), text.begin(), text.end());
  v.insert(v.end(), ptr(globals, p + 1 + r8(globals, p)), ptr(globals, p + 5 + r8(globals, p)));
  menu_replace(globals, state, h, p - deref(globals, h), 5 + r8(globals, p), v);
}
CLASSIX_TOOLBOX(InsertMenuItem) {
  uint32_t h = state->r3, p = deref(globals, h);
  auto items = menu_items(globals, state, h);
  if (!valid(globals, p, 15)) return;
  size_t after = std::min<size_t>(static_cast<uint16_t>(state->r5), items.size());
  uint32_t off = after < items.size() ? items[after] : (items.empty() ? 15 + r8(globals, p + 14) : items.back() + 5 + r8(globals, p + items.back()));
  std::string text = pstring(globals, state->r4);
  if (text.empty()) text = " ";
  std::vector<uint8_t> v{static_cast<uint8_t>(text.size())};
  v.insert(v.end(), text.begin(), text.end()); v.insert(v.end(), 4, 0);
  uint32_t flags = r32(globals, p + 10);
  if (menu_replace(globals, state, h, off, 0, v)) {
    p = deref(globals, h); unsigned bit = std::min<unsigned>(after + 1, 32);
    if (bit < 32) { uint32_t lower = bit ? (uint32_t{1} << bit) - 1 : 0; flags = (flags & lower) | ((flags & ~lower) << 1) | (uint32_t{1} << bit); w32(globals, p + 10, flags); }
    call(InterfaceLib_DrawMenuBar, globals, state);
  }
}
CLASSIX_TOOLBOX(DeleteMenuItem) {
  uint32_t h = state->r3, p = menu_item(globals, state, h, state->r4);
  if (p) {
    uint32_t data = deref(globals, h), flags = r32(globals, data + 10), item = state->r4;
    if (menu_replace(globals, state, h, p - data, 5 + r8(globals, p), {}) && item < 32) {
      uint32_t lower = (uint32_t{1} << item) - 1;
      uint32_t upper = item == 31 ? 0 : (flags >> (item + 1)) << item;
      w32(globals, deref(globals, h) + 10, (flags & lower) | upper | 0x80000000u);
      call(InterfaceLib_DrawMenuBar, globals, state);
    }
  }
}
#define MENU_GET(Name, Offset, Byte) CLASSIX_TOOLBOX(Name) { \
  uint32_t p = menu_item(globals, state, state->r3, state->r4); \
  uint32_t v = p ? r8(globals, p + 1 + r8(globals, p) + Offset) : 0; \
  if (valid(globals, state->r5, Byte)) { if (Byte == 1) w8(globals, state->r5, v); else w16(globals, state->r5, v); } }
#define MENU_SET(Name, Offset) CLASSIX_TOOLBOX(Name) { \
  uint32_t p = menu_item(globals, state, state->r3, state->r4); \
  if (p) { w8(globals, p + 1 + r8(globals, p) + Offset, state->r5); call(InterfaceLib_DrawMenuBar, globals, state); } }
MENU_GET(GetItemIcon, 0, 2)
MENU_GET(GetItemCmd, 1, 2)
MENU_GET(GetItemMark, 2, 2)
MENU_GET(GetItemStyle, 3, 1)
MENU_SET(SetItemIcon, 0)
MENU_SET(SetItemCmd, 1)
MENU_SET(SetItemMark, 2)
MENU_SET(SetItemStyle, 3)
CLASSIX_TOOLBOX(CalcMenuSize) {
  uint32_t p = deref(globals, state->r3);
  if (!valid(globals, p, 14)) return;
  size_t width = r8(globals, p + 14);
  auto items = menu_items(globals, state, state->r3);
  for (auto off : items) width = std::max(width, size_t(r8(globals, p + off)));
  w16(globals, p + 2, std::min<size_t>(32767, width * 8 + 24));
  w16(globals, p + 4, std::min<size_t>(32767, items.size() * 16));
}
CLASSIX_TOOLBOX(ClearMenuBar) { globals->menus.clear(); call(InterfaceLib_DrawMenuBar, globals, state); }
CLASSIX_TOOLBOX(InvalMenuBar) { call(InterfaceLib_DrawMenuBar, globals, state); }
CLASSIX_TOOLBOX(SetMenuFlash) { low_memory_set(globals, 0xa24, state->r3, 2); }
CLASSIX_TOOLBOX(MenuChoice) { state->r3 = low_memory_get(globals, 0xa26, 2) << 16; }
CLASSIX_TOOLBOX(SystemEdit) { state->r3 = 0; }

CLASSIX_TOOLBOX(NewPalette) {
  int count = static_cast<int16_t>(state->r3);
  uint32_t table = state->r4, usage = state->r5, tolerance = state->r6;
  if (count < 0) { state->r3 = 0; return; }
  uint32_t h = new_handle(globals, state, 16 + 16 * count), p = deref(globals, h);
  if (!p) { state->r3 = 0; return; }
  w16(globals, p, count);
  for (int i = 0; i < count; ++i) { w16(globals, p + 16 + i * 16 + 6, usage); w16(globals, p + 16 + i * 16 + 8, tolerance); }
  if (table) call(InterfaceLib_CTab2Palette, globals, state, {table, h, usage, tolerance});
  state->r3 = h;
}
CLASSIX_TOOLBOX(ResizePalette) {
  uint32_t h = state->r3, p = deref(globals, h); int count = static_cast<int16_t>(state->r4);
  if (!valid(globals, p, 16) || count < 0) return;
  int old = s16(globals, p); uint32_t oldsize = handle_size(globals, state, h);
  if (set_handle_size(globals, state, h, 16 + count * 16)) return;
  p = deref(globals, h);
  if (count > old && oldsize < 16u + count * 16u) std::memset(ptr(globals, p + oldsize), 0, 16 + count * 16 - oldsize);
  w16(globals, p, count);
}
CLASSIX_TOOLBOX(DisposePalette) { palette_updates.erase(state->r3); if (state->r3) call(InterfaceLib_DisposeHandle, globals, state, {state->r3}); }
CLASSIX_TOOLBOX(GetEntryColor) { uint32_t p = palette_entry(globals, state, state->r3, static_cast<int16_t>(state->r4)); if (p && valid(globals, state->r5, 6)) std::memcpy(ptr(globals, state->r5), ptr(globals, p), 6); }
CLASSIX_TOOLBOX(SetEntryColor) { uint32_t p = palette_entry(globals, state, state->r3, static_cast<int16_t>(state->r4)); if (p && valid(globals, state->r5, 6)) std::memcpy(ptr(globals, p), ptr(globals, state->r5), 6); }
CLASSIX_TOOLBOX(GetEntryUsage) { uint32_t p = palette_entry(globals, state, state->r3, static_cast<int16_t>(state->r4)); if (p) { if (valid(globals, state->r5, 2)) w16(globals, state->r5, r16(globals, p + 6)); if (valid(globals, state->r6, 2)) w16(globals, state->r6, r16(globals, p + 8)); } }
CLASSIX_TOOLBOX(SetEntryUsage) { uint32_t p = palette_entry(globals, state, state->r3, static_cast<int16_t>(state->r4)); if (p) { w16(globals, p + 6, state->r5); w16(globals, p + 8, state->r6); } }
CLASSIX_TOOLBOX(CopyPalette) {
  int src = static_cast<int16_t>(state->r5), dst = static_cast<int16_t>(state->r6), count = static_cast<int16_t>(state->r7);
  std::vector<uint8_t> bytes;
  for (int i = 0; i < count; ++i) { uint32_t p = palette_entry(globals, state, state->r3, src + i); if (!p || !palette_entry(globals, state, state->r4, dst + i)) break; bytes.insert(bytes.end(), ptr(globals, p), ptr(globals, p) + 16); }
  for (size_t i = 0; i < bytes.size() / 16; ++i) { uint32_t p = palette_entry(globals, state, state->r4, dst + i); std::memcpy(ptr(globals, p), bytes.data() + i * 16, 16); }
}
CLASSIX_TOOLBOX(CTab2Palette) {
  uint32_t table = deref(globals, state->r3), h = state->r4;
  if (!valid(globals, table, 8)) return;
  int count = s16(globals, table + 6) + 1;
  for (int i = 0; i < count; ++i) { uint32_t p = palette_entry(globals, state, h, i); if (!p || !valid(globals, table + 8 + i * 8, 8)) break; std::memcpy(ptr(globals, p), ptr(globals, table + 10 + i * 8), 6); w16(globals, p + 6, state->r5); w16(globals, p + 8, state->r6); }
}
CLASSIX_TOOLBOX(NSetPalette) { palette_updates[state->r4] = state->r5; window_palettes[state->r3 ? state->r3 : current_port_address(globals)] = state->r4; call(InterfaceLib_SetPalette, globals, state, {state->r3, state->r4, state->r5}); }
CLASSIX_TOOLBOX(SetPaletteUpdates) { palette_updates[state->r3] = state->r4; }
CLASSIX_TOOLBOX(GetPaletteUpdates) { state->r3 = palette_updates[state->r3]; }
CLASSIX_TOOLBOX(Entry2Index) { state->r3 = static_cast<int16_t>(state->r3); }
CLASSIX_TOOLBOX(PMgrVersion) { state->r3 = 0x0200; }
CLASSIX_TOOLBOX(GetGray) {
  if (!valid(globals, state->r4, 6) || !valid(globals, state->r5, 6)) { state->r3 = 0; return; }
  unsigned sum = r16(globals, state->r4) + r16(globals, state->r4 + 2) + r16(globals, state->r4 + 4);
  for (int i = 0; i < 3; ++i) w16(globals, state->r5 + i * 2, sum > 3 * 32767 ? 0 : 65535);
  state->r3 = 1;
}
CLASSIX_TOOLBOX(SaveFore) { if (valid(globals, state->r3, 8)) { w16(globals, state->r3, 0); call(InterfaceLib_GetForeColor, globals, state, {state->r3 + 2}); } }
CLASSIX_TOOLBOX(SaveBack) { if (valid(globals, state->r3, 8)) { w16(globals, state->r3, 0); call(InterfaceLib_GetBackColor, globals, state, {state->r3 + 2}); } }
CLASSIX_TOOLBOX(RestoreFore) { if (valid(globals, state->r3, 8)) call(InterfaceLib_RGBForeColor, globals, state, {state->r3 + 2}); }
CLASSIX_TOOLBOX(RestoreBack) { if (valid(globals, state->r3, 8)) call(InterfaceLib_RGBBackColor, globals, state, {state->r3 + 2}); }
CLASSIX_TOOLBOX(SetDepth) { state->r3 = err(kUnimpErr); }

namespace {
struct ListData { QRect bounds; std::vector<std::vector<uint8_t>> cells; std::vector<bool> selected; };
uint32_t list_ptr(Globals* g, uint32_t h) { uint32_t p = deref(g, h); return valid(g, p, 88) ? p : 0; }
int list_cols(const QRect& r) { return std::max(0, int(r.right) - r.left); }
int list_rows(const QRect& r) { return std::max(0, int(r.bottom) - r.top); }
int cell_index(const QRect& r, int row, int col) {
  return row < r.top || row >= r.bottom || col < r.left || col >= r.right ? -1 : (row - r.top) * list_cols(r) + col - r.left;
}
ListData list_read(Globals* g, State* s, uint32_t h) {
  ListData l; uint32_t p = list_ptr(g, h); if (!p) return l;
  l.bounds = read_rect(g, p + 72); int n = list_cols(l.bounds) * list_rows(l.bounds);
  if (n < 0 || n > 16000 || handle_size(g, s, h) < 88u + 2u * n) { l.bounds = {}; return l; }
  l.cells.resize(n); l.selected.resize(n);
  uint32_t data = deref(g, r32(g, p + 80)), size = handle_size(g, s, r32(g, p + 80));
  for (int i = 0; i < n; ++i) {
    uint16_t a = r16(g, p + 86 + i * 2), b = r16(g, p + 88 + i * 2);
    l.selected[i] = (a & 0x8000) != 0; a &= 0x7fff; b &= 0x7fff;
    if (b >= a && b <= size && valid(g, data + a, b - a)) l.cells[i].assign(ptr(g, data + a), ptr(g, data + b));
  }
  return l;
}
bool list_write(Globals* g, State* s, uint32_t h, const ListData& l) {
  uint32_t p = list_ptr(g, h); if (!p) return false;
  size_t size = 0; for (const auto& cell : l.cells) size += cell.size();
  if (size > 32767 || l.cells.size() > 16000) return false;
  uint32_t dh = r32(g, p + 80);
  if (set_handle_size(g, s, dh, size) || set_handle_size(g, s, h, 88 + 2 * l.cells.size())) return false;
  p = deref(g, h); uint32_t data = deref(g, dh), off = 0;
  write_rect(g, p + 72, l.bounds); w16(g, p + 84, l.cells.size() * 2);
  for (size_t i = 0; i < l.cells.size(); ++i) {
    w16(g, p + 86 + i * 2, off | (l.selected[i] ? 0x8000 : 0));
    if (!l.cells[i].empty()) std::memcpy(ptr(g, data + off), l.cells[i].data(), l.cells[i].size());
    off += l.cells[i].size();
  }
  w16(g, p + 86 + l.cells.size() * 2, off); return true;
}
void list_visible(Globals* g, uint32_t p) {
  QRect v = read_rect(g, p), b = read_rect(g, p + 72), vis = read_rect(g, p + 20);
  int height = std::max(1, int(s16(g, p + 16))), width = std::max(1, int(s16(g, p + 18)));
  vis.top = std::clamp<int>(vis.top, b.top, std::max<int>(b.top, b.bottom - 1));
  vis.left = std::clamp<int>(vis.left, b.left, std::max<int>(b.left, b.right - 1));
  vis.bottom = std::min<int>(b.bottom, vis.top + (v.bottom - v.top + height - 1) / height);
  vis.right = std::min<int>(b.right, vis.left + (v.right - v.left + width - 1) / width);
  write_rect(g, p + 20, vis);
}
QRect cell_rect(Globals* g, uint32_t p, uint32_t cell) {
  QRect v = read_rect(g, p), vis = read_rect(g, p + 20);
  int y = v.top + (point_v(cell) - vis.top) * s16(g, p + 16);
  int x = v.left + (point_h(cell) - vis.left) * s16(g, p + 18);
  return {static_cast<int16_t>(y), static_cast<int16_t>(x), static_cast<int16_t>(y + s16(g, p + 16)), static_cast<int16_t>(x + s16(g, p + 18))};
}
bool listdef_trap(Globals* g, State* state, uint16_t opcode, uint32_t& sp,
                  uint32_t& d0, uint32_t a0, std::string& error) {
  const auto stack = [&](uint32_t size) {
    if (valid(g, sp, size)) return true;
    error = "68k list definition has an invalid trap stack";
    return false;
  };
  switch (opcode) {
    case 0xa069:
      d0 = call(InterfaceLib_HGetState, g, state, {a0});
      return true;
    case 0xa06a:
      call(InterfaceLib_HSetState, g, state, {a0, d0 & 0xff});
      return true;
    case 0xa029:
      call(InterfaceLib_HLock, g, state, {a0});
      return true;
    case 0xa862:
      if (!stack(4)) return true;
      call(InterfaceLib_ForeColor, g, state, {r32(g, sp)});
      sp += 4;
      return true;
    case 0xa8a2:
      if (!stack(4)) return true;
      call(InterfaceLib_PaintRect, g, state, {r32(g, sp)});
      sp += 4;
      return true;
    case 0xa88b:
      if (!stack(4)) return true;
      call(InterfaceLib_GetFontInfo, g, state, {r32(g, sp)});
      sp += 4;
      return true;
    case 0xa893:
      if (!stack(4)) return true;
      call(InterfaceLib_MoveTo, g, state, {r16(g, sp + 2), r16(g, sp)});
      sp += 4;
      return true;
    case 0xa888:
      if (!stack(2)) return true;
      call(InterfaceLib_TextMode, g, state, {r16(g, sp)});
      sp += 2;
      return true;
    case 0xa885:
    case 0xa886: {
      if (!stack(opcode == 0xa886 ? 10 : 8)) return true;
      const uint32_t result = call(opcode == 0xa885 ? InterfaceLib_DrawText : InterfaceLib_TextWidth,
                                   g, state, {r32(g, sp + 4), r16(g, sp + 2), r16(g, sp)});
      sp += 8;
      if (opcode == 0xa886) w16(g, sp, result);
      return true;
    }
    default:
      return false;
  }
}

void list_definition(Globals* g, State* s, uint32_t h, uint16_t message,
                     uint32_t cell, uint32_t rect, uint16_t offset, uint16_t length,
                     bool selected) {
  const uint32_t p = list_ptr(g, h);
  const uint32_t definition = p ? r32(g, p + 64) : 0;
  if (!definition) return;
  const uint32_t procedure = deref(g, definition);
  if (!valid(g, procedure, 2))
    throw std::runtime_error("Classix list definition has an invalid resource");
  Scratch stack(g, 8192);
  Classix68kMemoryBridge bridge(g, s);
  bridge.memory().toolbox_trap = [&](uint16_t opcode, uint32_t& sp, uint32_t& d0,
                                     uint32_t a0, std::string& error) {
    return listdef_trap(g, s, opcode, sp, d0, a0, error);
  };
  const Classic68kListDefCall args{message, static_cast<uint16_t>(selected), rect,
                                   cell, offset, length, h};
  std::string error;
  if (!run_classic68k_listdef(procedure, stack.address() + 8192, args,
                              bridge.memory(), error))
    throw std::runtime_error("Classix list definition failed: " + error);
}

void list_draw(Globals* g, State* s, uint32_t h, uint32_t cell) {
  uint32_t p = list_ptr(g, h); if (!p) return;
  ListData l = list_read(g, s, h); int i = cell_index(l.bounds, point_v(cell), point_h(cell)); if (i < 0) return;
  Scratch rect(g, 8); write_rect(g, rect.address(), cell_rect(g, p, cell));
  uint32_t old = current_port_address(g), port = r32(g, p + 8);
  if (port) call(InterfaceLib_SetPort, g, s, {port});
  struct RestorePort {
    Globals* g; State* s; uint32_t old, port;
    ~RestorePort() { if (old && port) call(InterfaceLib_SetPort, g, s, {old}); }
  } restore{g, s, old, port};
  if (r32(g, p + 64)) {
    list_definition(g, s, h, 1, cell, rect.address(), r16(g, p + 86 + i * 2) & 0x7fff,
                    static_cast<uint16_t>(l.cells[i].size()), l.selected[i]);
  } else if (!l.cells[i].empty()) {
    Scratch text(g, l.cells[i].size());
    std::memcpy(text.data(), l.cells[i].data(), l.cells[i].size());
    call(InterfaceLib_TETextBox, g, s, {text.address(), static_cast<uint32_t>(l.cells[i].size()), rect.address(), 0});
  }
}
void list_update(Globals* g, State* s, uint32_t h) {
  uint32_t p = list_ptr(g, h); if (!p) return;
  QRect v = read_rect(g, p + 20);
  for (int y = v.top; y < v.bottom; ++y) for (int x = v.left; x < v.right; ++x) list_draw(g, s, h, make_point(y, x));
}
void list_change(Globals* g, State* s, bool rows, bool add) {
  int count = static_cast<int16_t>(s->r3), pos = static_cast<int16_t>(s->r4); uint32_t h = s->r5;
  ListData old = list_read(g, s, h); int start = rows ? old.bounds.top : old.bounds.left, end = rows ? old.bounds.bottom : old.bounds.right;
  pos = std::clamp(pos, start, end); if (count < 0) count = 0;
  if (!add) { if (count == 0) { pos = start; count = end - start; } count = std::min(count, end - pos); }
  ListData n; n.bounds = old.bounds;
  int newend = end + (add ? count : -count);
  if (newend > 32767) { s->r3 = -1; return; }
  if (rows) n.bounds.bottom = newend; else n.bounds.right = newend;
  int total = list_cols(n.bounds) * list_rows(n.bounds); if (total > 16000) { s->r3 = -1; return; }
  n.cells.resize(total); n.selected.resize(total);
  for (int y = old.bounds.top; y < old.bounds.bottom; ++y) for (int x = old.bounds.left; x < old.bounds.right; ++x) {
    int coord = rows ? y : x; if (!add && coord >= pos && coord < pos + count) continue;
    int adjusted = coord >= (add ? pos : pos + count) ? coord + (add ? count : -count) : coord;
    int from = cell_index(old.bounds, y, x), to = cell_index(n.bounds, rows ? adjusted : y, rows ? x : adjusted);
    if (to >= 0) { n.cells[to] = std::move(old.cells[from]); n.selected[to] = old.selected[from]; }
  }
  if (list_write(g, s, h, n)) { uint32_t p = list_ptr(g, h); list_visible(g, p); s->r3 = pos; } else s->r3 = -1;
}
}
CLASSIX_TOOLBOX(LNew) {
  if (!valid(globals, state->r3, 8) || !valid(globals, state->r4, 8)) { state->r3 = 0; return; }
  QRect view = read_rect(globals, state->r3), bounds = read_rect(globals, state->r4);
  int count = list_cols(bounds) * list_rows(bounds); if (count > 16000) { state->r3 = 0; return; }
  const int16_t definitionID = static_cast<int16_t>(state->r6);
  const uint32_t definition = definitionID ? call(InterfaceLib_GetResource, globals, state,
      {0x4c444546, static_cast<uint16_t>(definitionID)}) : 0;
  if (definitionID && !definition) {
    std::fprintf(stderr, "cocaine: Classix list definition %d not found\n", definitionID);
    state->r3 = 0;
    return;
  }
  uint32_t h = new_handle(globals, state, 88 + count * 2), data = new_handle(globals, state, 0), p = deref(globals, h);
  if (!p || !data) { if (h) call(InterfaceLib_DisposeHandle, globals, state, {h}); if (data) call(InterfaceLib_DisposeHandle, globals, state, {data}); state->r3 = 0; return; }
  write_rect(globals, p, view); w32(globals, p + 8, state->r7); w32(globals, p + 16, state->r5); write_rect(globals, p + 20, bounds); w8(globals, p + 37, 1); w8(globals, p + 39, state->r8 ? 8 : 0); w32(globals, p + 56, 0xffffffff); write_rect(globals, p + 72, bounds); w32(globals, p + 80, data); w16(globals, p + 84, count * 2);
  w32(globals, p + 64, definition);
  if (!s16(globals, p + 16)) w16(globals, p + 16, 16); if (!s16(globals, p + 18)) w16(globals, p + 18, std::max(1, int(view.right) - view.left));
  list_visible(globals, p);
  if (definition) list_definition(globals, state, h, 0, 0, 0, 0, 0, false);
  state->r3 = h;
}
CLASSIX_TOOLBOX(LDispose) { uint32_t p = list_ptr(globals, state->r3); if (p) { uint32_t h = state->r3; if (r32(globals, p + 64)) list_definition(globals, state, h, 3, 0, 0, 0, 0, false); call(InterfaceLib_DisposeHandle, globals, state, {r32(globals, p + 80)}); call(InterfaceLib_DisposeHandle, globals, state, {h}); } }
CLASSIX_TOOLBOX(LAddRow) { list_change(globals, state, true, true); }
CLASSIX_TOOLBOX(LAddColumn) { list_change(globals, state, false, true); }
CLASSIX_TOOLBOX(LDelRow) { list_change(globals, state, true, false); }
CLASSIX_TOOLBOX(LDelColumn) { list_change(globals, state, false, false); }
CLASSIX_TOOLBOX(LSetCell) {
  auto l = list_read(globals, state, state->r6); int i = cell_index(l.bounds, point_v(state->r5), point_h(state->r5)); int n = static_cast<int16_t>(state->r4);
  if (i >= 0 && n >= 0 && (!n || valid(globals, state->r3, n))) { l.cells[i].clear(); if (n) l.cells[i].assign(ptr(globals, state->r3), ptr(globals, state->r3) + n); list_write(globals, state, state->r6, l); }
}
CLASSIX_TOOLBOX(LAddToCell) {
  auto l = list_read(globals, state, state->r6); int i = cell_index(l.bounds, point_v(state->r5), point_h(state->r5)); int n = static_cast<int16_t>(state->r4);
  if (i >= 0 && n > 0 && valid(globals, state->r3, n)) { l.cells[i].insert(l.cells[i].end(), ptr(globals, state->r3), ptr(globals, state->r3) + n); list_write(globals, state, state->r6, l); }
}
CLASSIX_TOOLBOX(LClrCell) { auto l = list_read(globals, state, state->r4); int i = cell_index(l.bounds, point_v(state->r3), point_h(state->r3)); if (i >= 0) { l.cells[i].clear(); list_write(globals, state, state->r4, l); } }
CLASSIX_TOOLBOX(LGetCell) {
  auto l = list_read(globals, state, state->r6); int i = cell_index(l.bounds, point_v(state->r5), point_h(state->r5));
  if (valid(globals, state->r4, 2)) { int cap = std::max(0, int(s16(globals, state->r4))); int n = i < 0 ? 0 : std::min<int>(cap, l.cells[i].size()); if (n && valid(globals, state->r3, n)) std::memcpy(ptr(globals, state->r3), l.cells[i].data(), n); w16(globals, state->r4, n); }
}
CLASSIX_TOOLBOX(LGetCellDataLocation) { uint32_t p = list_ptr(globals, state->r6); if (!p) return; QRect b = read_rect(globals, p + 72); int i = cell_index(b, point_v(state->r5), point_h(state->r5)); if (i < 0) return; int a = r16(globals, p + 86 + i * 2) & 0x7fff, z = r16(globals, p + 88 + i * 2) & 0x7fff; if (valid(globals, state->r3, 2)) w16(globals, state->r3, a); if (valid(globals, state->r4, 2)) w16(globals, state->r4, z - a); }
CLASSIX_TOOLBOX(LSetSelect) { auto l = list_read(globals, state, state->r5); int i = cell_index(l.bounds, point_v(state->r4), point_h(state->r4)); if (i >= 0) { l.selected[i] = state->r3 != 0; if (list_write(globals, state, state->r5, l) && (r8(globals, list_ptr(globals, state->r5) + 39) & 8)) list_draw(globals, state, state->r5, state->r4); } }
CLASSIX_TOOLBOX(LGetSelect) {
  if (!valid(globals, state->r4, 4)) { state->r3 = 0; return; }
  auto l = list_read(globals, state, state->r5); uint32_t cell = r32(globals, state->r4); int i = cell_index(l.bounds, point_v(cell), point_h(cell));
  if (i < 0) { state->r3 = 0; return; } bool next = state->r3;
  while (i < int(l.cells.size()) && !l.selected[i] && next) ++i;
  if (i < int(l.cells.size()) && l.selected[i]) { w32(globals, state->r4, make_point(l.bounds.top + i / list_cols(l.bounds), l.bounds.left + i % list_cols(l.bounds))); state->r3 = 1; } else state->r3 = 0;
}
CLASSIX_TOOLBOX(LNextCell) {
  if (!valid(globals, state->r5, 4)) { state->r3 = 0; return; } auto l = list_read(globals, state, state->r6); uint32_t cell = r32(globals, state->r5); int y = point_v(cell), x = point_h(cell);
  if (state->r3 && ++x >= l.bounds.right) { x = l.bounds.left; if (state->r4) ++y; else { state->r3 = 0; return; } } else if (!state->r3 && state->r4) ++y;
  if (cell_index(l.bounds, y, x) < 0) state->r3 = 0; else { w32(globals, state->r5, make_point(y, x)); state->r3 = 1; }
}
CLASSIX_TOOLBOX(LRect) { uint32_t p = list_ptr(globals, state->r5); if (p && valid(globals, state->r3, 8)) write_rect(globals, state->r3, cell_rect(globals, p, state->r4)); }
CLASSIX_TOOLBOX(LDraw) { list_draw(globals, state, state->r4, state->r3); }
CLASSIX_TOOLBOX(LUpdate) { list_update(globals, state, state->r4); }
CLASSIX_TOOLBOX(LActivate) { uint32_t p = list_ptr(globals, state->r4); if (p) w8(globals, p + 37, state->r3 != 0); }
CLASSIX_TOOLBOX(LCellSize) { uint32_t p = list_ptr(globals, state->r4); if (p) { w32(globals, p + 16, state->r3); list_visible(globals, p); } }
CLASSIX_TOOLBOX(LSize) { uint32_t p = list_ptr(globals, state->r5); if (p) { QRect r = read_rect(globals, p); r.right = r.left + static_cast<int16_t>(state->r3); r.bottom = r.top + static_cast<int16_t>(state->r4); write_rect(globals, p, r); list_visible(globals, p); } }
CLASSIX_TOOLBOX(LSetDrawingMode) { uint32_t p = list_ptr(globals, state->r4); if (p) { w8(globals, p + 39, state->r3 ? r8(globals, p + 39) | 8 : r8(globals, p + 39) & ~8); if (state->r3) list_update(globals, state, state->r4); } }
CLASSIX_TOOLBOX(LScroll) { uint32_t p = list_ptr(globals, state->r5); if (p) { QRect v = read_rect(globals, p + 20); v.left += static_cast<int16_t>(state->r3); v.top += static_cast<int16_t>(state->r4); write_rect(globals, p + 20, v); list_visible(globals, p); list_update(globals, state, state->r5); } }
CLASSIX_TOOLBOX(LLastClick) { uint32_t p = list_ptr(globals, state->r3); state->r3 = p ? r32(globals, p + 56) : 0xffffffff; }
CLASSIX_TOOLBOX(LClick) {
  uint32_t p = list_ptr(globals, state->r5); if (!p) { state->r3 = 0; return; } QRect view = read_rect(globals, p), vis = read_rect(globals, p + 20); int x = point_h(state->r3), y = point_v(state->r3);
  if (x < view.left || x >= view.right || y < view.top || y >= view.bottom) { state->r3 = 0; return; }
  int col = vis.left + (x - view.left) / std::max(1, int(s16(globals, p + 18))), row = vis.top + (y - view.top) / std::max(1, int(s16(globals, p + 16)));
  auto l = list_read(globals, state, state->r5); int i = cell_index(l.bounds, row, col); if (i < 0) { state->r3 = 0; return; }
  uint32_t cell = make_point(row, col), ticks = call(InterfaceLib_TickCount, globals, state), last = r32(globals, p + 40); bool dbl = r32(globals, p + 56) == cell && ticks - last <= low_memory_get(globals, 0x2f0, 4);
  std::fill(l.selected.begin(), l.selected.end(), false); l.selected[i] = true; list_write(globals, state, state->r5, l); p = list_ptr(globals, state->r5); w32(globals, p + 40, ticks); w32(globals, p + 56, cell); if (r8(globals, p + 39) & 8) list_update(globals, state, state->r5); state->r3 = dbl;
}
CLASSIX_TOOLBOX(LSearch) {
  auto l = list_read(globals, state, state->r7); if (!valid(globals, state->r6, 4)) { state->r3 = 0; return; }
  int n = static_cast<int16_t>(state->r4); uint32_t c = r32(globals, state->r6); int i = cell_index(l.bounds, point_v(c), point_h(c));
  if (n < 0 || (n && !valid(globals, state->r3, n)) || i < 0) { state->r3 = 0; return; }
  for (; i < int(l.cells.size()); ++i) if (l.cells[i].size() == size_t(n) && (!n || !std::memcmp(l.cells[i].data(), ptr(globals, state->r3), n))) { w32(globals, state->r6, make_point(l.bounds.top + i / list_cols(l.bounds), l.bounds.left + i % list_cols(l.bounds))); state->r3 = 1; return; } state->r3 = 0;
}
CLASSIX_TOOLBOX(LAutoScroll) { }

namespace {
constexpr uint32_t icon_types[] = {0x49434e23, 0x69636c34, 0x69636c38, 0x69637323, 0x69637334, 0x69637338};
uint32_t suite_data(Globals* g, uint32_t h) { uint32_t p = deref(g, h); return valid(g, p, 68) && r32(g, p) == 0x69636f6e ? p : 0; }
int icon_slot(uint32_t type) { for (int i = 0; i < 6; ++i) if (icon_types[i] == type) return i; return -1; }
uint32_t suite_new(Globals* g, State* s) { uint32_t h = new_handle(g, s, 68), p = deref(g, h); if (p) { w32(g, p, 0x69636f6e); for (int i = 0; i < 6; ++i) w32(g, p + 12 + i * 8, icon_types[i]); } return h; }
uint32_t suite_icon(Globals* g, uint32_t h, uint32_t type) { uint32_t p = suite_data(g, h); int i = icon_slot(type); return p && i >= 0 ? r32(g, p + 16 + i * 8) : 0; }
uint32_t icon_get(Globals* g, State* s, uint32_t type, uint32_t id) { return call(InterfaceLib_GetResource, g, s, {type, static_cast<uint16_t>(id)}); }
int icon_plot(Globals* g, State* s, uint32_t rect, uint32_t h, int side, bool masked) {
  uint32_t data = deref(g, h); unsigned plane = side * side / 8;
  if (!valid(g, rect, 8) || !valid(g, data, plane) || handle_size(g, s, h) < plane) return kResNotFound;
  uint32_t port = current_port_address(g); if (!valid(g, port, 16)) return kParamErr;
  uint32_t dst = port + 2;
  if (r16(g, port + 6) & 0x8000) { uint32_t pm = deref(g, r32(g, port + 2)); if (!valid(g, pm, 14)) return kParamErr; dst = pm; }
  Scratch bm(g, 14), bounds(g, 8), mask(g, 14);
  w32(g, bm.address(), data); w16(g, bm.address() + 4, side / 8); write_rect(g, bm.address() + 6, {0, 0, static_cast<int16_t>(side), static_cast<int16_t>(side)}); write_rect(g, bounds.address(), {0, 0, static_cast<int16_t>(side), static_cast<int16_t>(side)});
  if (masked && handle_size(g, s, h) >= plane * 2 && valid(g, data + plane, plane)) {
    std::memcpy(mask.data(), bm.data(), 14); w32(g, mask.address(), data + plane);
    call(InterfaceLib_CopyMask, g, s, {bm.address(), mask.address(), dst, bounds.address(), bounds.address(), rect});
  } else call(InterfaceLib_CopyBits, g, s, {bm.address(), dst, bounds.address(), rect, 0, 0});
  return 0;
}
bool pt_inside(Globals* g, uint32_t pt, uint32_t rect) { if (!valid(g, rect, 8)) return false; QRect r = read_rect(g, rect); int y = point_v(pt), x = point_h(pt); return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
bool rect_intersect(Globals* g, uint32_t a, uint32_t b) { if (!valid(g, a, 8) || !valid(g, b, 8)) return false; QRect x = read_rect(g, a), y = read_rect(g, b); return !x.empty() && !y.empty() && x.left < y.right && x.right > y.left && x.top < y.bottom && x.bottom > y.top; }
}
CLASSIX_TOOLBOX(NewIconSuite) { if (!valid(globals, state->r3, 4)) { state->r3 = err(kParamErr); return; } uint32_t out = state->r3, h = suite_new(globals, state); w32(globals, out, h); state->r3 = h ? 0 : err(kMemFullErr); }
CLASSIX_TOOLBOX(AddIconToSuite) { uint32_t p = suite_data(globals, state->r4); int slot = icon_slot(state->r5); if (!p || slot < 0) { state->r3 = err(kParamErr); return; } w32(globals, p + 16 + 8 * slot, state->r3); state->r3 = 0; }
CLASSIX_TOOLBOX(GetIconFromSuite) { uint32_t p = suite_data(globals, state->r4); int slot = icon_slot(state->r5); if (!p || slot < 0 || !valid(globals, state->r3, 4)) { state->r3 = err(kParamErr); return; } w32(globals, state->r3, r32(globals, p + 16 + 8 * slot)); state->r3 = 0; }
CLASSIX_TOOLBOX(DisposeIconSuite) { uint32_t h = state->r3, p = suite_data(globals, h); if (!p) { state->r3 = err(kParamErr); return; } if (state->r4) for (int i = 0; i < 6; ++i) { uint32_t data = r32(globals, p + 16 + i * 8); if (data) call(InterfaceLib_DisposeHandle, globals, state, {data}); } call(InterfaceLib_DisposeHandle, globals, state, {h}); state->r3 = 0; }
CLASSIX_TOOLBOX(GetIconSuite) {
  uint32_t out = state->r3, id = state->r4, selector = state->r5; if (!valid(globals, out, 4)) { state->r3 = err(kParamErr); return; }
  uint32_t h = suite_new(globals, state), p = suite_data(globals, h); if (!p) { w32(globals, out, 0); state->r3 = err(kMemFullErr); return; }
  bool any = false; for (int i = 0; i < 6; ++i) if (selector & (1u << (i < 3 ? i : i + 5))) { uint32_t icon = icon_get(globals, state, icon_types[i], id); w32(globals, p + 16 + i * 8, icon); any |= icon != 0; }
  if (!any) { call(InterfaceLib_DisposeHandle, globals, state, {h}); h = 0; } w32(globals, out, h); state->r3 = any ? 0 : err(kResNotFound);
}
CLASSIX_TOOLBOX(GetIcon) { state->r3 = icon_get(globals, state, 0x49434f4e, state->r3); }
CLASSIX_TOOLBOX(PlotIcon) { icon_plot(globals, state, state->r3, state->r4, 32, false); }
CLASSIX_TOOLBOX(PlotIconHandle) { state->r3 = err(icon_plot(globals, state, state->r3, state->r6, 32, true)); }
CLASSIX_TOOLBOX(PlotSICNHandle) { state->r3 = err(icon_plot(globals, state, state->r3, state->r6, 16, false)); }
CLASSIX_TOOLBOX(PlotIconID) { uint32_t h = icon_get(globals, state, 0x49434e23, state->r6); state->r3 = err(icon_plot(globals, state, state->r3, h, 32, true)); }
CLASSIX_TOOLBOX(PlotIconSuite) { uint32_t h = suite_icon(globals, state->r6, 0x49434e23); int side = 32; if (!h) { h = suite_icon(globals, state->r6, 0x69637323); side = 16; } state->r3 = err(icon_plot(globals, state, state->r3, h, side, true)); }
CLASSIX_TOOLBOX(PtInIconID) { state->r3 = pt_inside(globals, state->r3, state->r4); }
CLASSIX_TOOLBOX(PtInIconMethod) { state->r3 = pt_inside(globals, state->r3, state->r4); }
CLASSIX_TOOLBOX(PtInIconSuite) { state->r3 = pt_inside(globals, state->r3, state->r4); }
CLASSIX_TOOLBOX(RectInIconID) { state->r3 = rect_intersect(globals, state->r3, state->r4); }
CLASSIX_TOOLBOX(RectInIconMethod) { state->r3 = rect_intersect(globals, state->r3, state->r4); }
CLASSIX_TOOLBOX(RectInIconSuite) { state->r3 = rect_intersect(globals, state->r3, state->r4); }
CLASSIX_TOOLBOX(IconIDToRgn) { if (!valid(globals, state->r4, 8) || !deref(globals, state->r3)) { state->r3 = err(kParamErr); return; } call(InterfaceLib_RectRgn, globals, state, {state->r3, state->r4}); state->r3 = 0; }
CLASSIX_TOOLBOX(IconSuiteToRgn) { if (!valid(globals, state->r4, 8) || !deref(globals, state->r3)) { state->r3 = err(kParamErr); return; } call(InterfaceLib_RectRgn, globals, state, {state->r3, state->r4}); state->r3 = 0; }
CLASSIX_TOOLBOX(IconMethodToRgn) { if (!valid(globals, state->r4, 8) || !deref(globals, state->r3)) { state->r3 = err(kParamErr); return; } call(InterfaceLib_RectRgn, globals, state, {state->r3, state->r4}); state->r3 = 0; }
CLASSIX_TOOLBOX(SetSuiteLabel) { uint32_t p = suite_data(globals, state->r3); if (!p || state->r4 > 7) { state->r3 = err(kParamErr); return; } w16(globals, p + 4, state->r4); state->r3 = 0; }
CLASSIX_TOOLBOX(GetSuiteLabel) { uint32_t p = suite_data(globals, state->r3); state->r3 = p ? r16(globals, p + 4) : 0; }
CLASSIX_TOOLBOX(MakeIconCache) { if (!valid(globals, state->r3, 4)) { state->r3 = err(kParamErr); return; } uint32_t out = state->r3, proc = state->r4, data = state->r5, h = suite_new(globals, state), p = suite_data(globals, h); if (p) { w32(globals, p + 60, proc); w32(globals, p + 64, data); } w32(globals, out, h); state->r3 = h ? 0 : err(kMemFullErr); }
CLASSIX_TOOLBOX(SetIconCacheData) { uint32_t p = suite_data(globals, state->r3); if (!p) { state->r3 = err(kParamErr); return; } w32(globals, p + 64, state->r4); state->r3 = 0; }
CLASSIX_TOOLBOX(SetIconCacheProc) { uint32_t p = suite_data(globals, state->r3); if (!p) { state->r3 = err(kParamErr); return; } w32(globals, p + 60, state->r4); state->r3 = 0; }
CLASSIX_TOOLBOX(GetIconCacheData) { uint32_t p = suite_data(globals, state->r3); if (!p || !valid(globals, state->r4, 4)) { state->r3 = err(kParamErr); return; } w32(globals, state->r4, r32(globals, p + 64)); state->r3 = 0; }
CLASSIX_TOOLBOX(GetIconCacheProc) { uint32_t p = suite_data(globals, state->r3); if (!p || !valid(globals, state->r4, 4)) { state->r3 = err(kParamErr); return; } w32(globals, state->r4, r32(globals, p + 60)); state->r3 = 0; }
CLASSIX_TOOLBOX(ForEachIconDo) { state->r3 = err(kUnimpErr); }
CLASSIX_TOOLBOX(PlotIconMethod) { state->r3 = err(kUnimpErr); }
CLASSIX_TOOLBOX(LoadIconCache) { state->r3 = err(kUnimpErr); }
CLASSIX_TOOLBOX(GetLabel) { if (state->r3 > 7) { state->r3 = err(kParamErr); return; } if (valid(globals, state->r4, 6)) std::memset(ptr(globals, state->r4), 0xff, 6); if (valid(globals, state->r5)) w8(globals, state->r5, 0); state->r3 = 0; }

namespace {
std::vector<std::vector<uint8_t>> menu_colors;
uint32_t menu_color_handle = 0;
void insert_resources(Globals* g, State* s, uint32_t menu, uint32_t type, uint32_t after) {
  int count = static_cast<int16_t>(call(InterfaceLib_CountResources, g, s, {type}));
  Scratch id(g, 2), kind(g, 4), name(g, 256);
  for (int i = 1; i <= count; ++i) {
    uint32_t h = call(InterfaceLib_GetIndResource, g, s, {type, static_cast<uint32_t>(i)}); if (!h) continue;
    call(InterfaceLib_GetResInfo, g, s, {h, id.address(), kind.address(), name.address()});
    if (!r8(g, name.address())) continue;
    call(InterfaceLib_InsertMenuItem, g, s, {menu, name.address(), after++});
  }
}
}
CLASSIX_TOOLBOX(InsertResMenu) { insert_resources(globals, state, state->r3, state->r4, state->r5); }
CLASSIX_TOOLBOX(InsertIntlResMenu) { insert_resources(globals, state, state->r3, state->r4, state->r5); }
CLASSIX_TOOLBOX(InsertFontResMenu) { insert_resources(globals, state, state->r3, 0x464f4e44, state->r4); }
CLASSIX_TOOLBOX(InitProcMenu) { }
CLASSIX_TOOLBOX(FlashMenuBar) { }
CLASSIX_TOOLBOX(SystemMenu) { }
CLASSIX_TOOLBOX(PopUpMenuSelect) { state->r3 = 0; }
CLASSIX_TOOLBOX(SetMCEntries) {
  int count = static_cast<int16_t>(state->r3); uint32_t p = state->r4;
  if (count < 0 || !valid(globals, p, size_t(count) * 28)) return;
  for (int i = 0; i < count; ++i) {
    uint32_t entry = p + i * 28; uint16_t id = r16(globals, entry), item = r16(globals, entry + 2);
    auto found = std::find_if(menu_colors.begin(), menu_colors.end(), [=](const auto& x) { return (unsigned(x[0]) << 8 | x[1]) == id && (unsigned(x[2]) << 8 | x[3]) == item; });
    std::vector<uint8_t> v(ptr(globals, entry), ptr(globals, entry) + 28);
    if (found == menu_colors.end()) menu_colors.push_back(std::move(v)); else *found = std::move(v);
  }
}
CLASSIX_TOOLBOX(DeleteMCEntries) {
  uint16_t id = state->r3, item = state->r4;
  menu_colors.erase(std::remove_if(menu_colors.begin(), menu_colors.end(), [=](const auto& x) { return (unsigned(x[0]) << 8 | x[1]) == id && (item == 0xffff || (unsigned(x[2]) << 8 | x[3]) == item); }), menu_colors.end());
}
CLASSIX_TOOLBOX(GetMCInfo) {
  uint32_t h = new_handle(globals, state, 2 + menu_colors.size() * 28), p = deref(globals, h); if (p) { w16(globals, p, menu_colors.size()); for (size_t i = 0; i < menu_colors.size(); ++i) std::memcpy(ptr(globals, p + 2 + i * 28), menu_colors[i].data(), 28); } state->r3 = h;
}
CLASSIX_TOOLBOX(SetMCInfo) {
  uint32_t h = state->r3, p = deref(globals, h); if (!valid(globals, p, 2)) return; unsigned count = r16(globals, p); if (handle_size(globals, state, h) < 2 + count * 28) return;
  menu_colors.clear(); call(InterfaceLib_SetMCEntries, globals, state, {count, p + 2});
}
CLASSIX_TOOLBOX(GetMCEntry) {
  uint16_t id = state->r3, item = state->r4;
  if (menu_color_handle) call(InterfaceLib_DisposeHandle, globals, state, {menu_color_handle});
  menu_color_handle = 0;
  for (const auto& x : menu_colors) if ((unsigned(x[0]) << 8 | x[1]) == id && (unsigned(x[2]) << 8 | x[3]) == item) { menu_color_handle = handle_from_bytes(globals, state, x.data(), x.size()); break; }
  state->r3 = deref(globals, menu_color_handle);
}
CLASSIX_TOOLBOX(DisposeMCInfo) { if (state->r3) call(InterfaceLib_DisposeHandle, globals, state, {state->r3}); }
CLASSIX_TOOLBOX(InitPalettes) { }
CLASSIX_TOOLBOX(ActivatePalette) { }
CLASSIX_TOOLBOX(RestoreDeviceClut) { }
CLASSIX_TOOLBOX(AnimateEntry) {
  auto it = window_palettes.find(state->r3); if (it == window_palettes.end()) return;
  uint32_t p = palette_entry(globals, state, it->second, static_cast<int16_t>(state->r4));
  if (p && valid(globals, state->r5, 6)) std::memcpy(ptr(globals, p), ptr(globals, state->r5), 6);
}
CLASSIX_TOOLBOX(PmBackColor) {
  auto it = window_palettes.find(current_port_address(globals)); if (it == window_palettes.end()) return;
  uint32_t p = palette_entry(globals, state, it->second, static_cast<int16_t>(state->r3)); if (p) call(InterfaceLib_RGBBackColor, globals, state, {p});
}
