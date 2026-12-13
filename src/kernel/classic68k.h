#pragma once

#include <cstdint>
#include <cstdio>
#include <array>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "macho/classic.h"
#include "audio/classic_sound_input.h"
#include "../../cmake/ClassicPresentationGeometry.h"

class ClassicIntegratedPresentation;

struct ClassicLaunch {
  int fork = -1;
  std::vector<ClassicResource> resources;
  uint64_t max_instructions = ~0ull;
  bool trace = false;
  bool started = false;
  ClassicIntegratedPresentation* integrated = nullptr;
  std::string working_directory;
  std::string application_path;
};

struct ClassicVolumeInfo {
  int16_t error = 0;
  int16_t reference = 0;
  uint32_t process_id = 0;
  int16_t volume_reference = 0;
  uint32_t directory_id = 0;
  std::array<uint8_t, 32> name{};
};

struct ClassicFCBInfo {
  int16_t error = 0;
  std::array<uint8_t, 30> fields{};
  std::array<uint8_t, 32> name{};
  int16_t volume_reference = 0;
  int16_t working_directory_reference = 0;
};

struct ClassicInputEvent {
  bool available = false;
  uint16_t what = 0;
  uint32_t message = 0;
  uint32_t when = 0;
  uint32_t current_ticks = 0;
  int16_t v = 0, h = 0;
  uint16_t modifiers = 0;
  uint32_t close_window = 0;
};

struct ClassicIntegratedRect {
  int16_t top, left, bottom, right;
};

struct ClassicIntegratedWindow {
  uint32_t guest_id;
  std::vector<uint8_t> title;
  std::array<int16_t, 4> bounds;
  bool visible;
  std::vector<ClassicIntegratedRect> visible_content;
  std::vector<ClassicIntegratedRect> invalid_content;
  bool titled = true;
  // Rows at the window's top that lie under the guest menu bar (MBarHeight) and are never shown.
  int16_t hidden_top = 0;
  bool closable = true;
  bool resizable = true;
  bool dialog = false;
};

inline bool classic_window_covers_display(const std::array<int16_t, 4>& bounds,
                                          bool visible, bool dialog,
                                          uint16_t width, uint16_t height) {
  return visible && !dialog && classic_presentation::covers_display(
      bounds[1], bounds[0], bounds[3], bounds[2], 0, 0, width, height);
}

struct ClassicIntegratedGeometryRequest {
  uint32_t guest_id = 0;
  std::array<int16_t, 4> bounds{};
};

struct ClassicIntegratedMenuItem {
  std::vector<uint8_t> title;
  bool enabled = false;
  bool checked = false;
  bool separator = false;
  uint8_t shortcut = 0;
  int16_t submenu_id = 0;
  bool hierarchical = false;
  bool submenu_available = false;
  std::vector<ClassicIntegratedMenuItem> submenu_items;
};

struct ClassicIntegratedMenu {
  int16_t id;
  std::vector<uint8_t> title;
  bool enabled = false;
  std::vector<ClassicIntegratedMenuItem> items;
};

struct ClassicIntegratedAlertItem {
  int16_t number;
  uint8_t type;
  bool enabled;
  std::array<int16_t, 4> bounds;
  std::vector<uint8_t> text;
  int16_t value = 0;
  int16_t selection_start = -1, selection_end = -1;
  bool guest_drawn = false;
  std::vector<ClassicIntegratedMenuItem> menu_items{};
  int16_t popup_title_width = 0;
  bool visible = true;
};

class ClassicScrapBridge {
 public:
  virtual ~ClassicScrapBridge() = default;
  // Serialized Classic type/length/data records; generation identifies a snapshot.
  virtual int read(std::vector<uint8_t>& records, uint64_t& generation) = 0;
  virtual int write(std::span<const uint8_t> records, uint64_t expected_generation,
                    bool clear, uint64_t& generation) = 0;
};

std::unique_ptr<ClassicScrapBridge> create_classic_native_scrap_bridge(
    const std::string& pasteboard_name = {});

bool classic_integrated_update_backing(
    uint16_t screen_width, uint16_t screen_height,
    const std::array<int16_t, 4>& window_bounds,
    std::span<const ClassicIntegratedRect> visible_content,
    std::span<const uint8_t> screen_pixels, std::span<uint8_t> backing_pixels,
    bool& changed,
    std::span<const ClassicIntegratedRect> invalid_content = {});
bool classic_integrated_resize_backing(
    uint16_t old_width, uint16_t old_height,
    std::span<const uint8_t> old_pixels,
    uint16_t new_width, uint16_t new_height,
    std::span<uint8_t> new_pixels);
bool classic_integrated_map_mouse_point(const std::array<int16_t, 4>& window_bounds,
                                        double view_x, double view_y,
                                        double view_width, double view_height,
                                        int16_t& guest_h, int16_t& guest_v);

class ClassicIntegratedPresentation {
 public:
  virtual ~ClassicIntegratedPresentation() = default;
  virtual ClassicScrapBridge* scrap_bridge() { return nullptr; }
  virtual bool synchronize(uint16_t screen_width, uint16_t screen_height,
                           std::span<const ClassicIntegratedWindow> windows,
                           std::span<const ClassicIntegratedMenu> menus,
                           std::span<const uint8_t> pixels,
                           std::span<const uint8_t> color_table) = 0;
  virtual bool set_drag_outline(std::span<const ClassicIntegratedRect> rectangles,
                                const std::array<uint8_t, 8>&) {
    if (rectangles.empty()) return true;
    std::fprintf(stderr, "cocaine: integrated Classic drag outlines are unavailable\n");
    return false;
  }
  virtual bool set_drag_image(std::span<const uint8_t> pixels,
                              std::span<const uint8_t> coverage,
                              std::span<const uint8_t> color_table) {
    if (coverage.empty()) return true;
    std::fprintf(stderr, "cocaine: integrated Classic screen drag images are unavailable\n");
    return false;
  }
  virtual bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                           bool& found) = 0;
  virtual bool take_menu_selection(uint32_t& result, bool& found) = 0;
  virtual bool take_geometry_request(ClassicIntegratedGeometryRequest& request,
                                      bool& found) = 0;
  virtual bool key_state(std::array<uint8_t, 16>& keys) = 0;
  virtual bool cursor_visible(bool) {
    std::fprintf(stderr, "cocaine: integrated Classic cursor control is unavailable\n");
    return false;
  }
  virtual bool set_cursor(std::span<const uint8_t>) {
    std::fprintf(stderr, "cocaine: integrated Classic cursor shapes are unavailable\n");
    return false;
  }
  virtual bool set_color_cursor(std::span<const uint8_t>, int16_t, int16_t) {
    std::fprintf(stderr, "cocaine: integrated Classic color cursors are unavailable\n");
    return false;
  }
  virtual bool take_close_request(bool& requested) = 0;
  virtual std::array<uint16_t, 2> restart_resolution() const { return {}; }
  virtual void set_idle_callback(std::function<void()> callback) = 0;
  virtual bool set_standard_file_background(bool) { return true; }
  virtual bool finish_window_transition() { return true; }
  virtual bool run_alert(uint32_t, std::span<const ClassicIntegratedAlertItem>,
                         int16_t, int16_t&) {
    std::fprintf(stderr, "cocaine: integrated Classic alerts are unavailable\n");
    return false;
  }
  virtual bool run_dialog(uint32_t window, std::span<ClassicIntegratedAlertItem> items,
                          int16_t default_item, int16_t& result,
                          ClassicInputEvent& event) {
    std::fprintf(stderr, "cocaine: integrated Classic dialogs are unavailable\n");
    return false;
  }
  virtual bool draw_dialog(uint32_t, std::span<ClassicIntegratedAlertItem>) {
    std::fprintf(stderr, "cocaine: integrated Classic dialog drawing is unavailable\n");
    return false;
  }
};

std::unique_ptr<ClassicIntegratedPresentation> create_classic_integrated_presentation(
    const std::string& application_path, int resource_fork,
    std::span<const ClassicResource> resources, std::string& error);

enum class ClassicRectOperation { Frame, Paint, Erase, Invert, Fill };
enum class ClassicShape { Rectangle, RoundRectangle, Oval, Arc };
enum class ClassicBitmapFormat { Monochrome, Indexed, Direct };
using ClassicClip = std::vector<std::array<int16_t, 4>>;
struct ClassicTextStyle {
  int16_t font, size, mode;
  uint8_t face;
};

struct Classic68kMemory {
  std::function<bool(uint32_t, uint32_t)> valid;
  std::function<uint8_t(uint32_t)> read;
  std::function<void(uint32_t, uint8_t)> write;
  std::function<int(uint32_t, bool, bool, uint32_t&)> new_pointer;
  std::function<int(uint32_t, bool, bool, uint32_t&)> new_handle;
  std::function<int(uint32_t, bool)> pointer_operation;
  std::function<uint32_t(uint32_t)> get_trap_address;
  std::function<uint32_t(uint32_t, uint16_t)> get_resource;
  std::function<int(uint32_t)> detach_resource;
  std::function<int(uint32_t)> release_resource;
  std::function<int(uint32_t, uint32_t&)> gestalt;
  std::function<int(uint32_t)> handle_size;
  std::function<uint32_t(uint32_t)> recover_handle;
  std::function<int(uint32_t)> dispose_handle;
  std::function<uint32_t()> window_manager_port;
  std::function<uint32_t()> color_window_manager_port;
  std::function<uint32_t()> main_graphics_device;
  std::function<bool(uint32_t, uint32_t&, bool&)> get_aux_window;
  std::function<bool(uint32_t, std::array<uint8_t, 8>&, bool)> pen_pattern;
  std::function<bool(uint32_t, int16_t, int16_t)> set_pen_size;
  std::function<bool(uint32_t, std::array<uint8_t, 8>&, bool)> background_pattern;
  std::function<bool(uint32_t, std::array<uint16_t, 3>&, bool, bool)> port_color;
  std::function<void(uint32_t, uint32_t, uint32_t)> vbl_task_installed;
  std::function<void(uint32_t)> vbl_task_removed;
  std::function<void(uint32_t, uint32_t&, uint32_t&)> vbl_task_context;
  std::function<bool(uint32_t)> mixed_mode_ppc_target_valid;
  std::function<bool(uint32_t, uint32_t, uint32_t, std::span<const uint32_t>,
                     uint32_t&, std::string&)> call_mixed_mode_ppc;
  std::function<bool(uint16_t, uint32_t&, uint32_t&, uint32_t, std::string&)> toolbox_trap;
};

struct ClassicResourceFork {
  int descriptor = -1;
  int16_t error = 0;
};

// One argument of a Leopard File Manager call. Pointer arguments pass the
// guest address of a copy of `bytes`; each link stores another pointer
// argument's guest address at an offset within this one. Output arguments are
// copied back with their link fields restored.
struct ClassicFileArgument {
  uint32_t value = 0;
  bool pointer = false;
  bool output = false;
  std::vector<uint8_t> bytes;
  std::vector<std::pair<uint32_t, size_t>> links;
};

struct ClassicFileDialog {
  bool save = false;
  bool confirm_replace = false;
  bool native = false;
  uint32_t point = UINT32_MAX;
  std::string prompt, name, folder;
  std::string path, error;
  int16_t volume = 0;
  uint32_t directory = 0;
  std::vector<std::string> entries;
  int32_t selection = 0;
};

class ClassicFileSystem {
 public:
  virtual ~ClassicFileSystem() = default;
  virtual bool get_volume(bool hierarchical, bool want_name, ClassicVolumeInfo& info) = 0;
  virtual bool get_application_fcb(bool want_name, ClassicFCBInfo& info) = 0;
  virtual bool read_resource(int descriptor, uint64_t offset, std::span<uint8_t> bytes) = 0;
  // Resolves raw Classic filename bytes; a successful descriptor transfers to the caller.
  virtual bool open_resource_fork(std::span<const uint8_t> name, ClassicResourceFork& info) = 0;
  // Resolves a 70-byte FSSpec; a successful descriptor transfers to the caller.
  virtual bool open_resource_fork_spec(std::span<const uint8_t>, ClassicResourceFork&) {
    std::fprintf(stderr, "cocaine: Classic FSSpec resource files are unavailable\n");
    return false;
  }
  // Calls an exported Leopard File Manager routine with big-endian arguments.
  virtual bool call_file_manager(const char* routine, std::span<ClassicFileArgument>, uint32_t&) {
    std::fprintf(stderr, "cocaine: Classic File Manager routine %s is unavailable\n", routine);
    return false;
  }
  virtual bool standard_file_dialog(ClassicFileDialog&) {
    std::fprintf(stderr, "cocaine: Classic Standard File presentation is unavailable\n");
    return false;
  }
  virtual bool native_standard_file_dialog() const { return false; }
};

struct ClassicPixelPattern {
  std::vector<uint8_t> record, map, pixels, table;
};

class ClassicQuickDraw {
 public:
  virtual ~ClassicQuickDraw() = default;
  virtual bool set_fullscreen(bool fullscreen) = 0;
  virtual bool alert_sound() { return false; }
  virtual std::array<uint16_t, 2> screen_size() const { return {640, 480}; }
  virtual bool initialize(std::vector<uint8_t>& color_table, std::vector<uint8_t>& pixels) = 0;
  virtual bool color_to_index(const std::array<uint16_t, 3>& color, uint32_t& index) = 0;
  virtual bool index_to_color(uint32_t index, std::array<uint16_t, 3>& color) = 0;
  virtual bool invert_color(std::array<uint16_t, 3>& color) = 0;
  virtual bool real_color(const std::array<uint16_t, 3>& color, bool& real) = 0;
  virtual bool set_entries(int16_t start, std::span<const uint8_t> entries,
                           std::vector<uint8_t>& color_table) = 0;
  virtual bool protect_entry(int16_t, bool, std::vector<uint8_t>&) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw ProtectEntry is unavailable\n");
    return false;
  }
  virtual bool reserve_entry(int16_t, bool, std::vector<uint8_t>&) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw ReserveEntry is unavailable\n");
    return false;
  }
  virtual bool color_table_seed(uint32_t& seed) = 0;
  virtual bool quickdraw_error(int16_t& error) = 0;
  virtual bool rebuild_device_inverse_table(std::span<const uint8_t> color_table) = 0;
  virtual bool make_inverse_table(std::span<const uint8_t> color_table, int16_t resolution,
                                  std::vector<uint8_t>& inverse) = 0;
  virtual bool set_pixel(int16_t x, int16_t y, const std::array<uint16_t, 3>& color,
                         uint8_t& index) = 0;
  virtual bool get_pixel(int16_t x, int16_t y, uint8_t index,
                         std::array<uint16_t, 3>& color) = 0;
  virtual bool highlight_color(std::array<uint16_t, 3>& color) = 0;
  virtual bool system_color_table(int16_t id, std::vector<uint8_t>& table, bool& found) = 0;
  virtual bool system_resource(uint32_t, int16_t, std::vector<uint8_t>& bytes, bool& found) {
    bytes.clear();
    found = false;
    return true;
  }
  virtual bool system_cursor(int16_t id, std::array<uint8_t, 68>& cursor, bool& found) = 0;
  virtual bool system_color_cursor(int16_t id, std::vector<uint8_t>& cursor, bool& found) = 0;
  virtual bool cursor_visible(bool visible) = 0;
  virtual bool set_cursor(std::span<const uint8_t>) {
    std::fprintf(stderr, "cocaine: Classic viewer cursor shapes are unavailable\n");
    return false;
  }
  virtual bool set_color_cursor(std::span<const uint8_t>, int16_t, int16_t) {
    std::fprintf(stderr, "cocaine: Classic viewer color cursors are unavailable\n");
    return false;
  }
  virtual bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event,
                           bool& found) = 0;
  virtual bool key_state(std::array<uint8_t, 16>& keys, bool& available) = 0;
  virtual bool select_surface(uint16_t width, uint16_t height, uint16_t row_bytes,
                              std::span<const uint8_t> color_table, bool screen) = 0;
  virtual bool select_monochrome_surface(uint16_t, uint16_t, uint16_t) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw packed monochrome surfaces are unavailable\n");
    return false;
  }
  virtual bool set_origin(int16_t h, int16_t v) = 0;
  virtual bool open_region() = 0;
  virtual bool close_region(std::vector<uint8_t>& region) = 0;
  virtual bool region_recording() const { return false; }
  virtual bool present(std::span<const uint8_t> screen, std::span<const uint8_t> color_table,
                       bool force = false) = 0;
  virtual bool draw_line(const std::array<int16_t, 2>& from, const std::array<int16_t, 2>& to,
                         const ClassicClip& clip,
                         int16_t pen_width, int16_t pen_height, int16_t pen_mode, bool pen_visible,
                         const std::array<uint16_t, 3>& foreground,
                         const std::array<uint16_t, 3>& background,
                         const std::array<uint8_t, 8>& pen_pattern,
                         const std::array<uint8_t, 8>& background_pattern,
                         std::span<uint8_t> screen) = 0;
  virtual bool draw_shape(ClassicShape shape, ClassicRectOperation operation,
                              const std::array<int16_t, 4>& rect,
                              const std::array<int16_t, 2>& parameters,
                              const ClassicClip& clip,
                              int16_t pen_width, int16_t pen_height, int16_t pen_mode,
                              bool pen_visible,
                              const std::array<uint16_t, 3>& foreground,
                              const std::array<uint16_t, 3>& background,
                              const std::array<uint8_t, 8>& pen_pattern,
                              const std::array<uint8_t, 8>& background_pattern,
                              const std::array<uint8_t, 8>& pattern,
                              std::span<uint8_t> screen) = 0;
  virtual bool paint_region(const ClassicClip& region, const ClassicClip& clip,
                            int16_t pen_width, int16_t pen_height, int16_t pen_mode,
                            bool pen_visible, const std::array<uint16_t, 3>& foreground,
                            const std::array<uint16_t, 3>& background,
                            const std::array<uint8_t, 8>& pen_pattern,
                            const std::array<uint8_t, 8>& background_pattern,
                            std::span<uint8_t> screen) = 0;
  virtual bool make_pixel_pattern(const std::array<uint16_t, 3>*, ClassicPixelPattern&) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw pixel pattern allocation is unavailable\n");
    return false;
  }
  virtual bool set_pixel_patterns(std::span<const uint8_t> pen,
                                  std::span<const uint8_t> background) {
    if (pen.empty() && background.empty()) return true;
    std::fprintf(stderr, "cocaine: Classic QuickDraw color port patterns are unavailable\n");
    return false;
  }
  virtual bool fill_color_region(const ClassicClip&, const ClassicClip&,
                                 std::span<const uint8_t>, int16_t, int16_t, int16_t, bool,
                                 const std::array<uint16_t, 3>&, const std::array<uint16_t, 3>&,
                                 const std::array<uint8_t, 8>&, const std::array<uint8_t, 8>&,
                                 std::span<uint8_t>) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw color region fills are unavailable\n");
    return false;
  }
  virtual bool copy_bitmap(std::span<const uint8_t> source, uint16_t row_bytes,
                           ClassicBitmapFormat format, uint16_t depth,
                           int16_t mode, std::span<const uint8_t> color_table,
                           const std::array<int16_t, 4>& bounds,
                           const std::array<int16_t, 4>& source_rect,
                           const std::array<int16_t, 4>& destination_rect,
                           const ClassicClip& clip,
                           const std::array<uint16_t, 3>& foreground,
                           const std::array<uint16_t, 3>& background,
                           std::span<uint8_t> screen) = 0;
  virtual bool draw_picture(std::span<const uint8_t> picture,
                            const std::array<int16_t, 4>& rect, const ClassicClip& clip,
                            std::span<uint8_t> screen) = 0;
  virtual bool font_number(std::span<const uint8_t> name, int16_t& number) = 0;
  virtual bool real_font(int16_t font, int16_t size, bool& available) = 0;
  virtual bool font_info(const ClassicTextStyle& style, std::array<int16_t, 4>& info) = 0;
  virtual bool string_width(const ClassicTextStyle& style, std::span<const uint8_t> text,
                            int16_t& width) = 0;
  virtual bool text_width(const ClassicTextStyle&, std::span<const uint8_t>, int16_t&) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw TextWidth is unavailable\n");
    return false;
  }
  virtual bool styled_line_break(const ClassicTextStyle&, std::span<const uint8_t>,
                                 int32_t, int32_t, uint32_t, int32_t&, int32_t&,
                                 int8_t&) { return false; }
  virtual bool draw_justified(const ClassicTextStyle&, std::span<const uint8_t>, int16_t,
                              std::array<int16_t, 2>&, const ClassicClip&,
                              const std::array<uint16_t, 3>&,
                              const std::array<uint16_t, 3>&,
                              std::span<uint8_t>) { return false; }
  virtual bool draw_buffer(const ClassicTextStyle&, std::span<const uint8_t>,
                           std::array<int16_t, 2>&, const ClassicClip&,
                           const std::array<uint16_t, 3>&,
                           const std::array<uint16_t, 3>&,
                           std::span<uint8_t>) { return false; }
  virtual bool draw_string(const ClassicTextStyle& style, std::span<const uint8_t> text,
                           std::array<int16_t, 2>& point, const ClassicClip& clip,
                           const std::array<uint16_t, 3>& foreground,
                           const std::array<uint16_t, 3>& background,
                           std::span<uint8_t> screen) = 0;
  virtual bool draw_styled_text(const ClassicTextStyle&, std::span<const uint8_t>,
                                std::span<const uint8_t>, const std::array<int16_t, 4>&,
                                const std::array<int16_t, 4>&, int16_t, const ClassicClip&,
                                const std::array<uint16_t, 3>&,
                                const std::array<uint16_t, 3>&,
                                std::span<uint8_t>) { return false; }
};

using ClassicSoundBaseOutput =
    std::function<bool(std::span<const uint8_t>, uint32_t, uint8_t)>;

class ClassicSoundPlayback {
 public:
  virtual ~ClassicSoundPlayback() = default;
  virtual bool busy() const = 0;
  virtual void stop() = 0;
  virtual void set_gain(float left, float right) = 0;
  virtual uint32_t current_time() const = 0;
  virtual uint32_t end_time() const = 0;
};

using ClassicSoundManagerOutput = std::function<std::shared_ptr<ClassicSoundPlayback>(
    std::span<const uint8_t>, uint32_t, uint32_t, double, float, float, bool)>;

class ClassicDoubleBufferPlayback {
 public:
  virtual ~ClassicDoubleBufferPlayback() = default;
  virtual bool submit(unsigned index, std::span<const uint8_t> bytes, uint32_t channels,
                      uint32_t bits, bool last) = 0;
  virtual bool start() = 0;
  virtual bool take_completed(unsigned& index, bool& last) = 0;
  virtual bool busy() const = 0;
  virtual void stop() = 0;
  virtual void set_gain(float left, float right) = 0;
};

using ClassicDoubleBufferOutput = std::function<std::shared_ptr<ClassicDoubleBufferPlayback>(
    double, float, float)>;

int run_classic68k(int fork, const std::vector<ClassicResource>& resources,
                   uint64_t max_instructions, bool trace, ClassicQuickDraw* quickdraw = nullptr,
                   ClassicFileSystem* filesystem = nullptr,
                   const ClassicSoundBaseOutput& sound_output = {},
                   ClassicIntegratedPresentation* integrated = nullptr,
                   const ClassicSoundManagerOutput& sound_manager_output = {},
                   const ClassicDoubleBufferOutput& double_buffer_output = {},
                   const classic_sound::InputFactory& sound_input_factory =
                       classic_sound::make_input_capture,
                   const classic_sound::InputDialog& sound_recording_dialog =
                       classic_sound::record_input_dialog);
bool run_classic68k_callback(uint32_t procedure, uint32_t stack_top,
                             std::span<const uint32_t> arguments,
                             const Classic68kMemory& memory, uint32_t& result,
                             std::string& error, uint32_t initial_a0 = 0,
                             uint32_t initial_a4 = 0, uint32_t initial_a5 = 0);
struct Classic68kListDefCall {
  uint16_t message, selected;
  uint32_t rect, cell;
  uint16_t offset, length;
  uint32_t list;
};
bool run_classic68k_listdef(uint32_t procedure, uint32_t stack_top,
                            const Classic68kListDefCall&, const Classic68kMemory&,
                            std::string& error);
bool run_classic68k_wdef_hit(uint32_t procedure, uint32_t stack_top,
                            const Classic68kMemory& memory, uint16_t variant,
                            uint32_t window, uint32_t point, int16_t origin_h,
                            int16_t origin_v, uint32_t& result, std::string& error);
struct Classic68kWDefRegion {
  uint32_t handle, data, capacity;
};
bool run_classic68k_wdef_shape(uint32_t procedure, uint32_t stack_top,
                              const Classic68kMemory& memory, uint16_t variant,
                              uint32_t window, int16_t origin_h, int16_t origin_v,
                              std::span<const Classic68kWDefRegion> regions,
                              std::string& error);
struct Classic68kWDefCanvas {
  int16_t left, top, right, bottom;
  uint32_t stride;
  std::span<uint32_t> pixels;
  uint32_t manager_port;
};
bool run_classic68k_wdef_draw(uint32_t procedure, uint32_t stack_top,
                             const Classic68kMemory& memory, uint16_t variant,
                             uint32_t window, const Classic68kWDefCanvas& canvas,
                             std::string& error);
bool run_classic68k_vbl_tick(const Classic68kMemory& memory, std::string& error);
bool classic68k_execution_active();
uint16_t classic68k_toolbox_trap_opcode(uint32_t number);
