// Checks the integrated viewer's window records: parsing the guest helper's
// lines, which windows are presented, and the menu snapshot round trip.
#include "viewer/integrate.h"

#include <cstdint>
#include <string>

int main() {
  IntegratedMenus menus{17, true, 3, 1, {
      {1, 0, kIntegratedMenuEnabled, 0, 0, "Application"},
      {2, 1, kIntegratedMenuEnabled | kIntegratedMenuChecked, 'q', 1, "Quit\nApplication"},
      {3, 1, kIntegratedMenuSeparator, 0, 0, ""},
      {4, 1, kIntegratedMenuEnabled, 0, 0, "Submenu"},
      {5, 4, 0, 0, 0, "Disabled"},
  }};
  IntegratedMenus decoded;
  if (!parse_integrated_menus(integrated_menu_records(menus), decoded) ||
      decoded.revision != 17 || !decoded.active || decoded.ui_mode != 3 ||
      decoded.ui_options != 1 || decoded.items != menus.items) return 20;
  // Snapshots without a UI mode (from before it was added) still parse; a
  // half-given one doesn't.
  if (!parse_integrated_menus("S 1 1\nE\n", decoded) || decoded.ui_mode) return 22;
  if (parse_integrated_menus("S 1 1 3\nE\n", decoded) ||
      parse_integrated_menus("S 1 1 3 0 9\nE\n", decoded)) return 23;
  if (parse_integrated_menus("S 1 1\nM 1 1 1 0 0 QQ==\nE\n", decoded) ||
      parse_integrated_menus("S 1 1\nM 2 0 1 0 0 QQ==\nE\n", decoded) ||
      parse_integrated_menus("S 1 1\nM 1 0 1 0 0 !!!!\nE\n", decoded) ||
      parse_integrated_menus("S 1 1\n", decoded) ||
      parse_integrated_menus("S 1 1\nE\ntrailing\n", decoded)) return 21;
  IntegratedGuestWindow window;
  // A plain document window: "Untitled" base64-encoded.
  if (!parse_integrated_window("W 42 0 100 200 300 150 1000 VW50aXRsZWQ=", window) ||
      window.id != 42 || window.layer != 0 || window.x != 100 || window.y != 200 ||
      window.width != 300 || window.height != 150 || window.alpha_milli != 1000 ||
      window.title != "Untitled") return 1;
  // "-" is an empty title; negative positions are partly off-screen windows.
  if (!parse_integrated_window("W 7 24 -10 -5 1300 22 850 -", window) ||
      window.layer != 24 || window.x != -10 || !window.title.empty()) return 2;
  // Malformed lines are refused.
  if (parse_integrated_window("W 1 0 0 0", window)) return 3;
  if (parse_integrated_window("X 1 0 0 0 10 10 1000 -", window)) return 4;
  if (parse_integrated_window("W 1 0 0 0 10 10 1000 !!!!", window)) return 5;
  if (parse_integrated_window("W -1 0 0 0 10 10 1000 -", window)) return 6;

  // An ordinary window is presented, wherever the guest has it.
  parse_integrated_window("W 1 0 -50 -20 200 100 1000 -", window);
  if (!integrated_window_presented(window)) return 7;
  // Pop-up menus and modal panels are too.
  parse_integrated_window("W 2 101 10 10 120 200 1000 -", window);
  if (!integrated_window_presented(window)) return 8;
  // The guest's menu bar (level 24) is not: the Mac's own menu bar shows its
  // menus. Nor the desktop (negative level), the window server's cursor
  // (level 2147483630), or a fully transparent or empty window.
  parse_integrated_window("W 3 24 0 0 1280 22 1000 -", window);
  if (integrated_window_presented(window)) return 9;
  parse_integrated_window("W 4 -2147483623 0 0 1280 800 1000 -", window);
  if (integrated_window_presented(window)) return 10;
  parse_integrated_window("W 5 2147483630 10 10 16 16 1000 -", window);
  if (integrated_window_presented(window)) return 11;
  parse_integrated_window("W 6 0 40 60 200 100 0 -", window);
  if (integrated_window_presented(window)) return 12;
  parse_integrated_window("W 7 0 40 60 0 100 1000 -", window);
  if (integrated_window_presented(window)) return 13;

  // A captured display: the window server's shield window covers it all.
  // The cursor alone, or a window-server-level window covering only part of
  // the display, is not a capture.
  std::vector<IntegratedGuestWindow> list(2);
  parse_integrated_window("W 5 2147483630 10 10 16 16 1000 -", list[0]);
  parse_integrated_window("W 9 0 0 22 1280 778 1000 -", list[1]);
  if (integrated_display_captured(list, 1280, 800)) return 14;
  parse_integrated_window("W 8 2147483628 0 0 1280 400 1000 -", list[1]);
  if (integrated_display_captured(list, 1280, 800)) return 15;
  parse_integrated_window("W 8 2147483628 0 0 1280 800 1000 -", list[1]);
  if (!integrated_display_captured(list, 1280, 800)) return 16;

  // Window requests' packed arguments keep their signs.
  const uint32_t packed = integrated_pack(-40, 1200);
  if (integrated_high(packed) != -40 || integrated_low(packed) != 1200) return 17;
  return 0;
}
