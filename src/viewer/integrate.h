#pragma once

// The viewer's macOS-integrated mode for ordinary Leopard (Mac OS X) guests:
// COCAINE_INTEGRATED=1 presents each guest window as a native macOS window
// showing the window's own backing store, which its program publishes, with
// the Mac's own title bar in place of Leopard's, instead of one desktop
// window. A guest Python helper
// (windows_guest.py) streams the window list; these records are plain C++
// so tests can check them without AppKit.

#include <cstdint>
#include <string>
#include <vector>

struct IntegratedGuestWindow {
  uint32_t id = 0;
  int32_t layer = 0;
  int32_t x = 0, y = 0;  // guest display pixels, (0, 0) top left
  int32_t width = 0, height = 0;
  int32_t alpha_milli = 1000;  // opacity in thousandths
  std::string title;
};

// One helper line: "W <id> <layer> <x> <y> <w> <h> <alpha> <base64 title>".
bool parse_integrated_window(const std::string& line, IntegratedGuestWindow& out);

// Whether the viewer presents this window as a native one: a visible
// program window, not the desktop, the guest menu bar the Mac's own replaces,
// or the window server's cursor.
bool integrated_window_presented(const IntegratedGuestWindow& window);

// Whether a program has taken the whole guest display, as a fullscreen game
// does with CGDisplayCapture: the window server's shield window, at level
// 1000 or above, covers all of it. The viewer then shows the display itself.
bool integrated_display_captured(const std::vector<IntegratedGuestWindow>& windows,
                                 int32_t width, int32_t height);

enum IntegratedMenuFlags : uint32_t {
  kIntegratedMenuEnabled = 1,
  kIntegratedMenuChecked = 2,
  kIntegratedMenuSeparator = 4,
};
struct IntegratedMenuItem {
  uint32_t id = 0, parent = 0, flags = 0, key = 0, modifiers = 0;
  std::string title;
  bool operator==(const IntegratedMenuItem&) const = default;
};
struct IntegratedMenus {
  uint32_t revision = 0;
  bool active = false;
  std::vector<IntegratedMenuItem> items;
};
std::string integrated_menu_records(const IntegratedMenus& menus);
bool parse_integrated_menus(const std::string& text, IntegratedMenus& out);
std::string integrated_menu_path(const std::string& session, int pid);
// Besides {revision, item} menu selections, the menu input socket takes
// three-word requests about one of the program's windows, {request, window
// id, argument}:
constexpr uint32_t kIntegratedOrderFront = 0x4F524452;  // "ORDR": bring it to the front
constexpr uint32_t kIntegratedClose = 0x434C4F53;       // "CLOS": as its close button does
// "MOVE": put its top left at guest display (x, y), argument (x << 16) | (y & 0xFFFF)
constexpr uint32_t kIntegratedMove = 0x4D4F5645;
// "SIZE": make its whole frame width x height, argument (width << 16) | height,
// keeping its top left where it is
constexpr uint32_t kIntegratedResize = 0x53495A45;
inline uint32_t integrated_pack(int32_t high, int32_t low) {
  return (uint32_t)(uint16_t)high << 16 | (uint16_t)low;
}
inline int32_t integrated_high(uint32_t word) { return (int16_t)(word >> 16); }
inline int32_t integrated_low(uint32_t word) { return (int16_t)(word & 0xFFFF); }

// One guest window's own backing store, published by the program that owns
// it each time it flushes the window (src/kernel/window_bridge.cpp), and
// shown by the viewer in a native macOS window. A seqlock: `sequence` is odd
// while the writer changes the header or pixels. A file outgrown by its
// window is marked retired and replaced under the same name.
constexpr uint32_t kIntegratedSurfaceMagic = 0x4E495743;  // "CWIN"
enum IntegratedSurfaceFlags : uint32_t {
  kIntegratedSurfaceBigEndian = 1,  // A R G B bytes (PowerPC); else B G R A
  kIntegratedSurfaceRetired = 2,
  // The window draws straight to the display: no pixels here; the viewer
  // shows that part of the guest display instead.
  kIntegratedSurfaceDirect = 4,
  kIntegratedSurfaceFramed = 8,  // `frame`, `title_height` and `parent` are known
};
// How the guest's toolkit (Cocoa or Carbon) frames the window, which the Mac
// then frames the same way in its place.
enum IntegratedWindowFrame : uint32_t {
  kIntegratedFrameTitled = 1,  // its title bar, `title_height` pixels, is the Mac's instead
  kIntegratedFrameClosable = 2,
  kIntegratedFrameMiniaturizable = 4,
  kIntegratedFrameResizable = 8,
  kIntegratedFrameUtility = 16,  // a panel's small title bar
  kIntegratedFrameSheet = 32,    // attached to `parent`
};
struct IntegratedSurfaceHeader {
  uint32_t magic, sequence, window, flags;
  uint32_t width, height;  // pixels, stored tightly at width * 4 bytes a row
  int32_t x, y;            // the window's top left, guest display pixels
  uint32_t capacity;       // pixel bytes the file has room for
  uint32_t owner;          // the guest program's host pid
  uint32_t frame;          // IntegratedWindowFrame bits
  uint32_t title_height;   // guest pixels at the top drawn as its title bar
  uint32_t parent;         // the window it belongs to (a sheet's, a child's), or 0
  uint32_t reserved[3];
};
static_assert(sizeof(IntegratedSurfaceHeader) == 64);
std::string integrated_surface_path(const std::string& session, uint32_t window);

// Shows the display file's guest windows as native macOS windows until the
// writer goes away or the user quits. The arguments are run_viewer's.
int run_integrated_viewer(const char* path, const std::string& session,
                          const std::string& self, const std::string& sysroot,
                          const std::string& host_app_path);
