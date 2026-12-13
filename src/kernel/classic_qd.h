#pragma once

#include <chrono>
#include <initializer_list>

#include "kernel/classic68k.h"
#include "kernel/classic_region.h"

class Process;
struct Thread;

class LeopardClassicQuickDraw final : public ClassicQuickDraw {
 public:
  LeopardClassicQuickDraw(Process& process, Thread& thread);
  ~LeopardClassicQuickDraw() override;

  bool alert_sound() override;
  std::array<uint16_t, 2> screen_size() const override { return {screen_width_, screen_height_}; }
  bool initialize(std::vector<uint8_t>& color_table, std::vector<uint8_t>& pixels) override;
  bool color_to_index(const std::array<uint16_t, 3>& color, uint32_t& index) override;
  bool index_to_color(uint32_t index, std::array<uint16_t, 3>& color) override;
  bool invert_color(std::array<uint16_t, 3>& color) override;
  bool real_color(const std::array<uint16_t, 3>& color, bool& real) override;
  bool set_entries(int16_t start, std::span<const uint8_t> entries,
                   std::vector<uint8_t>& color_table) override;
  bool protect_entry(int16_t index, bool protect, std::vector<uint8_t>& color_table) override;
  bool reserve_entry(int16_t index, bool reserve, std::vector<uint8_t>& color_table) override;
  bool color_table_seed(uint32_t& seed) override;
  bool quickdraw_error(int16_t& error) override;
  bool rebuild_device_inverse_table(std::span<const uint8_t> color_table) override;
  bool make_inverse_table(std::span<const uint8_t> color_table, int16_t resolution,
                          std::vector<uint8_t>& inverse) override;
  bool set_pixel(int16_t x, int16_t y, const std::array<uint16_t, 3>& color,
                 uint8_t& index) override;
  bool get_pixel(int16_t x, int16_t y, uint8_t index,
                 std::array<uint16_t, 3>& color) override;
  bool highlight_color(std::array<uint16_t, 3>& color) override;
  bool system_color_table(int16_t id, std::vector<uint8_t>& table, bool& found) override;
  bool system_resource(uint32_t type, int16_t id, std::vector<uint8_t>& bytes,
                       bool& found) override;
  bool system_cursor(int16_t id, std::array<uint8_t, 68>& cursor, bool& found) override;
  bool system_color_cursor(int16_t id, std::vector<uint8_t>& cursor, bool& found) override;
  bool cursor_visible(bool visible) override;
  bool set_cursor(std::span<const uint8_t> cursor) override;
  bool set_color_cursor(std::span<const uint8_t> rgba, int16_t h, int16_t v) override;
  bool set_fullscreen(bool fullscreen) override;
  bool input_event(uint16_t mask, bool consume, ClassicInputEvent& event, bool& found) override;
  bool key_state(std::array<uint8_t, 16>& keys, bool& available) override;
  bool select_surface(uint16_t width, uint16_t height, uint16_t row_bytes,
                      std::span<const uint8_t> color_table, bool screen) override;
  bool select_monochrome_surface(uint16_t width, uint16_t height, uint16_t row_bytes) override;
  bool set_origin(int16_t h, int16_t v) override;
  bool open_region() override;
  bool close_region(std::vector<uint8_t>& region) override;
  bool region_recording() const override { return recording_region_ != 0; }
  bool present(std::span<const uint8_t> screen, std::span<const uint8_t> color_table,
               bool force = false) override;
  bool draw_line(const std::array<int16_t, 2>& from, const std::array<int16_t, 2>& to,
                 const ClassicClip& clip,
                 int16_t pen_width, int16_t pen_height, int16_t pen_mode, bool pen_visible,
                 const std::array<uint16_t, 3>& foreground,
                 const std::array<uint16_t, 3>& background,
                 const std::array<uint8_t, 8>& pen_pattern,
                 const std::array<uint8_t, 8>& background_pattern,
                 std::span<uint8_t> screen) override;
  bool draw_shape(ClassicShape shape, ClassicRectOperation operation,
                      const std::array<int16_t, 4>& rect,
                      const std::array<int16_t, 2>& parameters,
                      const ClassicClip& clip,
                      int16_t pen_width, int16_t pen_height, int16_t pen_mode, bool pen_visible,
                      const std::array<uint16_t, 3>& foreground,
                      const std::array<uint16_t, 3>& background,
                      const std::array<uint8_t, 8>& pen_pattern,
                      const std::array<uint8_t, 8>& background_pattern,
                      const std::array<uint8_t, 8>& pattern,
                      std::span<uint8_t> screen) override;
  bool paint_region(const ClassicClip& region, const ClassicClip& clip,
                    int16_t pen_width, int16_t pen_height, int16_t pen_mode,
                    bool pen_visible, const std::array<uint16_t, 3>& foreground,
                    const std::array<uint16_t, 3>& background,
                    const std::array<uint8_t, 8>& pen_pattern,
                    const std::array<uint8_t, 8>& background_pattern,
                    std::span<uint8_t> screen) override;
  bool make_pixel_pattern(const std::array<uint16_t, 3>* color,
                          ClassicPixelPattern& pattern) override;
  bool set_pixel_patterns(std::span<const uint8_t> pen,
                           std::span<const uint8_t> background) override;
  bool fill_color_region(const ClassicClip& region, const ClassicClip& clip,
                         std::span<const uint8_t> pattern, int16_t pen_width,
                         int16_t pen_height, int16_t pen_mode, bool pen_visible,
                         const std::array<uint16_t, 3>& foreground,
                         const std::array<uint16_t, 3>& background,
                         const std::array<uint8_t, 8>& pen_pattern,
                         const std::array<uint8_t, 8>& background_pattern,
                         std::span<uint8_t> screen) override;
  bool copy_bitmap(std::span<const uint8_t> source, uint16_t row_bytes,
                   ClassicBitmapFormat format, uint16_t depth,
                   int16_t mode, std::span<const uint8_t> color_table,
                   const std::array<int16_t, 4>& bounds,
                   const std::array<int16_t, 4>& source_rect,
                   const std::array<int16_t, 4>& destination_rect,
                   const ClassicClip& clip,
                   const std::array<uint16_t, 3>& foreground,
                   const std::array<uint16_t, 3>& background,
                   std::span<uint8_t> screen) override;
  bool draw_picture(std::span<const uint8_t> picture,
                    const std::array<int16_t, 4>& rect, const ClassicClip& clip,
                    std::span<uint8_t> screen) override;
  bool font_number(std::span<const uint8_t> name, int16_t& number) override;
  bool draw_styled_text(const ClassicTextStyle& style, std::span<const uint8_t> text,
                        std::span<const uint8_t> styles,
                        const std::array<int16_t, 4>& destination,
                        const std::array<int16_t, 4>& view, int16_t alignment,
                        const ClassicClip& clip,
                        const std::array<uint16_t, 3>& foreground,
                        const std::array<uint16_t, 3>& background,
                        std::span<uint8_t> screen) override;
  bool real_font(int16_t font, int16_t size, bool& available) override;
  bool font_info(const ClassicTextStyle& style, std::array<int16_t, 4>& info) override;
  bool string_width(const ClassicTextStyle& style, std::span<const uint8_t> text,
                    int16_t& width) override;
  bool text_width(const ClassicTextStyle& style, std::span<const uint8_t> text,
                  int16_t& width) override;
  bool styled_line_break(const ClassicTextStyle& style, std::span<const uint8_t> text,
                         int32_t start, int32_t end, uint32_t flags, int32_t& width,
                         int32_t& offset, int8_t& result) override;
  bool draw_justified(const ClassicTextStyle& style, std::span<const uint8_t> text,
                      int16_t slop, std::array<int16_t, 2>& point, const ClassicClip& clip,
                      const std::array<uint16_t, 3>& foreground,
                      const std::array<uint16_t, 3>& background,
                      std::span<uint8_t> screen) override;
  bool draw_buffer(const ClassicTextStyle& style, std::span<const uint8_t> text,
                   std::array<int16_t, 2>& point, const ClassicClip& clip,
                   const std::array<uint16_t, 3>& foreground,
                   const std::array<uint16_t, 3>& background,
                   std::span<uint8_t> screen) override;
  bool draw_string(const ClassicTextStyle& style, std::span<const uint8_t> text,
                   std::array<int16_t, 2>& point, const ClassicClip& clip,
                   const std::array<uint16_t, 3>& foreground,
                   const std::array<uint16_t, 3>& background,
                   std::span<uint8_t> screen) override;
  bool finish();

 private:
  bool call(uint32_t function, std::initializer_list<uint32_t> args, uint32_t& result);
  bool select_world();
  bool change_color_entry(const char* routine, int16_t index, bool enabled,
                          std::vector<uint8_t>& color_table);
  bool load_pixel_pattern(std::span<const uint8_t> pattern,
                           const std::array<uint16_t, 3>& foreground,
                           const std::array<uint16_t, 3>& background, uint32_t& handle);
  bool init_presentation();
  bool init_cursor_control();
  bool make_clip(const ClassicClip& clip);
  bool make_region(const ClassicClip& rectangles, uint32_t& region, int16_t offset_h,
                   int16_t offset_v);
  bool install_clip(const ClassicClip& clip);
  bool write_screen(std::span<const uint8_t> screen);
  bool read_screen(std::span<uint8_t> screen);
  bool read_screen_clip(std::span<uint8_t> screen, const ClassicClip& clip);
  bool prepare_draw(int16_t pen_width, int16_t pen_height, int16_t pen_mode, bool pen_visible,
                    const std::array<uint16_t, 3>& foreground,
                    const std::array<uint16_t, 3>& background,
                    const std::array<uint8_t, 8>& pen_pattern,
                    const std::array<uint8_t, 8>& background_pattern, std::span<uint8_t> screen);
  bool finish_draw(bool pen_visible, std::span<uint8_t> screen);
  void record_region_bounds(int16_t top, int16_t left, int16_t bottom, int16_t right);
  bool record_region_rectangle(const std::array<int16_t, 4>& rect);
  bool select_text_style(const ClassicTextStyle& style);
  bool write_text(std::span<const uint8_t> text);
  bool write_raw_text(std::span<const uint8_t> text);
  enum class TextOperation { String, Justified, Buffer };
  bool draw_text(const ClassicTextStyle& style, std::span<const uint8_t> text,
                 std::array<int16_t, 2>& point, const ClassicClip& clip,
                 const std::array<uint16_t, 3>& foreground,
                 const std::array<uint16_t, 3>& background,
                 std::span<uint8_t> screen, TextOperation operation, int16_t slop);

  Process& process_;
  bool select_surface_format(uint16_t width, uint16_t height, uint16_t row_bytes,
                             std::span<const uint8_t> color_table, bool screen, uint16_t depth);
  Thread& thread_;
  uint32_t scratch_ = 0, world_ = 0, pixmap_ = 0, pixels_ = 0, stride_ = 0;
  uint32_t screen_world_ = 0, screen_pixmap_ = 0, screen_pixels_ = 0, screen_stride_ = 0;
  uint32_t screen_device_ = 0;
  uint32_t offscreen_world_ = 0, offscreen_pixmap_ = 0, offscreen_pixels_ = 0, offscreen_stride_ = 0;
  uint16_t offscreen_width_ = 0, offscreen_height_ = 0;
  uint16_t offscreen_depth_ = 8, surface_depth_ = 8;
  uint16_t screen_width_ = 640, screen_height_ = 480;
  uint16_t surface_width_ = 640, surface_height_ = 480, surface_row_bytes_ = 640;
  uint32_t old_world_ = 0, old_device_ = 0;
  uint32_t new_world_ = 0, dispose_world_ = 0, get_world_ = 0, set_world_ = 0;
  uint32_t get_pixmap_ = 0, get_depth_ = 0, lock_pixels_ = 0, unlock_pixels_ = 0;
  uint32_t get_pixels_ = 0, get_stride_ = 0;
  uint32_t color_to_index_ = 0, index_to_color_ = 0;
  uint32_t set_entries_ = 0, qd_error_ = 0, palette_handle_ = 0, palette_entries_ = 0;
  uint32_t set_pixel_ = 0, get_pixel_ = 0;
  uint32_t copy_bits_ = 0, rgb_fore_ = 0, rgb_back_ = 0;
  uint32_t clip_region_ = 0, clip_rect_region_ = 0, saved_clip_ = 0, clip_rect_ = 0;
  uint32_t paint_region_ = 0;
  uint32_t bitmap_storage_ = 0, bitmap_capacity_ = 0, bitmap_pixmap_ = 0;
  uint32_t bitmap_table_ = 0, bitmap_table_handle_ = 0;
  uint32_t text_storage_ = 0, text_capacity_ = 0;
  uint32_t presentation_scratch_ = 0, presentation_pixels_ = 0;
  uint32_t presentation_connection_ = 0, presentation_window_ = 0;
  uint32_t presentation_context_ = 0, presentation_colors_ = 0;
  uint32_t input_scratch_ = 0;
  uint32_t* cursor_control_ = nullptr;
  uint32_t recording_region_ = 0;
  std::vector<uint8_t> presented_screen_, presented_table_, presentation_rgb_;
  std::vector<uint8_t> offscreen_table_;
  std::vector<uint8_t> pen_pixel_pattern_, background_pixel_pattern_;
  std::chrono::steady_clock::time_point last_present_{};
  bool presentation_enabled_ = false;
  bool cursor_inverse_warning_ = false;
  int16_t origin_h_ = 0, origin_v_ = 0;
  bool recording_drew_ = false;
  bool recording_bounds_valid_ = false;
  std::array<int16_t, 4> recording_bounds_{};
  bool recording_rectangles_only_ = true;
  classic_region::Region recording_rectangles_;
  bool locked_ = false, selected_ = false, failed_ = false;
};
