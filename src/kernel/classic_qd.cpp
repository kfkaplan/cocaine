#include "kernel/classic_qd.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>

#include "kernel/classic_region.h"
#include "kernel/classic_cursor.h"
#include "kernel/classic_pixpat.h"
#include "kernel/process.h"

void classic_native_alert_sound();

LeopardClassicQuickDraw::LeopardClassicQuickDraw(Process& process, Thread& thread)
    : process_(process), thread_(thread) {
  u32 width, height;
  guest_display_size(width, height);
  screen_width_ = (uint16_t)width;
  screen_height_ = (uint16_t)height;
  surface_width_ = surface_row_bytes_ = screen_width_;
  surface_height_ = screen_height_;
  const char* present = std::getenv("COCAINE_CLASSIC_PRESENT");
  presentation_enabled_ = present && std::strcmp(present, "1") == 0;
}

bool LeopardClassicQuickDraw::alert_sound() {
  classic_native_alert_sound();
  return true;
}

bool LeopardClassicQuickDraw::call(uint32_t function, std::initializer_list<uint32_t> args,
                                  uint32_t& result) {
  if (failed_ || !function || !process_.call_guest_checked(thread_, function, args, result)) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw PowerPC call failed\n");
    failed_ = true;
    return false;
  }
  return true;
}

bool LeopardClassicQuickDraw::select_world() {
  uint32_t ignored;
  if (!call(set_world_, {world_, screen_device_}, ignored)) return false;
  selected_ = true;
  return true;
}

bool LeopardClassicQuickDraw::select_surface(uint16_t width, uint16_t height,
                                            uint16_t row_bytes,
                                            std::span<const uint8_t> color_table, bool screen) {
  return select_surface_format(width, height, row_bytes, color_table, screen, 8);
}

bool LeopardClassicQuickDraw::select_monochrome_surface(uint16_t width, uint16_t height,
                                                        uint16_t row_bytes) {
  return select_surface_format(width, height, row_bytes, {}, false, 1);
}

bool LeopardClassicQuickDraw::select_surface_format(uint16_t width, uint16_t height,
                                            uint16_t row_bytes,
                                            std::span<const uint8_t> color_table, bool screen,
                                            uint16_t depth) {
  const uint32_t used_bytes = (uint32_t(width) * depth + 7) / 8;
  if (!screen_world_ || !width || !height || row_bytes < used_bytes ||
      (depth == 8 && (color_table.size() < 16 || color_table.size() > 8 + 256 * 8 ||
      color_table.size() != 8 + 8 * (((uint32_t)color_table[6] << 8 | color_table[7]) + 1) ||
      (screen && (width != screen_width_ || height != screen_height_))))) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw surface\n");
    return false;
  }
  const uint32_t target = screen ? screen_world_ : offscreen_world_;
  if (target && world_ == target &&
      (screen || (width == offscreen_width_ && height == offscreen_height_ && depth == offscreen_depth_ &&
                  std::equal(color_table.begin(), color_table.end(), offscreen_table_.begin(),
                             offscreen_table_.end())))) {
    surface_width_ = width; surface_height_ = height; surface_row_bytes_ = row_bytes; surface_depth_ = depth;
    return true;
  }
  if (recording_region_) {
    std::fprintf(stderr, "cocaine: changing QuickDraw surfaces during region recording is unsupported\n");
    return false;
  }
  uint32_t ignored;
  GuestMemory& mem = process_.memory();
  if (!screen && (!offscreen_world_ || width != offscreen_width_ || height != offscreen_height_ ||
                  depth != offscreen_depth_)) {
    if (offscreen_world_) {
      if (!call(set_world_, {screen_world_, 0}, ignored) ||
          !call(unlock_pixels_, {offscreen_pixmap_}, ignored) ||
          !call(dispose_world_, {offscreen_world_}, ignored)) return false;
      offscreen_world_ = offscreen_pixmap_ = offscreen_pixels_ = offscreen_stride_ = 0;
    }
    mem.w32(scratch_, 0);
    mem.w16(scratch_ + 4, 0); mem.w16(scratch_ + 6, 0);
    mem.w16(scratch_ + 8, height); mem.w16(scratch_ + 10, width);
    if (!call(new_world_, {scratch_, depth, scratch_ + 4, depth == 8 ? palette_handle_ : 0, 0, 0}, ignored))
      return false;
    offscreen_world_ = mem.r32(scratch_);
    if ((int16_t)ignored != 0 || !offscreen_world_ ||
        !call(get_pixmap_, {offscreen_world_}, offscreen_pixmap_) || !offscreen_pixmap_ ||
        !call(lock_pixels_, {offscreen_pixmap_}, ignored) || !ignored ||
        !call(get_pixels_, {offscreen_pixmap_}, offscreen_pixels_) ||
        !call(get_stride_, {offscreen_pixmap_}, offscreen_stride_) ||
        offscreen_stride_ < used_bytes || offscreen_stride_ > 0x3fff ||
        !mem.range_ok(offscreen_pixels_, (uint64_t)offscreen_stride_ * height,
                      GuestMemory::kRead | GuestMemory::kWrite)) {
      std::fprintf(stderr, "cocaine: cannot create Leopard QuickDraw offscreen surface\n");
      return false;
    }
    offscreen_width_ = width; offscreen_height_ = height;
    offscreen_depth_ = depth;
    offscreen_table_.clear();
  }
  world_ = screen ? screen_world_ : offscreen_world_;
  pixmap_ = screen ? screen_pixmap_ : offscreen_pixmap_;
  pixels_ = screen ? screen_pixels_ : offscreen_pixels_;
  stride_ = screen ? screen_stride_ : offscreen_stride_;
  surface_width_ = width; surface_height_ = height; surface_row_bytes_ = row_bytes; surface_depth_ = depth;
  if (!select_world()) return false;
  if (!screen && depth == 8) {
    const uint32_t table_handle = mem.r32(mem.r32(pixmap_) + 42);
    if (!mem.range_ok(table_handle, 4, GuestMemory::kRead) ||
        !mem.range_ok(palette_handle_, 4, GuestMemory::kRead)) {
      std::fprintf(stderr, "cocaine: invalid Leopard offscreen color table\n");
      return false;
    }
    uint32_t size;
    if (!call(process_.guest_symbol("GetHandleSize"), {table_handle}, size)) return false;
    if (size < color_table.size()) {
      if (!call(process_.guest_symbol("SetHandleSize"),
                {table_handle, (uint32_t)color_table.size()}, ignored) ||
          !call(process_.guest_symbol("MemError"), {}, ignored)) return false;
      if ((int16_t)ignored != 0) {
        std::fprintf(stderr, "cocaine: cannot grow Leopard offscreen color table: %d\n",
                     (int)(int16_t)ignored);
        return false;
      }
    }
    const uint32_t table = mem.r32(table_handle);
    if (!mem.copy_out(table, color_table.data(), color_table.size()) ||
        !call(process_.guest_symbol("CTabChanged"), {table_handle}, ignored)) {
      std::fprintf(stderr, "cocaine: cannot synchronize Leopard offscreen color table\n");
      return false;
    }
    offscreen_table_.assign(color_table.begin(), color_table.end());
  }
  if (!call(process_.guest_symbol("SetOrigin"), {0, 0}, ignored)) return false;
  origin_h_ = origin_v_ = 0;
  return true;
}

bool LeopardClassicQuickDraw::set_origin(int16_t h, int16_t v) {
  if (!world_) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw world is not initialized\n");
    return false;
  }
  if (origin_h_ == h && origin_v_ == v) return true;
  const uint32_t set = process_.guest_symbol("SetOrigin");
  if (!set) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw SetOrigin is unavailable\n");
    return false;
  }
  uint32_t ignored;
  if (!call(set, {(uint16_t)h, (uint16_t)v}, ignored)) return false;
  origin_h_ = h;
  origin_v_ = v;
  return true;
}

bool LeopardClassicQuickDraw::open_region() {
  if (!world_ || recording_region_) {
    std::fprintf(stderr, "cocaine: cannot open a nested or uninitialized QuickDraw region\n");
    return false;
  }
  const uint32_t new_region = process_.guest_symbol("NewRgn");
  const uint32_t open = process_.guest_symbol("OpenRgn");
  if (!new_region || !open || !call(new_region, {}, recording_region_) || !recording_region_) {
    std::fprintf(stderr, "cocaine: cannot allocate a Leopard QuickDraw recording region\n");
    recording_region_ = 0;
    return false;
  }
  uint32_t ignored;
  if (!call(open, {}, ignored)) {
    const uint32_t dispose = process_.guest_symbol("DisposeRgn");
    if (dispose) call(dispose, {recording_region_}, ignored);
    recording_region_ = 0;
    return false;
  }
  recording_drew_ = false;
  recording_bounds_valid_ = false;
  recording_rectangles_only_ = true;
  recording_rectangles_ = {};
  return true;
}

bool LeopardClassicQuickDraw::close_region(std::vector<uint8_t>& region) {
  if (!recording_region_) {
    std::fprintf(stderr, "cocaine: QuickDraw CloseRgn without OpenRgn\n");
    return false;
  }
  const uint32_t close = process_.guest_symbol("CloseRgn");
  const uint32_t dispose = process_.guest_symbol("DisposeRgn");
  uint32_t ignored;
  if (!close || !dispose || !call(close, {recording_region_}, ignored)) return false;

  GuestMemory& mem = process_.memory();
  bool copied = false;
  uint32_t address = 0;
  uint16_t size = 0;
  if (mem.range_ok(recording_region_, 4, GuestMemory::kRead)) {
    address = mem.r32(recording_region_);
    if (mem.range_ok(address, 2, GuestMemory::kRead)) {
      size = mem.r16(address);
      if (size == 2) {
        if (recording_drew_ && recording_bounds_valid_) {
          const std::array<classic_region::Band, 1> bands = {
            classic_region::Band{recording_bounds_[0], recording_bounds_[2],
                                 {{recording_bounds_[1], recording_bounds_[3]}}}};
          classic_region::Region bounds;
          std::string error;
          copied = recording_rectangles_only_
              ? classic_region::encode(recording_rectangles_, region, &error)
              : classic_region::make_region(bands, bounds, &error) &&
                classic_region::encode(bounds, region, &error);
          if (copied)
            std::fprintf(stderr, "cocaine: Leopard QuickDraw returned an empty recording; "
                                 "using recorded %s\n",
                         recording_rectangles_only_ ? "rectangle outlines" : "draw bounds");
          else if (!error.empty())
            std::fprintf(stderr, "cocaine: cannot encode recorded QuickDraw region: %s\n",
                         error.c_str());
        } else {
          region = {0, 10, 0, 0, 0, 0, 0, 0, 0, 0};
          copied = true;
        }
      } else if (size >= 10 && mem.range_ok(address, size, GuestMemory::kRead)) {
        region.resize(size);
        copied = mem.copy_in(region.data(), address, size);
      }
    }
  }
  const bool disposed = call(dispose, {recording_region_}, ignored);
  recording_region_ = 0;
  recording_drew_ = false;
  recording_bounds_valid_ = false;
  if (!copied || !disposed) {
    std::fprintf(stderr, "cocaine: cannot read or dispose Leopard QuickDraw region "
                         "(address=0x%08x size=%u copied=%u disposed=%u)\n",
                 address, size, copied, disposed);
    return false;
  }
  return true;
}

void LeopardClassicQuickDraw::record_region_bounds(int16_t top, int16_t left,
                                                   int16_t bottom, int16_t right) {
  if (!recording_region_ || top >= bottom || left >= right) return;
  recording_rectangles_only_ = false;
  if (!recording_bounds_valid_) {
    recording_bounds_ = {top, left, bottom, right};
    recording_bounds_valid_ = true;
    return;
  }
  recording_bounds_[0] = std::min(recording_bounds_[0], top);
  recording_bounds_[1] = std::min(recording_bounds_[1], left);
  recording_bounds_[2] = std::max(recording_bounds_[2], bottom);
  recording_bounds_[3] = std::max(recording_bounds_[3], right);
}

bool LeopardClassicQuickDraw::record_region_rectangle(const std::array<int16_t, 4>& rect) {
  if (!recording_region_ || rect[0] >= rect[2] || rect[1] >= rect[3]) return true;
  const std::array<classic_region::Band, 1> bands = {
    classic_region::Band{rect[0], rect[2], {{rect[1], rect[3]}}}};
  classic_region::Region rectangle, result;
  std::string error;
  if (!classic_region::make_region(bands, rectangle, &error) ||
      !classic_region::exclusive_or(recording_rectangles_, rectangle, result, &error)) {
    std::fprintf(stderr, "cocaine: cannot record QuickDraw rectangle outline: %s\n", error.c_str());
    return false;
  }
  recording_rectangles_ = std::move(result);
  const bool rectangles_only = recording_rectangles_only_;
  record_region_bounds(rect[0], rect[1], rect[2], rect[3]);
  recording_rectangles_only_ = rectangles_only;
  return true;
}

bool LeopardClassicQuickDraw::init_presentation() {
  for (const char* name : {"CGSMainConnectionID", "CGSNewRegionWithRect", "CGSNewWindow",
                           "CGSReleaseRegion", "CGSOrderWindow", "CGSReleaseWindow",
                           "CGWindowContextCreate", "CGColorSpaceCreateDeviceRGB",
                           "CGDataProviderCreateWithData", "CGImageCreate", "CGContextDrawImage",
                           "CGContextFlush", "CGImageRelease", "CGDataProviderRelease",
                           "CGColorSpaceRelease", "CGContextRelease"}) {
    if (!process_.guest_symbol(name)) {
      std::fprintf(stderr, "cocaine: Classic screen presentation requires Leopard %s\n", name);
      return false;
    }
  }
  presentation_scratch_ = process_.guest_scratch(24);
  presentation_pixels_ = process_.guest_scratch(screen_width_ * screen_height_ * 4);
  if (!presentation_scratch_ || !presentation_pixels_) {
    std::fprintf(stderr, "cocaine: cannot allocate Classic presentation buffers\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  mem.w32(presentation_scratch_, 0);
  mem.w32(presentation_scratch_ + 4, 0);
  mem.w32(presentation_scratch_ + 8, std::bit_cast<uint32_t>((float)screen_width_));
  mem.w32(presentation_scratch_ + 12, std::bit_cast<uint32_t>((float)screen_height_));
  mem.w32(presentation_scratch_ + 16, 0);
  mem.w32(presentation_scratch_ + 20, 0);
  uint32_t result;
  if (!call(process_.guest_symbol("CGSMainConnectionID"), {}, presentation_connection_) ||
      !presentation_connection_ ||
      !call(process_.guest_symbol("CGSNewRegionWithRect"),
            {presentation_scratch_, presentation_scratch_ + 16}, result) || result != 0) {
    std::fprintf(stderr, "cocaine: cannot create Classic display region\n");
    return false;
  }
  const uint32_t region = mem.r32(presentation_scratch_ + 16);
  if (!region) {
    std::fprintf(stderr, "cocaine: Leopard returned an invalid Classic display region\n");
    return false;
  }
  if (!process_.call_guest_args_checked(thread_, process_.guest_symbol("CGSNewWindow"),
                                        {{presentation_connection_}, {2}, {0, true}, {0, true},
                                         {region}, {presentation_scratch_ + 20}}, result)) {
    failed_ = true;
    std::fprintf(stderr, "cocaine: cannot create Classic display window\n");
    return false;
  }
  const uint32_t window_error = result;
  presentation_window_ = mem.r32(presentation_scratch_ + 20);
  if (!call(process_.guest_symbol("CGSReleaseRegion"), {region}, result) ||
      window_error || result) {
    std::fprintf(stderr, "cocaine: cannot create Classic display window or release its region\n");
    return false;
  }
  if (!presentation_window_ ||
      !call(process_.guest_symbol("CGSOrderWindow"),
            {presentation_connection_, presentation_window_, 1, 0}, result) || result != 0 ||
      !call(process_.guest_symbol("CGWindowContextCreate"),
            {presentation_connection_, presentation_window_, 0}, presentation_context_) ||
      !presentation_context_ ||
      !call(process_.guest_symbol("CGColorSpaceCreateDeviceRGB"), {}, presentation_colors_) ||
      !presentation_colors_) {
    std::fprintf(stderr, "cocaine: cannot initialize Classic display window\n");
    return false;
  }
  std::fprintf(stderr, "cocaine: Classic display presentation and input are experimental\n");
  return true;
}

bool LeopardClassicQuickDraw::present(std::span<const uint8_t> screen,
                                      std::span<const uint8_t> color_table, bool force) {
  if (!presentation_enabled_) return true;
  if (screen.size() != (size_t)screen_width_ * screen_height_ || color_table.size() != 8 + 256 * 8) {
    std::fprintf(stderr, "cocaine: invalid Classic display data\n");
    return false;
  }
  const auto now = std::chrono::steady_clock::now();
  if (!force && last_present_.time_since_epoch().count() &&
      now - last_present_ < std::chrono::milliseconds(50)) return true;
  last_present_ = now;
  if (presented_screen_.size() == screen.size() &&
      std::equal(screen.begin(), screen.end(), presented_screen_.begin()) &&
      std::equal(color_table.begin(), color_table.end(), presented_table_.begin())) return true;
  if (!presentation_window_ && !init_presentation()) return false;
  presentation_rgb_.resize(screen.size() * 4);
  for (size_t i = 0; i < screen.size(); ++i) {
    const size_t color = 8 + (size_t)screen[i] * 8;
    presentation_rgb_[4 * i] = 0;
    presentation_rgb_[4 * i + 1] = color_table[color + 2];
    presentation_rgb_[4 * i + 2] = color_table[color + 4];
    presentation_rgb_[4 * i + 3] = color_table[color + 6];
  }
  GuestMemory& mem = process_.memory();
  if (!mem.copy_out(presentation_pixels_, presentation_rgb_.data(), presentation_rgb_.size())) {
    std::fprintf(stderr, "cocaine: cannot copy Classic display pixels\n");
    return false;
  }
  uint32_t provider, image, ignored;
  if (!call(process_.guest_symbol("CGDataProviderCreateWithData"),
            {0, presentation_pixels_, (uint32_t)presentation_rgb_.size(), 0}, provider) || !provider) {
    std::fprintf(stderr, "cocaine: cannot create Classic display provider\n");
    return false;
  }
  if (!call(process_.guest_symbol("CGImageCreate"),
            {screen_width_, screen_height_, 8, 32, (u32)screen_width_ * 4,
             presentation_colors_, 0x4006, provider, 0, 0, 0}, image))
    return false;
  if (!image) {
    std::fprintf(stderr, "cocaine: cannot create Classic display image\n");
    if (!call(process_.guest_symbol("CGDataProviderRelease"), {provider}, ignored)) return false;
    return false;
  }
  if (!call(process_.guest_symbol("CGContextDrawImage"),
            {presentation_context_, 0, 0, std::bit_cast<uint32_t>((float)screen_width_),
             std::bit_cast<uint32_t>((float)screen_height_), image}, ignored) ||
      !call(process_.guest_symbol("CGContextFlush"), {presentation_context_}, ignored) ||
      !call(process_.guest_symbol("CGImageRelease"), {image}, ignored) ||
      !call(process_.guest_symbol("CGDataProviderRelease"), {provider}, ignored)) return false;
  presented_screen_.assign(screen.begin(), screen.end());
  presented_table_.assign(color_table.begin(), color_table.end());
  return true;
}

bool LeopardClassicQuickDraw::initialize(std::vector<uint8_t>& color_table,
                                         std::vector<uint8_t>& pixels) {
  if (world_) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw initialized twice\n");
    return false;
  }
  new_world_ = process_.guest_symbol("NewGWorld");
  dispose_world_ = process_.guest_symbol("DisposeGWorld");
  get_world_ = process_.guest_symbol("GetGWorld");
  set_world_ = process_.guest_symbol("SetGWorld");
  get_pixmap_ = process_.guest_symbol("GetGWorldPixMap");
  get_depth_ = process_.guest_symbol("GetPixDepth");
  lock_pixels_ = process_.guest_symbol("LockPixels");
  unlock_pixels_ = process_.guest_symbol("UnlockPixels");
  get_pixels_ = process_.guest_symbol("GetPixBaseAddr");
  get_stride_ = process_.guest_symbol("GetPixRowBytes");
  color_to_index_ = process_.guest_symbol("Color2Index");
  index_to_color_ = process_.guest_symbol("Index2Color");
  set_entries_ = process_.guest_symbol("SetEntries");
  qd_error_ = process_.guest_symbol("QDError");
  set_pixel_ = process_.guest_symbol("SetCPixel");
  get_pixel_ = process_.guest_symbol("GetCPixel");
  copy_bits_ = process_.guest_symbol("CopyBits");
  rgb_fore_ = process_.guest_symbol("RGBForeColor");
  rgb_back_ = process_.guest_symbol("RGBBackColor");
  if (!new_world_ || !dispose_world_ || !get_world_ || !set_world_ || !get_pixmap_ ||
      !get_depth_ || !lock_pixels_ || !unlock_pixels_ || !get_pixels_ || !get_stride_ ||
      !color_to_index_ || !index_to_color_ || !set_entries_ || !qd_error_ || !set_pixel_ || !get_pixel_ ||
      !copy_bits_ || !rgb_fore_ || !rgb_back_ || !(scratch_ = process_.guest_scratch(64))) {
    std::fprintf(stderr, "cocaine: Leopard Color QuickDraw bridge functions are unavailable\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  mem.w32(scratch_, 0);
  mem.w16(scratch_ + 4, 0); mem.w16(scratch_ + 6, 0);
  mem.w16(scratch_ + 8, screen_height_); mem.w16(scratch_ + 10, screen_width_);
  uint32_t result;
  if (!call(get_world_, {scratch_ + 16, scratch_ + 20}, result)) return false;
  old_world_ = mem.r32(scratch_ + 16);
  old_device_ = mem.r32(scratch_ + 20);
  if (!call(new_world_, {scratch_, 8, scratch_ + 4, 0, 0, 0}, result)) return false;
  world_ = mem.r32(scratch_);
  if ((int16_t)result != 0 || !world_) {
    std::fprintf(stderr, "cocaine: Leopard NewGWorld(8) failed: %d\n", (int)(int16_t)result);
    return false;
  }
  if (!call(get_pixmap_, {world_}, pixmap_) || !pixmap_ ||
      !call(get_depth_, {pixmap_}, result) || result != 8) {
    std::fprintf(stderr, "cocaine: invalid Leopard 8-bit QuickDraw pixel map\n");
    return false;
  }
  if (!mem.range_ok(pixmap_, 4, GuestMemory::kRead)) {
    std::fprintf(stderr, "cocaine: invalid Leopard QuickDraw PixMap handle\n");
    return false;
  }
  const uint32_t pixmap_data = mem.r32(pixmap_);
  if (!mem.range_ok(pixmap_data, 50, GuestMemory::kRead)) {
    std::fprintf(stderr, "cocaine: invalid Leopard QuickDraw PixMap\n");
    return false;
  }
  const uint32_t table_handle = mem.r32(pixmap_data + 42);
  if (!mem.range_ok(table_handle, 4, GuestMemory::kRead)) {
    std::fprintf(stderr, "cocaine: invalid Leopard QuickDraw color table handle\n");
    return false;
  }
  const uint32_t table = mem.r32(table_handle);
  palette_handle_ = table_handle;
  constexpr uint32_t table_size = 8 + 256 * 8;
  if (!mem.range_ok(table, table_size, GuestMemory::kRead) || mem.r16(table + 6) != 255) {
    std::fprintf(stderr, "cocaine: invalid Leopard 8-bit color table\n");
    return false;
  }
  color_table.resize(table_size);
  if (!mem.copy_in(color_table.data(), table, table_size)) {
    std::fprintf(stderr, "cocaine: cannot read Leopard QuickDraw color table\n");
    return false;
  }
  if (!call(lock_pixels_, {pixmap_}, result) || !result) {
    std::fprintf(stderr, "cocaine: cannot lock Leopard QuickDraw pixels\n");
    return false;
  }
  locked_ = true;
  if (!call(get_pixels_, {pixmap_}, pixels_) || !call(get_stride_, {pixmap_}, stride_) ||
      !pixels_ || stride_ < screen_width_ || stride_ > 0x3fff ||
      !mem.range_ok(pixels_, (uint64_t)stride_ * screen_height_, GuestMemory::kRead | GuestMemory::kWrite)) {
    std::fprintf(stderr, "cocaine: invalid Leopard QuickDraw pixel storage\n");
    return false;
  }
  pixels.resize((size_t)screen_width_ * screen_height_);
  for (uint32_t y = 0; y < screen_height_; ++y) {
    if (!mem.copy_in(pixels.data() + y * screen_width_, pixels_ + y * stride_, screen_width_)) {
      std::fprintf(stderr, "cocaine: cannot read Leopard QuickDraw pixels\n");
      return false;
    }
  }
  screen_world_ = world_; screen_pixmap_ = pixmap_;
  screen_pixels_ = pixels_; screen_stride_ = stride_;
  if (!select_world() || !call(get_world_, {scratch_ + 16, scratch_ + 20}, result)) return false;
  screen_device_ = mem.r32(scratch_ + 20);
  if (!screen_device_ || !mem.range_ok(screen_device_, 4, GuestMemory::kRead) ||
      !mem.range_ok(mem.r32(screen_device_), 6, GuestMemory::kRead) ||
      mem.r16(mem.r32(screen_device_) + 4) != 0) {
    std::fprintf(stderr, "cocaine: invalid Leopard indexed QuickDraw device\n");
    return false;
  }
  return true;
}

bool LeopardClassicQuickDraw::color_to_index(const std::array<uint16_t, 3>& color,
                                             uint32_t& index) {
  if (!world_) return false;
  GuestMemory& mem = process_.memory();
  for (size_t i = 0; i < color.size(); ++i) mem.w16(scratch_ + 24 + 2 * (uint32_t)i, color[i]);
  return call(color_to_index_, {scratch_ + 24}, index);
}

bool LeopardClassicQuickDraw::index_to_color(uint32_t index, std::array<uint16_t, 3>& color) {
  if (!world_ || index > 255) return false;
  uint32_t result;
  if (!call(index_to_color_, {index, scratch_ + 24}, result)) return false;
  GuestMemory& mem = process_.memory();
  for (size_t i = 0; i < color.size(); ++i) color[i] = mem.r16(scratch_ + 24 + 2 * (uint32_t)i);
  return true;
}

bool LeopardClassicQuickDraw::invert_color(std::array<uint16_t, 3>& color) {
  GuestMemory& mem = process_.memory();
  for (uint32_t i = 0; i < color.size(); ++i) mem.w16(scratch_ + 24 + 2 * i, color[i]);
  uint32_t result;
  if (!call(process_.guest_symbol("InvertColor"), {scratch_ + 24}, result)) return false;
  for (uint32_t i = 0; i < color.size(); ++i) color[i] = mem.r16(scratch_ + 24 + 2 * i);
  return true;
}

bool LeopardClassicQuickDraw::real_color(const std::array<uint16_t, 3>& color, bool& real) {
  GuestMemory& mem = process_.memory();
  for (uint32_t i = 0; i < color.size(); ++i) mem.w16(scratch_ + 24 + 2 * i, color[i]);
  uint32_t result;
  if (!call(process_.guest_symbol("RealColor"), {scratch_ + 24}, result)) return false;
  real = (result & 0xff) != 0;
  return true;
}

bool LeopardClassicQuickDraw::system_color_table(int16_t id, std::vector<uint8_t>& table,
                                                 bool& found) {
  table.clear();
  found = false;
  const uint32_t get_table = process_.guest_symbol("GetCTable");
  const uint32_t get_size = process_.guest_symbol("GetHandleSize");
  const uint32_t dispose_table = process_.guest_symbol("DisposeCTable");
  if (!get_table || !get_size || !dispose_table) {
    std::fprintf(stderr, "cocaine: Leopard system color-table functions are unavailable\n");
    return false;
  }
  uint32_t handle;
  if (!call(get_table, {(uint32_t)(int32_t)id}, handle)) return false;
  if (!handle) {
    std::fprintf(stderr, "cocaine: Leopard color table ID %d is unavailable\n", (int)id);
    return true;
  }
  GuestMemory& mem = process_.memory();
  uint32_t size;
  if (!mem.range_ok(handle, 4, GuestMemory::kRead) ||
      !call(get_size, {handle}, size)) {
    std::fprintf(stderr, "cocaine: invalid Leopard color-table handle\n");
    return false;
  }
  const uint32_t data = mem.r32(handle);
  bool valid = size >= 8 && size <= 0x10000 &&
      mem.range_ok(data, size, GuestMemory::kRead);
  if (valid) {
    const int16_t last = (int16_t)mem.r16(data + 6);
    valid = last >= -1 && last <= 255 && size >= 8 + (uint32_t)(last + 1) * 8;
  }
  if (valid) {
    table.resize(size);
    valid = mem.copy_in(table.data(), data, table.size());
  }
  if (!valid)
    std::fprintf(stderr, "cocaine: invalid Leopard color-table data id=%d handle=0x%08x "
                         "size=%u data=0x%08x last=%d\n",
                 (int)id, handle, size, data,
                 mem.range_ok(data, 8, GuestMemory::kRead) ? (int)(int16_t)mem.r16(data + 6) : -2);
  uint32_t ignored;
  if (!call(dispose_table, {handle}, ignored)) return false;
  found = valid;
  return valid;
}

bool LeopardClassicQuickDraw::system_resource(uint32_t type, int16_t id,
                                              std::vector<uint8_t>& bytes, bool& found) {
  bytes.clear();
  found = false;
  const uint32_t get = process_.guest_symbol("GetResource");
  const uint32_t load = process_.guest_symbol("LoadResource");
  const uint32_t error = process_.guest_symbol("ResError");
  const uint32_t size_function = process_.guest_symbol("GetHandleSize");
  const uint32_t release = process_.guest_symbol("ReleaseResource");
  if (!get || !load || !error || !size_function || !release) {
    std::fprintf(stderr, "cocaine: Leopard system resource functions are unavailable\n");
    return false;
  }
  uint32_t handle, status;
  if (!call(get, {type, (uint32_t)(int32_t)id}, handle) ||
      !call(error, {}, status)) return false;
  if (!handle) {
    if ((int16_t)status == -192) return true;
    std::fprintf(stderr, "cocaine: Leopard GetResource 0x%08x ID %d returned nil "
                         "with unexpected ResError %d\n", type, (int)id, (int)(int16_t)status);
    return false;
  }
  const bool copied = [&]() {
    uint32_t ignored, size;
    if (!call(load, {handle}, ignored) || !call(error, {}, status) ||
        (int16_t)status || !call(size_function, {handle}, size)) return false;
    GuestMemory& mem = process_.memory();
    if (size > 16 * 1024 * 1024 || !mem.range_ok(handle, 4, GuestMemory::kRead)) return false;
    const uint32_t data = mem.r32(handle);
    if (size && !mem.range_ok(data, size, GuestMemory::kRead)) return false;
    bytes.resize(size);
    return !size || mem.copy_in(bytes.data(), data, size);
  }();
  uint32_t ignored;
  const bool released = call(release, {handle}, ignored);
  if (!copied || !released) {
    bytes.clear();
    std::fprintf(stderr, "cocaine: cannot copy Leopard system resource 0x%08x ID %d\n",
                 type, (int)id);
    return false;
  }
  found = true;
  return true;
}

bool LeopardClassicQuickDraw::system_cursor(int16_t id, std::array<uint8_t, 68>& cursor, bool& found) {
  const uint32_t get_cursor = process_.guest_symbol("GetCursor");
  const uint32_t get_size = process_.guest_symbol("GetHandleSize");
  if (!get_cursor || !get_size) {
    std::fprintf(stderr, "cocaine: Leopard system cursor functions are unavailable\n");
    return false;
  }
  uint32_t handle;
  if (!call(get_cursor, {(uint32_t)(int32_t)id}, handle)) return false;
  found = handle != 0;
  if (!found) return true;
  GuestMemory& mem = process_.memory();
  uint32_t size;
  if (!mem.range_ok(handle, 4, GuestMemory::kRead) ||
      !call(get_size, {handle}, size) || size != cursor.size()) {
    std::fprintf(stderr, "cocaine: invalid Leopard system cursor handle\n");
    return false;
  }
  const uint32_t data = mem.r32(handle);
  if (!mem.range_ok(data, cursor.size(), GuestMemory::kRead) ||
      !mem.copy_in(cursor.data(), data, cursor.size())) {
    std::fprintf(stderr, "cocaine: invalid Leopard system cursor data\n");
    return false;
  }
  return true;
}

bool LeopardClassicQuickDraw::system_color_cursor(int16_t id, std::vector<uint8_t>& cursor,
                                                  bool& found) {
  const uint32_t get_cursor = process_.guest_symbol("GetCCursor");
  const uint32_t dispose_cursor = process_.guest_symbol("DisposeCCursor");
  const uint32_t get_size = process_.guest_symbol("GetHandleSize");
  if (!get_cursor || !dispose_cursor || !get_size) {
    std::fprintf(stderr, "cocaine: Leopard system color cursor functions are unavailable\n");
    return false;
  }
  uint32_t handle, ignored;
  if (!call(get_cursor, {(uint32_t)(int32_t)id}, handle)) return false;
  found = handle != 0;
  if (!found) return true;
  GuestMemory& mem = process_.memory();
  auto copy_handle = [&](uint32_t h, std::vector<uint8_t>& bytes, uint32_t minimum) {
    uint32_t size;
    if (!mem.range_ok(h, 4, GuestMemory::kRead) || !call(get_size, {h}, size) ||
        size < minimum || size > 65536) return false;
    const uint32_t address = mem.r32(h);
    if (!mem.range_ok(address, size, GuestMemory::kRead)) return false;
    bytes.resize(size);
    return mem.copy_in(bytes.data(), address, size);
  };
  std::vector<uint8_t> parent, map, pixels, table;
  auto read32 = [](const std::vector<uint8_t>& b, size_t p) {
    return uint32_t(b[p]) << 24 | uint32_t(b[p + 1]) << 16 |
           uint32_t(b[p + 2]) << 8 | b[p + 3];
  };
  bool valid = copy_handle(handle, parent, 96) &&
               copy_handle(read32(parent, 2), map, 50) &&
               copy_handle(read32(parent, 6), pixels, 1) &&
               copy_handle(read32(map, 42), table, 8);
  if (valid) {
    parent.resize(96);
    map.resize(50);
    auto write32 = [](std::vector<uint8_t>& b, size_t p, uint32_t value) {
      for (unsigned i = 0; i < 4; ++i) b[p + i] = uint8_t(value >> (24 - 8 * i));
    };
    write32(parent, 2, 96);
    write32(parent, 6, 146);
    write32(map, 42, uint32_t(146 + pixels.size()));
    cursor = std::move(parent);
    cursor.insert(cursor.end(), map.begin(), map.end());
    cursor.insert(cursor.end(), pixels.begin(), pixels.end());
    cursor.insert(cursor.end(), table.begin(), table.end());
  } else {
    std::fprintf(stderr, "cocaine: invalid Leopard system color cursor\n");
  }
  return call(dispose_cursor, {handle}, ignored) && valid;
}

bool LeopardClassicQuickDraw::init_cursor_control() {
  if (!cursor_control_) {
    if (!presentation_window_ && !init_presentation()) return false;
    std::string error;
    cursor_control_ = open_session_pacing(process_.session_name(), true, error);
    if (!cursor_control_) {
      std::fprintf(stderr, "cocaine: Classic viewer control unavailable: %s\n", error.c_str());
      return false;
    }
  }
  return true;
}

bool LeopardClassicQuickDraw::cursor_visible(bool visible) {
  if (!presentation_enabled_) return true;
  if (!cursor_control_ && visible) return true;
  if (!init_cursor_control()) return false;
  if (visible) __atomic_fetch_and(cursor_control_, ~kSessionClassicCursorHidden, __ATOMIC_RELEASE);
  else __atomic_fetch_or(cursor_control_, kSessionClassicCursorHidden, __ATOMIC_RELEASE);
  return true;
}

bool LeopardClassicQuickDraw::set_fullscreen(bool fullscreen) {
  if (!presentation_enabled_ || (!fullscreen && !cursor_control_)) return true;
  if (!init_cursor_control()) return false;
  if (fullscreen) __atomic_fetch_or(cursor_control_, kSessionClassicFullscreen, __ATOMIC_RELEASE);
  else __atomic_fetch_and(cursor_control_, ~kSessionClassicFullscreen, __ATOMIC_RELEASE);
  return true;
}

bool LeopardClassicQuickDraw::set_cursor(std::span<const uint8_t> cursor) {
  if (!presentation_enabled_) return true;
  if (!cursor.empty() && cursor.size() != 68) {
    std::fprintf(stderr, "cocaine: invalid Classic viewer cursor record\n");
    return false;
  }
  if (cursor.empty() && !cursor_control_) return true;
  if (!init_cursor_control()) return false;
  if (cursor.empty()) {
    return publish_session_cursor(cursor_control_, {});
  }
  const auto shape = classic_monochrome_cursor(std::span<const uint8_t, 68>(cursor.data(), 68));
  if (shape.inverse && !cursor_inverse_warning_) {
    std::fprintf(stderr, "cocaine: Classic cursor inverse pixels are approximated as black\n");
    cursor_inverse_warning_ = true;
  }
  return publish_session_cursor(cursor_control_, shape.rgba, shape.h, shape.v);
}

bool LeopardClassicQuickDraw::set_color_cursor(std::span<const uint8_t> rgba, int16_t h, int16_t v) {
  if (rgba.size() != 1024) {
    std::fprintf(stderr, "cocaine: invalid Classic viewer color cursor\n");
    return false;
  }
  if (!presentation_enabled_) return true;
  if (!init_cursor_control()) return false;
  return publish_session_cursor(cursor_control_, rgba, h, v);
}

bool LeopardClassicQuickDraw::input_event(uint16_t mask, bool consume,
                                          ClassicInputEvent& event, bool& found) {
  event = {};
  found = false;
  constexpr uint16_t input_mask = 0x003e;
  mask &= input_mask;
  if (!presentation_enabled_ || !presentation_window_) return true;
  const uint32_t function = process_.guest_symbol(consume ? "GetNextEvent" : "EventAvail");
  const uint32_t tick_count = process_.guest_symbol("TickCount");
  if (!function || !tick_count) {
    std::fprintf(stderr, "cocaine: Leopard Classic input functions are unavailable\n");
    return false;
  }
  if (!input_scratch_) input_scratch_ = process_.guest_scratch(16);
  if (!input_scratch_) {
    std::fprintf(stderr, "cocaine: cannot allocate Classic input buffer\n");
    return false;
  }
  uint32_t result, now;
  if (!call(function, {mask, input_scratch_}, result)) return false;
  now = 0;
  if (result && !call(tick_count, {}, now)) return false;
  GuestMemory& mem = process_.memory();
  event.what = mem.r16(input_scratch_);
  event.message = mem.r32(input_scratch_ + 2);
  event.when = mem.r32(input_scratch_ + 6);
  event.v = (int16_t)mem.r16(input_scratch_ + 10);
  event.h = (int16_t)mem.r16(input_scratch_ + 12);
  event.modifiers = mem.r16(input_scratch_ + 14);
  event.current_ticks = now;
  if ((!result && event.what != 0) ||
      (result && (event.what < 1 || event.what > 5 || !(mask & (1u << event.what))))) {
    std::fprintf(stderr, "cocaine: invalid Leopard Classic input event\n");
    return false;
  }
  event.available = true;
  found = result != 0;
  return true;
}

bool LeopardClassicQuickDraw::key_state(std::array<uint8_t, 16>& keys, bool& available) {
  available = false;
  ClassicInputEvent input;
  bool found;
  if (!input_event(0, false, input, found)) return false;
  if (!input.available) {
    // Programs commonly poll GetKeys (for a held modifier) before opening their
    // first window; until the display exists no key can be down.
    if (presentation_enabled_ && !presentation_window_) {
      keys.fill(0);
      available = true;
    }
    return true;
  }
  const uint32_t get_keys = process_.guest_symbol("GetKeys");
  if (!get_keys) {
    std::fprintf(stderr, "cocaine: Leopard Classic keyboard state is unavailable\n");
    return false;
  }
  uint32_t ignored;
  if (!call(get_keys, {input_scratch_}, ignored)) return false;
  if (!process_.memory().copy_in(keys.data(), input_scratch_, keys.size())) {
    std::fprintf(stderr, "cocaine: cannot read Leopard Classic keyboard state\n");
    return false;
  }
  available = true;
  return true;
}

bool LeopardClassicQuickDraw::color_table_seed(uint32_t& seed) {
  const uint32_t get_seed = process_.guest_symbol("GetCTSeed");
  if (!get_seed) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw GetCTSeed is unavailable\n");
    return false;
  }
  return call(get_seed, {}, seed);
}

bool LeopardClassicQuickDraw::quickdraw_error(int16_t& error) {
  uint32_t result;
  if (!qd_error_ || !call(qd_error_, {}, result)) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw QDError is unavailable\n");
    return false;
  }
  error = (int16_t)result;
  return true;
}

bool LeopardClassicQuickDraw::rebuild_device_inverse_table(std::span<const uint8_t> color_table) {
  if (!select_surface(screen_width_, screen_height_, screen_width_, color_table, true) ||
      !set_origin(0, 0)) return false;
  const uint32_t make_table = process_.guest_symbol("MakeITable");
  GuestMemory& mem = process_.memory();
  if (!make_table || !qd_error_ || color_table.size() != 8 + 256 * 8 ||
      !mem.range_ok(palette_handle_, 4, GuestMemory::kRead)) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw inverse table is unavailable\n");
    return false;
  }
  const uint32_t palette = mem.r32(palette_handle_);
  if (!mem.copy_out(palette, color_table.data(), color_table.size())) {
    std::fprintf(stderr, "cocaine: cannot synchronize Leopard QuickDraw color table\n");
    return false;
  }
  uint32_t result;
  if (!call(make_table, {0, 0, 0}, result) || !call(qd_error_, {}, result)) return false;
  if ((int16_t)result != 0) {
    std::fprintf(stderr, "cocaine: Leopard MakeITable failed: %d\n", (int)(int16_t)result);
    return false;
  }
  return true;
}

bool LeopardClassicQuickDraw::make_inverse_table(std::span<const uint8_t> color_table,
                                                 int16_t resolution,
                                                 std::vector<uint8_t>& inverse) {
  const uint32_t allocate = process_.guest_symbol("NewHandle");
  const uint32_t dispose = process_.guest_symbol("DisposeHandle");
  const uint32_t get_size = process_.guest_symbol("GetHandleSize");
  const uint32_t make_table = process_.guest_symbol("MakeITable");
  if (!allocate || !dispose || !get_size || !make_table || !qd_error_ ||
      color_table.size() < 16 || color_table.size() > 8 + 256 * 8 ||
      resolution < 3 || resolution > 5) {
    std::fprintf(stderr, "cocaine: invalid or unavailable Leopard MakeITable arguments\n");
    return false;
  }
  uint32_t table_handle = 0, inverse_handle = 0, result = 0;
  bool ok = call(allocate, {(uint32_t)color_table.size()}, table_handle) && table_handle;
  if (ok) ok = call(allocate, {8}, inverse_handle) && inverse_handle;
  GuestMemory& mem = process_.memory();
  if (ok) {
    ok = mem.range_ok(table_handle, 4, GuestMemory::kRead) &&
         mem.copy_out(mem.r32(table_handle), color_table.data(), color_table.size());
  }
  if (ok) {
    ok = call(make_table, {table_handle, inverse_handle, (uint32_t)resolution}, result) &&
         call(qd_error_, {}, result);
    if (ok && (int16_t)result != 0) {
      std::fprintf(stderr, "cocaine: Leopard MakeITable failed: %d\n", (int)(int16_t)result);
      ok = false;
    }
  }
  if (ok) {
    ok = call(get_size, {inverse_handle}, result) &&
         mem.range_ok(inverse_handle, 4, GuestMemory::kRead) && result >= 6 &&
         mem.range_ok(mem.r32(inverse_handle), result, GuestMemory::kRead);
    if (ok) {
      const uint32_t address = mem.r32(inverse_handle);
      const uint16_t actual_resolution = mem.r16(address + 4);
      const size_t used = actual_resolution >= 3 && actual_resolution <= 5
          ? 6 + (size_t{1} << (3 * actual_resolution)) : 0;
      ok = used && result == used + 518;
      if (ok) {
        inverse.resize(result);
        ok = mem.copy_in(inverse.data(), address, used);
        std::fill(inverse.begin() + used, inverse.end(), 0);
      }
    }
  }
  if (!ok) std::fprintf(stderr, "cocaine: cannot construct Leopard QuickDraw inverse table\n");
  const bool inverse_disposed = !inverse_handle || call(dispose, {inverse_handle}, result);
  const bool table_disposed = !table_handle || call(dispose, {table_handle}, result);
  return ok && inverse_disposed && table_disposed;
}

bool LeopardClassicQuickDraw::set_entries(int16_t start, std::span<const uint8_t> entries,
                                          std::vector<uint8_t>& color_table) {
  if (world_ != screen_world_) {
    uint32_t ignored;
    world_ = screen_world_; pixmap_ = screen_pixmap_; pixels_ = screen_pixels_; stride_ = screen_stride_;
    surface_width_ = surface_row_bytes_ = screen_width_; surface_height_ = screen_height_;
    surface_depth_ = 8;
    if (!select_world() || !call(process_.guest_symbol("SetOrigin"), {0, 0}, ignored)) return false;
    origin_h_ = origin_v_ = 0;
  }
  if (!select_world()) return false;
  if (!world_ || entries.empty() || entries.size() > 256 * 8 || entries.size() % 8) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw palette entries\n");
    return false;
  }
  if (!palette_entries_) palette_entries_ = process_.guest_scratch(256 * 8);
  GuestMemory& mem = process_.memory();
  if (!palette_entries_ || !mem.copy_out(palette_entries_, entries.data(), entries.size())) {
    std::fprintf(stderr, "cocaine: cannot copy Classic QuickDraw palette entries\n");
    return false;
  }
  uint32_t result;
  if (!call(set_entries_, {(uint32_t)(int32_t)start, (uint32_t)(entries.size() / 8 - 1),
                           palette_entries_}, result) ||
      !call(qd_error_, {}, result)) return false;
  if ((int16_t)result != 0) {
    std::fprintf(stderr, "cocaine: Leopard SetEntries failed: %d\n", (int)(int16_t)result);
    return false;
  }
  if (!call(process_.guest_symbol("CTabChanged"), {palette_handle_}, result) ||
      !call(process_.guest_symbol("MakeITable"), {0, 0, 0}, result) ||
      !call(qd_error_, {}, result)) return false;
  if ((int16_t)result != 0) {
    std::fprintf(stderr, "cocaine: Leopard palette inverse-table update failed: %d\n",
                 (int)(int16_t)result);
    return false;
  }
  constexpr uint32_t table_size = 8 + 256 * 8;
  if (!mem.range_ok(palette_handle_, 4, GuestMemory::kRead)) {
    std::fprintf(stderr, "cocaine: invalid Leopard QuickDraw palette handle\n");
    return false;
  }
  const uint32_t table = mem.r32(palette_handle_);
  if (!mem.range_ok(table, table_size, GuestMemory::kRead) || mem.r16(table + 6) != 255) {
    std::fprintf(stderr, "cocaine: invalid Leopard QuickDraw palette\n");
    return false;
  }
  color_table.resize(table_size);
  if (!mem.copy_in(color_table.data(), table, table_size)) {
    std::fprintf(stderr, "cocaine: cannot read updated Leopard QuickDraw palette\n");
    return false;
  }
  return true;
}

bool LeopardClassicQuickDraw::protect_entry(int16_t index, bool protect,
                                            std::vector<uint8_t>& color_table) {
  return change_color_entry("ProtectEntry", index, protect, color_table);
}

bool LeopardClassicQuickDraw::reserve_entry(int16_t index, bool reserve,
                                            std::vector<uint8_t>& color_table) {
  return change_color_entry("ReserveEntry", index, reserve, color_table);
}

bool LeopardClassicQuickDraw::change_color_entry(const char* name, int16_t index, bool enabled,
                                                 std::vector<uint8_t>& color_table) {
  const uint32_t routine = process_.guest_symbol(name);
  if (!routine || color_table.size() != 8 + 256 * 8 ||
      !select_surface(screen_width_, screen_height_, screen_width_, color_table, true) ||
      !select_world()) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw %s is unavailable\n", name);
    return false;
  }
  GuestMemory& mem = process_.memory();
  if (!mem.range_ok(palette_handle_, 4, GuestMemory::kRead)) {
    std::fprintf(stderr, "cocaine: invalid Leopard QuickDraw palette handle\n");
    return false;
  }
  const uint32_t table = mem.r32(palette_handle_);
  if (!mem.copy_out(table, color_table.data(), color_table.size())) {
    std::fprintf(stderr, "cocaine: cannot synchronize Leopard QuickDraw entry flags\n");
    return false;
  }
  uint32_t ignored;
  if (!call(routine, {(uint32_t)(int32_t)index, enabled ? 1u : 0u}, ignored)) return false;
  if (!mem.copy_in(color_table.data(), table, color_table.size())) {
    std::fprintf(stderr, "cocaine: cannot read Leopard QuickDraw entry flags\n");
    return false;
  }
  return true;
}

bool LeopardClassicQuickDraw::set_pixel(int16_t x, int16_t y,
                                       const std::array<uint16_t, 3>& color, uint8_t& index) {
  const int screen_x = (int)x - origin_h_, screen_y = (int)y - origin_v_;
  if (!world_ || screen_x < 0 || screen_x >= surface_width_ ||
      screen_y < 0 || screen_y >= surface_height_) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw pixel position\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  for (size_t i = 0; i < color.size(); ++i) mem.w16(scratch_ + 24 + 2 * (uint32_t)i, color[i]);
  uint32_t result;
  if (!call(set_pixel_, {(uint32_t)x, (uint32_t)y, scratch_ + 24}, result)) return false;
  const uint8_t byte = mem.r8(pixels_ + (uint32_t)screen_y * stride_ +
                             (surface_depth_ == 1 ? screen_x / 8 : screen_x));
  index = surface_depth_ == 1 ? (byte >> (7 - (screen_x & 7))) & 1 : byte;
  return true;
}

bool LeopardClassicQuickDraw::get_pixel(int16_t x, int16_t y, uint8_t index,
                                       std::array<uint16_t, 3>& color) {
  const int screen_x = (int)x - origin_h_, screen_y = (int)y - origin_v_;
  if (!world_ || screen_x < 0 || screen_x >= surface_width_ ||
      screen_y < 0 || screen_y >= surface_height_) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw pixel position\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  const uint32_t address = pixels_ + (uint32_t)screen_y * stride_ +
                          (surface_depth_ == 1 ? screen_x / 8 : screen_x);
  if (surface_depth_ == 1) {
    const uint8_t mask = 0x80 >> (screen_x & 7);
    mem.w8(address, (mem.r8(address) & ~mask) | (index ? mask : 0));
  } else mem.w8(address, index);
  uint32_t result;
  if (!call(get_pixel_, {(uint32_t)x, (uint32_t)y, scratch_ + 24}, result)) return false;
  for (size_t i = 0; i < color.size(); ++i) color[i] = mem.r16(scratch_ + 24 + 2 * (uint32_t)i);
  return true;
}

bool LeopardClassicQuickDraw::highlight_color(std::array<uint16_t, 3>& color) {
  if (!world_) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw world is not initialized\n");
    return false;
  }
  uint32_t result;
  if (!call(process_.guest_symbol("GetPortHiliteColor"), {world_, scratch_ + 24}, result))
    return false;
  if (result != scratch_ + 24) {
    std::fprintf(stderr, "cocaine: invalid Leopard QuickDraw highlight color result\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  for (uint32_t i = 0; i < color.size(); ++i) color[i] = mem.r16(scratch_ + 24 + i * 2);
  return true;
}

bool LeopardClassicQuickDraw::make_clip(const ClassicClip& clip) {
  for (const auto& rect : clip) {
    if (rect[0] < 0 || rect[1] < 0 ||
        rect[2] > surface_height_ || rect[3] > surface_width_) {
      std::fprintf(stderr, "cocaine: invalid Classic QuickDraw clipping rectangle\n");
      return false;
    }
  }
  return make_region(clip, clip_region_, origin_h_, origin_v_);
}

bool LeopardClassicQuickDraw::make_region(const ClassicClip& rectangles, uint32_t& region,
                                         int16_t offset_h, int16_t offset_v) {
  const uint32_t new_region = process_.guest_symbol("NewRgn");
  const uint32_t empty_region = process_.guest_symbol("SetEmptyRgn");
  const uint32_t rect_region = process_.guest_symbol("RectRgn");
  const uint32_t union_region = process_.guest_symbol("UnionRgn");
  if (!new_region || !empty_region || !rect_region || !union_region ||
      !process_.guest_symbol("DisposeRgn")) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw region functions are unavailable\n");
    return false;
  }
  for (const auto& rect : rectangles) {
    if (rect[0] >= rect[2] || rect[1] >= rect[3] ||
        (int)rect[0] + offset_v < -32768 || (int)rect[2] + offset_v > 32767 ||
        (int)rect[1] + offset_h < -32768 || (int)rect[3] + offset_h > 32767) {
      std::fprintf(stderr, "cocaine: invalid Classic QuickDraw region rectangle\n");
      return false;
    }
  }
  uint32_t ignored;
  if (!region && (!call(new_region, {}, region) || !region)) {
    std::fprintf(stderr, "cocaine: cannot allocate Leopard QuickDraw region\n");
    return false;
  }
  if (!clip_rect_region_ && (!call(new_region, {}, clip_rect_region_) || !clip_rect_region_)) {
    std::fprintf(stderr, "cocaine: cannot allocate Leopard clipping rectangle\n");
    return false;
  }
  if (!clip_rect_) clip_rect_ = process_.guest_scratch(8);
  if (!clip_rect_) {
    std::fprintf(stderr, "cocaine: cannot allocate Leopard clipping coordinates\n");
    return false;
  }
  if (!call(empty_region, {region}, ignored)) return false;
  GuestMemory& mem = process_.memory();
  for (const auto& rect : rectangles) {
    for (uint32_t i = 0; i < 4; ++i)
      mem.w16(clip_rect_ + 2 * i, (uint16_t)(rect[i] + (i % 2 ? offset_h : offset_v)));
    if (!call(rect_region, {clip_rect_region_, clip_rect_}, ignored) ||
        !call(union_region, {region, clip_rect_region_, region}, ignored)) return false;
  }
  return true;
}

bool LeopardClassicQuickDraw::paint_region(const ClassicClip& region, const ClassicClip& clip,
                                           int16_t pen_width, int16_t pen_height,
                                           int16_t pen_mode, bool pen_visible,
                                           const std::array<uint16_t, 3>& foreground,
                                           const std::array<uint16_t, 3>& background,
                                           const std::array<uint8_t, 8>& pen_pattern,
                                           const std::array<uint8_t, 8>& background_pattern,
                                           std::span<uint8_t> screen) {
  const uint32_t paint = process_.guest_symbol("PaintRgn");
  if (!paint) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw PaintRgn is unavailable\n");
    return false;
  }
  if (!make_region(region, paint_region_, 0, 0) || !install_clip(clip) ||
      !prepare_draw(pen_width, pen_height, pen_mode, pen_visible, foreground, background,
                    pen_pattern, background_pattern, screen)) return false;
  uint32_t ignored;
  if (!call(paint, {paint_region_}, ignored) || !finish_draw(pen_visible, screen)) return false;
  if (recording_region_) {
    recording_drew_ = !region.empty() || recording_drew_;
    for (const auto& rect : region)
      record_region_bounds(rect[0], rect[1], rect[2], rect[3]);
  }
  return true;
}

bool LeopardClassicQuickDraw::make_pixel_pattern(
    const std::array<uint16_t, 3>* color, ClassicPixelPattern& pattern) {
  const uint32_t allocate = process_.guest_symbol("NewPixPat");
  const uint32_t make_rgb = process_.guest_symbol("MakeRGBPat");
  const uint32_t size = process_.guest_symbol("GetHandleSize");
  const uint32_t dispose = process_.guest_symbol("DisposePixPat");
  if (!allocate || !size || !dispose || (color && !make_rgb)) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw pixel pattern allocation is unavailable\n");
    return false;
  }
  uint32_t handle = 0, ignored = 0;
  if (!call(allocate, {}, handle) || !handle) {
    std::fprintf(stderr, "cocaine: cannot allocate Leopard QuickDraw pixel pattern\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  bool ok = true;
  if (color) {
    for (unsigned i = 0; i < 3; ++i) mem.w16(scratch_ + i * 2, (*color)[i]);
    ok = call(make_rgb, {handle, scratch_}, ignored);
  }
  auto copy_handle = [&](uint32_t part, std::vector<uint8_t>& bytes, uint32_t minimum) {
    uint32_t length = 0;
    if (!part || !call(size, {part}, length) ||
        length < minimum || length > 16 * 1024 * 1024) return false;
    bytes.resize(length);
    return !length || mem.copy_in(bytes.data(), mem.r32(part), length);
  };
  if (ok) ok = copy_handle(handle, pattern.record, 28);
  if (ok) {
    const uint32_t record = mem.r32(handle), map = mem.r32(record + 2);
    ok = copy_handle(map, pattern.map, 50) &&
         copy_handle(mem.r32(record + 6), pattern.pixels, 0) &&
         copy_handle(mem.r32(mem.r32(map) + 42), pattern.table, 8);
  }
  if (!ok) std::fprintf(stderr, "cocaine: cannot snapshot Leopard QuickDraw pixel pattern\n");
  if (!call(dispose, {handle}, ignored)) ok = false;
  return ok;
}

bool LeopardClassicQuickDraw::set_pixel_patterns(
    std::span<const uint8_t> pen, std::span<const uint8_t> background) {
  pen_pixel_pattern_.assign(pen.begin(), pen.end());
  background_pixel_pattern_.assign(background.begin(), background.end());
  return true;
}

bool LeopardClassicQuickDraw::load_pixel_pattern(
    std::span<const uint8_t> pattern, const std::array<uint16_t, 3>& foreground,
    const std::array<uint16_t, 3>& background, uint32_t& handle) {
  classic_pixpat::Layout layout;
  if (!classic_pixpat::layout(pattern, layout) || !layout.map) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw pixel pattern\n");
    return false;
  }
  const uint32_t allocate = process_.guest_symbol("NewPixPat");
  const uint32_t resize = process_.guest_symbol("SetHandleSize");
  const uint32_t handle_size = process_.guest_symbol("GetHandleSize");
  const uint32_t dispose_table = process_.guest_symbol("DisposeCTable");
  const uint32_t dispose_pattern = process_.guest_symbol("DisposePixPat");
  if (!allocate || !resize || !handle_size ||
      !dispose_table || !dispose_pattern) {
    std::fprintf(stderr, "cocaine: invalid or unavailable Leopard QuickDraw color region fill\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  uint32_t ignored = 0;
  handle = 0;
  if (!call(allocate, {}, handle) || !handle) {
    std::fprintf(stderr, "cocaine: cannot allocate Leopard QuickDraw pixel pattern\n");
    return false;
  }
  uint32_t pat = mem.r32(handle);
  const uint32_t map_handle = mem.r32(pat + 2), data_handle = mem.r32(pat + 6);
  const uint32_t table_handle = mem.r32(mem.r32(map_handle) + 42);
  auto copy_handle = [&](uint32_t target, std::span<const uint8_t> bytes) {
    if (!target || bytes.size() > UINT32_MAX ||
        !call(resize, {target, (uint32_t)bytes.size()}, ignored) ||
        !call(handle_size, {target}, ignored) || ignored != bytes.size() ||
        !mem.copy_out(mem.r32(target), bytes.data(), bytes.size())) {
      std::fprintf(stderr, "cocaine: cannot copy Leopard QuickDraw pixel pattern\n");
      return false;
    }
    return true;
  };
  std::vector<uint8_t> generated_table;
  const unsigned depth = (unsigned(pattern[layout.map + 32]) << 8) | pattern[layout.map + 33];
  if (!layout.table_size && depth <= 8) {
    const unsigned count = 1u << depth;
    generated_table.resize(8 + count * 8);
    auto put16 = [&](size_t offset, unsigned value) {
      generated_table[offset] = value >> 8;
      generated_table[offset + 1] = value;
    };
    put16(4, 0x8000); put16(6, count - 1);
    for (unsigned index = 0; index < count; ++index) {
      put16(8 + index * 8, index);
      for (unsigned component = 0; component < 3; ++component) {
        const unsigned value = unsigned(background[component]) * (count - 1 - index) +
                               unsigned(foreground[component]) * index;
        const unsigned lower = value / (count - 1), upper = (value + count - 2) / (count - 1);
        if ((lower >> 8) != (upper >> 8)) {
          std::fprintf(stderr, "cocaine: unspecified 68k pixel pattern palette rounding\n");
          call(dispose_pattern, {handle}, ignored);
          return false;
        }
        put16(10 + index * 8 + component * 2, lower);
      }
    }
  }
  const std::span<const uint8_t> table = layout.table_size
      ? pattern.subspan(layout.table, layout.table_size) : std::span<const uint8_t>(generated_table);
  bool ok = true;
  if (layout.map) {
    ok = copy_handle(data_handle, pattern.subspan(layout.data, layout.pixels));
    if (ok && !table.empty())
      ok = copy_handle(table_handle, table);
    else if (ok) {
      ok = call(dispose_table, {table_handle}, ignored);
      if (ok) mem.w32(mem.r32(map_handle) + 42, 0);
    }
    if (ok) {
      const uint32_t map = mem.r32(map_handle);
      ok = mem.copy_out(map, pattern.data() + layout.map, 50);
      if (ok) {
        mem.w32(map, 0); mem.w32(map + 42, table.empty() ? 0 : table_handle);
        mem.w32(map + 46, 0);
      }
    }
  }
  if (ok) {
    pat = mem.r32(handle);
    mem.w16(pat, (uint16_t(pattern[0]) << 8) | pattern[1]);
    ok = mem.copy_out(pat + 20, pattern.data() + 20, 8);
  }
  if (!ok) std::fprintf(stderr, "cocaine: cannot prepare Leopard QuickDraw pixel pattern\n");
  if (!ok) {
    call(dispose_pattern, {handle}, ignored);
    handle = 0;
  }
  return ok;
}

bool LeopardClassicQuickDraw::fill_color_region(
    const ClassicClip& region, const ClassicClip& clip, std::span<const uint8_t> pattern,
    int16_t pen_width, int16_t pen_height, int16_t pen_mode, bool pen_visible,
    const std::array<uint16_t, 3>& foreground, const std::array<uint16_t, 3>& background,
    const std::array<uint8_t, 8>& pen_pattern, const std::array<uint8_t, 8>& background_pattern,
    std::span<uint8_t> screen) {
  classic_pixpat::Layout layout;
  if (!classic_pixpat::layout(pattern, layout)) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw pixel pattern\n");
    return false;
  }
  const uint32_t fill = process_.guest_symbol(layout.map ? "FillCRgn" : "FillRgn");
  const uint32_t dispose = process_.guest_symbol("DisposePixPat");
  if (!fill || !dispose) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw pattern fill is unavailable\n");
    return false;
  }
  uint32_t handle = 0, ignored = 0;
  if (layout.map && !load_pixel_pattern(pattern, foreground, background, handle)) return false;
  bool ok = make_region(region, paint_region_, 0, 0) && install_clip(clip) &&
      prepare_draw(pen_width, pen_height, pen_mode, pen_visible, foreground, background,
                   pen_pattern, background_pattern, screen);
  if (ok && !layout.map)
    ok = process_.memory().copy_out(scratch_ + 48, pattern.data() + 20, 8);
  if (ok) ok = call(fill, {paint_region_, layout.map ? handle : scratch_ + 48}, ignored);
  if (ok && layout.map) {
    ok = call(qd_error_, {}, ignored);
    if (ok && (int16_t)ignored != 0) {
      std::fprintf(stderr, "cocaine: Leopard FillCRgn failed: %d\n", (int)(int16_t)ignored);
      ok = false;
    }
  }
  if (ok) ok = finish_draw(pen_visible, screen);
  if (ok && recording_region_) {
    recording_drew_ = !region.empty() || recording_drew_;
    for (const auto& rect : region)
      record_region_bounds(rect[0], rect[1], rect[2], rect[3]);
  }
  if (handle && !call(dispose, {handle}, ignored)) ok = false;
  return ok;
}

bool LeopardClassicQuickDraw::install_clip(const ClassicClip& clip) {
  if (!world_) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw world is not initialized\n");
    return false;
  }
  if (!make_clip(clip)) return false;
  const uint32_t get_clip = process_.guest_symbol("GetClip");
  const uint32_t set_clip = process_.guest_symbol("SetClip");
  if (!get_clip || !set_clip ||
      (!saved_clip_ && (!call(process_.guest_symbol("NewRgn"), {}, saved_clip_) || !saved_clip_))) {
    std::fprintf(stderr, "cocaine: cannot save Leopard QuickDraw clipping region\n");
    return false;
  }
  uint32_t ignored;
  return call(get_clip, {saved_clip_}, ignored) && call(set_clip, {clip_region_}, ignored);
}

bool LeopardClassicQuickDraw::write_screen(std::span<const uint8_t> screen) {
  GuestMemory& mem = process_.memory();
  for (uint32_t y = 0; y < surface_height_; ++y) {
    if (!mem.copy_out(pixels_ + y * stride_, screen.data() + y * surface_row_bytes_,
                      (uint32_t(surface_width_) * surface_depth_ + 7) / 8)) {
      std::fprintf(stderr, "cocaine: cannot synchronize Classic QuickDraw pixels\n");
      return false;
    }
  }
  return true;
}

bool LeopardClassicQuickDraw::prepare_draw(int16_t pen_width, int16_t pen_height,
                                            int16_t pen_mode, bool pen_visible,
                                            const std::array<uint16_t, 3>& foreground,
                                            const std::array<uint16_t, 3>& background,
                                            const std::array<uint8_t, 8>& pen_pattern,
                                            const std::array<uint8_t, 8>& background_pattern,
                                            std::span<uint8_t> screen) {
  const uint32_t pen_normal = process_.guest_symbol("PenNormal");
  const uint32_t pen_size = process_.guest_symbol("PenSize");
  const uint32_t set_pen_mode = process_.guest_symbol("PenMode");
  const uint32_t hide_pen = process_.guest_symbol("HidePen");
  const uint32_t pen_pat = process_.guest_symbol("PenPat");
  const uint32_t back_pat = process_.guest_symbol("BackPat");
  if (!world_ || screen.size() != (size_t)surface_row_bytes_ * surface_height_ ||
      !pen_normal || !pen_size ||
      !set_pen_mode || !hide_pen || !pen_pat || !back_pat) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw drawing is unavailable\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  if (!write_screen(screen)) return false;
  for (uint32_t i = 0; i < 3; ++i) {
    mem.w16(scratch_ + 16 + 2 * i, foreground[i]);
    mem.w16(scratch_ + 24 + 2 * i, background[i]);
  }
  if (!mem.copy_out(scratch_ + 32, pen_pattern.data(), pen_pattern.size()) ||
      !mem.copy_out(scratch_ + 40, background_pattern.data(), background_pattern.size())) {
    std::fprintf(stderr, "cocaine: cannot copy Classic QuickDraw port patterns\n");
    return false;
  }
  uint32_t ignored;
  if (!call(pen_normal, {}, ignored) ||
      !call(pen_size, {(uint16_t)pen_width, (uint16_t)pen_height}, ignored) ||
      !call(set_pen_mode, {(uint16_t)pen_mode}, ignored) ||
      !call(rgb_fore_, {scratch_ + 16}, ignored) ||
      !call(rgb_back_, {scratch_ + 24}, ignored) ||
      !call(pen_pat, {scratch_ + 32}, ignored) ||
      !call(back_pat, {scratch_ + 40}, ignored) ||
      (!pen_visible && !call(hide_pen, {}, ignored))) return false;
  for (unsigned index = 0; index < 2; ++index) {
    const auto& pattern = index ? background_pixel_pattern_ : pen_pixel_pattern_;
    if (pattern.empty()) continue;
    const uint32_t install = process_.guest_symbol(index ? "BackPixPat" : "PenPixPat");
    const uint32_t dispose = process_.guest_symbol("DisposePixPat");
    if (!install || !dispose) {
      std::fprintf(stderr, "cocaine: Leopard QuickDraw port patterns are unavailable\n");
      return false;
    }
    uint32_t handle = 0;
    if (!load_pixel_pattern(pattern, foreground, background, handle)) return false;
    bool ok = call(install, {handle}, ignored);
    if (!call(dispose, {handle}, ignored)) ok = false;
    if (!ok) return false;
  }
  return true;
}

bool LeopardClassicQuickDraw::finish_draw(bool pen_visible, std::span<uint8_t> screen) {
  uint32_t ignored;
  if ((!pen_visible && !call(process_.guest_symbol("ShowPen"), {}, ignored)) ||
      !call(process_.guest_symbol("SetClip"), {saved_clip_}, ignored)) return false;
  return read_screen(screen);
}

bool LeopardClassicQuickDraw::draw_line(const std::array<int16_t, 2>& from,
                                        const std::array<int16_t, 2>& to,
                                        const ClassicClip& clip,
                                        int16_t pen_width, int16_t pen_height,
                                        int16_t pen_mode, bool pen_visible,
                                        const std::array<uint16_t, 3>& foreground,
                                        const std::array<uint16_t, 3>& background,
                                        const std::array<uint8_t, 8>& pen_pattern,
                                        const std::array<uint8_t, 8>& background_pattern,
                                        std::span<uint8_t> screen) {
  const uint32_t move = process_.guest_symbol("MoveTo");
  const uint32_t line = process_.guest_symbol("LineTo");
  if (!move || !line) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw line drawing is unavailable\n");
    return false;
  }
  if (!install_clip(clip)) return false;
  uint32_t ignored;
  if (!prepare_draw(pen_width, pen_height, pen_mode, pen_visible, foreground, background,
                    pen_pattern, background_pattern, screen))
    return false;
  if (!call(move, {(uint16_t)from[1], (uint16_t)from[0]}, ignored) ||
      !call(line, {(uint16_t)to[1], (uint16_t)to[0]}, ignored)) return false;
  if (!finish_draw(pen_visible, screen)) return false;
  if (recording_region_) {
    recording_drew_ = true;
    const int top = std::min(from[0], to[0]) - std::max(0, pen_height - 1) / 2;
    const int left = std::min(from[1], to[1]) - std::max(0, pen_width - 1) / 2;
    const int bottom = std::max(from[0], to[0]) + std::max(1, pen_height + 1) / 2;
    const int right = std::max(from[1], to[1]) + std::max(1, pen_width + 1) / 2;
    record_region_bounds((int16_t)std::clamp(top, INT16_MIN, INT16_MAX),
                         (int16_t)std::clamp(left, INT16_MIN, INT16_MAX),
                         (int16_t)std::clamp(bottom, INT16_MIN, INT16_MAX),
                         (int16_t)std::clamp(right, INT16_MIN, INT16_MAX));
  }
  return true;
}

bool LeopardClassicQuickDraw::draw_shape(ClassicShape shape, ClassicRectOperation operation,
                                              const std::array<int16_t, 4>& rect,
                                              const std::array<int16_t, 2>& parameters,
                                              const ClassicClip& clip,
                                              int16_t pen_width, int16_t pen_height,
                                              int16_t pen_mode, bool pen_visible,
                                              const std::array<uint16_t, 3>& foreground,
                                              const std::array<uint16_t, 3>& background,
                                              const std::array<uint8_t, 8>& pen_pattern,
                                              const std::array<uint8_t, 8>& background_pattern,
                                              const std::array<uint8_t, 8>& pattern,
                                              std::span<uint8_t> screen) {
  static const char* const names[][5] = {
    {"FrameRect", "PaintRect", "EraseRect", "InvertRect", "FillRect"},
    {"FrameRoundRect", "PaintRoundRect", "EraseRoundRect", "InvertRoundRect", "FillRoundRect"},
    {"FrameOval", "PaintOval", "EraseOval", "InvertOval", "FillOval"},
    {"FrameArc", "PaintArc", "EraseArc", "InvertArc", "FillArc"},
  };
  const uint32_t draw = process_.guest_symbol(names[(unsigned)shape][(unsigned)operation]);
  if (!draw) {
    std::fprintf(stderr, "cocaine: Leopard QuickDraw shape drawing is unavailable\n");
    return false;
  }
  if (!install_clip(clip)) return false;
  uint32_t ignored;
  if (!prepare_draw(pen_width, pen_height, pen_mode, pen_visible, foreground, background,
                    pen_pattern, background_pattern, screen))
    return false;
  GuestMemory& mem = process_.memory();
  for (uint32_t i = 0; i < 4; ++i) mem.w16(scratch_ + 32 + 2 * i, (uint16_t)rect[i]);
  if (!mem.copy_out(scratch_ + 40, pattern.data(), pattern.size())) {
    std::fprintf(stderr, "cocaine: cannot copy Classic QuickDraw shape pattern\n");
    return false;
  }
  if (shape == ClassicShape::RoundRectangle || shape == ClassicShape::Arc) {
    if (operation == ClassicRectOperation::Fill) {
      if (!call(draw, {scratch_ + 32, (uint16_t)parameters[0], (uint16_t)parameters[1],
                       scratch_ + 40}, ignored)) return false;
    } else if (!call(draw, {scratch_ + 32, (uint16_t)parameters[0], (uint16_t)parameters[1]},
                     ignored)) return false;
  } else if (operation == ClassicRectOperation::Fill) {
    if (!call(draw, {scratch_ + 32, scratch_ + 40}, ignored)) return false;
  } else if (!call(draw, {scratch_ + 32}, ignored)) return false;
  if (!finish_draw(pen_visible, screen)) return false;
  if (recording_region_) {
    recording_drew_ = true;
    if (shape == ClassicShape::Rectangle && operation == ClassicRectOperation::Frame) {
      if (!record_region_rectangle(rect)) return false;
    } else {
      record_region_bounds(rect[0], rect[1], rect[2], rect[3]);
    }
  }
  return true;
}

bool LeopardClassicQuickDraw::read_screen(std::span<uint8_t> screen) {
  GuestMemory& mem = process_.memory();
  const uint32_t bytes = (uint32_t(surface_width_) * surface_depth_ + 7) / 8;
  for (uint32_t y = 0; y < surface_height_; ++y) {
    const size_t last = size_t(y) * surface_row_bytes_ + bytes - 1;
    const uint8_t preserved = screen[last];
    if (!mem.copy_in(screen.data() + y * surface_row_bytes_, pixels_ + y * stride_,
                     bytes)) {
      std::fprintf(stderr, "cocaine: cannot read Classic QuickDraw pixels\n");
      return false;
    }
    if (surface_depth_ == 1 && (surface_width_ & 7)) {
      const uint8_t mask = 0xff >> (surface_width_ & 7);
      screen[last] = (screen[last] & ~mask) | (preserved & mask);
    }
  }
  return true;
}

bool LeopardClassicQuickDraw::read_screen_clip(std::span<uint8_t> screen, const ClassicClip& clip) {
  GuestMemory& mem = process_.memory();
  for (const auto& rect : clip) {
    if (rect[0] < 0 || rect[1] < 0 ||
        rect[2] > surface_height_ || rect[3] > surface_width_ ||
        rect[0] >= rect[2] || rect[1] >= rect[3]) {
      std::fprintf(stderr, "cocaine: invalid Classic QuickDraw clipping rectangle\n");
      return false;
    }
    for (int y = rect[0]; y < rect[2]; ++y) {
      if (surface_depth_ == 1) {
        for (int x = rect[1]; x < rect[3]; ++x) {
          const uint8_t mask = 0x80 >> (x & 7);
          auto& out = screen[size_t(y) * surface_row_bytes_ + x / 8];
          out = (out & ~mask) | (mem.r8(pixels_ + y * stride_ + x / 8) & mask);
        }
        continue;
      }
      if (!mem.copy_in(screen.data() + y * surface_row_bytes_ + rect[1],
                       pixels_ + y * stride_ + rect[1], rect[3] - rect[1])) {
        std::fprintf(stderr, "cocaine: cannot read Classic QuickDraw pixels\n");
        return false;
      }
    }
  }
  return true;
}

bool LeopardClassicQuickDraw::select_text_style(const ClassicTextStyle& style) {
  uint32_t ignored;
  return call(process_.guest_symbol("TextFont"), {(uint32_t)(int32_t)style.font}, ignored) &&
         call(process_.guest_symbol("TextSize"), {(uint32_t)(int32_t)style.size}, ignored) &&
         call(process_.guest_symbol("TextFace"), {style.face}, ignored) &&
         call(process_.guest_symbol("TextMode"), {(uint32_t)(int32_t)style.mode}, ignored);
}

bool LeopardClassicQuickDraw::write_text(std::span<const uint8_t> text) {
  if (text.empty() || text.size() != (size_t)text[0] + 1 || text.size() > 256) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw Pascal string\n");
    return false;
  }
  return write_raw_text(text);
}

bool LeopardClassicQuickDraw::write_raw_text(std::span<const uint8_t> text) {
  if (text.size() > INT32_MAX) {
    std::fprintf(stderr, "cocaine: Classic QuickDraw text is too large\n");
    return false;
  }
  const uint32_t capacity = std::max<uint32_t>(256, (uint32_t)text.size());
  if (text_capacity_ < capacity) {
    text_storage_ = process_.guest_scratch(capacity);
    text_capacity_ = text_storage_ ? capacity : 0;
  }
  if (!text_storage_ ||
      (!text.empty() && !process_.memory().copy_out(text_storage_, text.data(), text.size()))) {
    std::fprintf(stderr, "cocaine: cannot copy Classic QuickDraw text\n");
    return false;
  }
  return true;
}

bool LeopardClassicQuickDraw::styled_line_break(
    const ClassicTextStyle& style, std::span<const uint8_t> text,
    int32_t start, int32_t end, uint32_t flags, int32_t& width, int32_t& offset,
    int8_t& result) {
  if (start < 0 || end < start || (uint64_t)end > text.size()) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw line-break range\n");
    return false;
  }
  if (!select_text_style(style) || !write_raw_text(text)) return false;
  GuestMemory& mem = process_.memory();
  mem.w32(scratch_ + 32, (uint32_t)width);
  mem.w32(scratch_ + 36, (uint32_t)offset);
  uint32_t value;
  if (!call(process_.guest_symbol("StyledLineBreak"),
            {text_storage_, (uint32_t)text.size(), (uint32_t)start, (uint32_t)end,
             flags, scratch_ + 32, scratch_ + 36}, value)) return false;
  width = (int32_t)mem.r32(scratch_ + 32);
  offset = (int32_t)mem.r32(scratch_ + 36);
  result = (int8_t)value;
  return true;
}

bool LeopardClassicQuickDraw::draw_justified(
    const ClassicTextStyle& style, std::span<const uint8_t> text, int16_t slop,
    std::array<int16_t, 2>& point, const ClassicClip& clip,
    const std::array<uint16_t, 3>& foreground, const std::array<uint16_t, 3>& background,
    std::span<uint8_t> screen) {
  return draw_text(style, text, point, clip, foreground, background, screen,
                   TextOperation::Justified, slop);
}

bool LeopardClassicQuickDraw::draw_buffer(
    const ClassicTextStyle& style, std::span<const uint8_t> text,
    std::array<int16_t, 2>& point, const ClassicClip& clip,
    const std::array<uint16_t, 3>& foreground, const std::array<uint16_t, 3>& background,
    std::span<uint8_t> screen) {
  if (text.size() > INT16_MAX) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw DrawText length\n");
    return false;
  }
  return draw_text(style, text, point, clip, foreground, background, screen,
                   TextOperation::Buffer, 0);
}

bool LeopardClassicQuickDraw::font_number(std::span<const uint8_t> name, int16_t& number) {
  uint32_t ignored;
  if (!write_text(name) ||
      !call(process_.guest_symbol("GetFNum"), {text_storage_, scratch_ + 32}, ignored)) return false;
  number = (int16_t)process_.memory().r16(scratch_ + 32);
  return true;
}

bool LeopardClassicQuickDraw::real_font(int16_t font, int16_t size, bool& available) {
  uint32_t result;
  if (!call(process_.guest_symbol("RealFont"),
            {(uint32_t)(int32_t)font, (uint32_t)(int32_t)size}, result)) return false;
  available = (result & 0xff) != 0;
  return true;
}

bool LeopardClassicQuickDraw::font_info(const ClassicTextStyle& style,
                                       std::array<int16_t, 4>& info) {
  uint32_t ignored;
  if (!select_text_style(style) ||
      !call(process_.guest_symbol("GetFontInfo"), {scratch_ + 32}, ignored)) return false;
  for (uint32_t n = 0; n < info.size(); ++n)
    info[n] = (int16_t)process_.memory().r16(scratch_ + 32 + 2 * n);
  return true;
}

bool LeopardClassicQuickDraw::string_width(const ClassicTextStyle& style,
                                          std::span<const uint8_t> text, int16_t& width) {
  uint32_t result;
  if (!select_text_style(style) || !write_text(text) ||
      !call(process_.guest_symbol("StringWidth"), {text_storage_}, result)) return false;
  width = (int16_t)result;
  return true;
}

bool LeopardClassicQuickDraw::text_width(const ClassicTextStyle& style,
                                        std::span<const uint8_t> text, int16_t& width) {
  if (text.size() > INT16_MAX) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw TextWidth length\n");
    return false;
  }
  uint32_t result;
  if (!select_text_style(style) || !write_raw_text(text) ||
      !call(process_.guest_symbol("TextWidth"),
            {text_storage_, 0, (uint32_t)text.size()}, result)) return false;
  width = (int16_t)result;
  return true;
}

bool LeopardClassicQuickDraw::draw_string(const ClassicTextStyle& style,
                                         std::span<const uint8_t> text,
                                         std::array<int16_t, 2>& point, const ClassicClip& clip,
                                         const std::array<uint16_t, 3>& foreground,
                                         const std::array<uint16_t, 3>& background,
                                         std::span<uint8_t> screen) {
  return draw_text(style, text, point, clip, foreground, background, screen,
                   TextOperation::String, 0);
}

bool LeopardClassicQuickDraw::draw_text(
    const ClassicTextStyle& style, std::span<const uint8_t> text,
    std::array<int16_t, 2>& point, const ClassicClip& clip,
    const std::array<uint16_t, 3>& foreground, const std::array<uint16_t, 3>& background,
    std::span<uint8_t> screen, TextOperation operation, int16_t slop) {
  if (!world_ || screen.size() != (size_t)surface_row_bytes_ * surface_height_) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw text surface\n");
    return false;
  }
  if (!install_clip(clip) || !write_screen(screen) ||
      !select_text_style(style) ||
      !(operation == TextOperation::String ? write_text(text) : write_raw_text(text))) return false;
  GuestMemory& mem = process_.memory();
  for (uint32_t n = 0; n < 3; ++n) {
    mem.w16(scratch_ + 16 + 2 * n, foreground[n]);
    mem.w16(scratch_ + 24 + 2 * n, background[n]);
  }
  uint32_t ignored;
  if (!call(rgb_fore_, {scratch_ + 16}, ignored) ||
      !call(rgb_back_, {scratch_ + 24}, ignored) ||
      !call(process_.guest_symbol("MoveTo"),
            {(uint32_t)(int32_t)point[1], (uint32_t)(int32_t)point[0]}, ignored)) return false;
  if (operation == TextOperation::Justified) {
    if (!call(process_.guest_symbol("DrawJustified"),
              {text_storage_, (uint32_t)text.size(), (uint32_t)((int32_t)slop * 65536),
               0, 0x00010001, 0x00010001}, ignored)) return false;
  } else if (operation == TextOperation::Buffer) {
    if (!call(process_.guest_symbol("DrawText"),
              {text_storage_, 0, (uint32_t)text.size()}, ignored)) return false;
  } else if (!call(process_.guest_symbol("DrawString"), {text_storage_}, ignored)) return false;
  if (!call(process_.guest_symbol("GetPen"), {scratch_ + 32}, ignored)) return false;
  point = {(int16_t)mem.r16(scratch_ + 32), (int16_t)mem.r16(scratch_ + 34)};
  return finish_draw(true, screen);
}

bool LeopardClassicQuickDraw::draw_styled_text(
    const ClassicTextStyle& style, std::span<const uint8_t> text,
    std::span<const uint8_t> styles, const std::array<int16_t, 4>& destination,
    const std::array<int16_t, 4>& view, int16_t alignment, const ClassicClip& clip,
    const std::array<uint16_t, 3>& foreground, const std::array<uint16_t, 3>& background,
    std::span<uint8_t> screen) {
  if (!world_ || text.size() > 32767 || styles.size() < 22 ||
      screen.size() != (size_t)surface_row_bytes_ * surface_height_) {
    std::fprintf(stderr, "cocaine: invalid Classic styled TextEdit surface or text\n");
    return false;
  }
  uint32_t ignored;
  if (!install_clip(clip) || !write_screen(screen) || !select_text_style(style) ||
      !write_raw_text(text)) return false;
  GuestMemory& mem = process_.memory();
  for (uint32_t n = 0; n < 4; ++n) {
    mem.w16(scratch_ + 32 + n * 2, (uint16_t)destination[n]);
    mem.w16(scratch_ + 40 + n * 2, (uint16_t)view[n]);
  }
  for (uint32_t n = 0; n < 3; ++n) {
    mem.w16(scratch_ + 16 + n * 2, foreground[n]);
    mem.w16(scratch_ + 24 + n * 2, background[n]);
  }
  uint32_t edit = 0, scrap = 0;
  bool ok = call(rgb_fore_, {scratch_ + 16}, ignored) &&
            call(rgb_back_, {scratch_ + 24}, ignored) &&
            call(process_.guest_symbol("NewHandle"), {(uint32_t)styles.size()}, scrap) && scrap;
  if (ok) ok = mem.copy_out(mem.r32(scrap), styles.data(), styles.size()) &&
      call(process_.guest_symbol("TEStyleNew"), {scratch_ + 32, scratch_ + 40}, edit) && edit;
  if (ok) ok = call(process_.guest_symbol("TESetAlignment"),
                   {(uint32_t)(int32_t)alignment, edit}, ignored) &&
      call(process_.guest_symbol("TEStyleInsert"),
           {text_storage_, (uint32_t)text.size(), scrap, edit}, ignored) &&
      call(process_.guest_symbol("TEUpdate"), {scratch_ + 40, edit}, ignored) &&
      call(process_.guest_symbol("SetClip"), {saved_clip_}, ignored) &&
      read_screen_clip(screen, clip) && write_screen(screen);
  if (!ok) std::fprintf(stderr, "cocaine: Leopard styled TextEdit drawing failed\n");
  if (edit) {
    const bool disposed = call(process_.guest_symbol("TEDispose"), {edit}, ignored);
    ok = ok && disposed;
  }
  if (scrap) {
    const bool disposed = call(process_.guest_symbol("DisposeHandle"), {scrap}, ignored);
    ok = ok && disposed;
  }
  return ok;
}

bool LeopardClassicQuickDraw::draw_picture(std::span<const uint8_t> picture,
                                           const std::array<int16_t, 4>& rect,
                                           const ClassicClip& clip,
                                           std::span<uint8_t> screen) {
  const uint32_t draw = process_.guest_symbol("DrawPicture");
  const uint32_t allocate = process_.guest_symbol("NewHandle");
  const uint32_t dispose = process_.guest_symbol("DisposeHandle");
  if (!world_ || picture.size() < 10 || picture.size() > UINT32_MAX ||
      screen.size() != (size_t)surface_row_bytes_ * surface_height_ ||
      !draw || !allocate || !dispose) {
    std::fprintf(stderr, "cocaine: invalid or unavailable Classic QuickDraw picture drawing\n");
    return false;
  }
  uint32_t handle = 0, ignored;
  if (!call(allocate, {(uint32_t)picture.size()}, handle) || !handle) {
    std::fprintf(stderr, "cocaine: cannot allocate Leopard QuickDraw picture\n");
    return false;
  }
  GuestMemory& mem = process_.memory();
  bool drawn = mem.copy_out(mem.r32(handle), picture.data(), picture.size());
  if (!drawn) std::fprintf(stderr, "cocaine: cannot copy Classic QuickDraw picture\n");
  if (drawn) drawn = install_clip(clip) && write_screen(screen);
  if (drawn) {
    for (uint32_t n = 0; n < 4; ++n)
      mem.w16(scratch_ + 32 + 2 * n, (uint16_t)rect[n]);
    drawn = call(draw, {handle, scratch_ + 32}, ignored) &&
            call(qd_error_, {}, ignored);
    if (drawn && (int16_t)ignored != 0) {
      std::fprintf(stderr, "cocaine: Leopard DrawPicture failed: %d\n", (int)(int16_t)ignored);
      drawn = false;
    }
    if (drawn)
      drawn = call(process_.guest_symbol("SetClip"), {saved_clip_}, ignored) &&
              read_screen_clip(screen, clip) && write_screen(screen);
  }
  const bool disposed = call(dispose, {handle}, ignored);
  return drawn && disposed;
}

bool LeopardClassicQuickDraw::copy_bitmap(std::span<const uint8_t> source, uint16_t row_bytes,
                                           ClassicBitmapFormat format, uint16_t depth,
                                           int16_t mode, std::span<const uint8_t> color_table,
                                           const std::array<int16_t, 4>& bounds,
                                           const std::array<int16_t, 4>& source_rect,
                                           const std::array<int16_t, 4>& destination_rect,
                                           const ClassicClip& clip,
                                           const std::array<uint16_t, 3>& foreground,
                                           const std::array<uint16_t, 3>& background,
                                           std::span<uint8_t> screen) {
  if (!world_ || source.empty() ||
      screen.size() != (size_t)surface_row_bytes_ * surface_height_) {
    std::fprintf(stderr, "cocaine: invalid Classic QuickDraw CopyBits data\n");
    return false;
  }
  if (source.size() > bitmap_capacity_) {
    bitmap_storage_ = process_.guest_scratch((uint32_t)source.size());
    if (!bitmap_storage_) {
      std::fprintf(stderr, "cocaine: cannot allocate Classic QuickDraw bitmap storage\n");
      return false;
    }
    bitmap_capacity_ = (uint32_t)source.size();
  }
  GuestMemory& mem = process_.memory();
  if (!mem.copy_out(bitmap_storage_, source.data(), source.size())) {
    std::fprintf(stderr, "cocaine: cannot copy Classic QuickDraw bitmap\n");
    return false;
  }
  if (!write_screen(screen)) return false;
  uint32_t source_bitmap = scratch_ + 32;
  if (format != ClassicBitmapFormat::Monochrome) {
    if (!bitmap_pixmap_) bitmap_pixmap_ = process_.guest_scratch(50);
    std::array<uint8_t, 50> pixmap{};
    if (!bitmap_pixmap_ || !mem.copy_in(pixmap.data(), mem.r32(pixmap_), pixmap.size()) ||
        !mem.copy_out(bitmap_pixmap_, pixmap.data(), pixmap.size())) {
      std::fprintf(stderr, "cocaine: cannot copy Leopard QuickDraw pixel map\n");
      return false;
    }
    source_bitmap = bitmap_pixmap_;
    mem.w16(source_bitmap + 32, depth);
    if (format == ClassicBitmapFormat::Direct) {
      mem.w16(source_bitmap + 30, 16);
      mem.w16(source_bitmap + 34, 3);
      mem.w16(source_bitmap + 36, depth == 16 ? 5 : 8);
      mem.w32(source_bitmap + 42, 0);
    } else {
      mem.w16(source_bitmap + 36, depth);
    }
    if (!color_table.empty()) {
      if (!bitmap_table_) bitmap_table_ = process_.guest_scratch(8 + 256 * 8);
      if (!bitmap_table_handle_) bitmap_table_handle_ = process_.guest_scratch(4);
      if (!bitmap_table_ || !bitmap_table_handle_ ||
          !mem.copy_out(bitmap_table_, color_table.data(), color_table.size())) {
        std::fprintf(stderr, "cocaine: cannot copy Classic QuickDraw source color table\n");
        return false;
      }
      mem.w32(bitmap_table_handle_, bitmap_table_);
      uint32_t ignored;
      const uint32_t destination_table = mem.r32(mem.r32(mem.r32(pixmap_) + 42));
      const uint32_t destination_seed = world_ == offscreen_world_ && surface_depth_ == 8
          ? (uint32_t(offscreen_table_[0]) << 24) | (uint32_t(offscreen_table_[1]) << 16) |
            (uint32_t(offscreen_table_[2]) << 8) | offscreen_table_[3]
          : mem.r32(destination_table);
      // Equal guest seeds request an index-preserving copy even if RGB entries differ.
      if (mem.r32(bitmap_table_) == destination_seed)
        mem.w32(bitmap_table_, mem.r32(destination_table));
      else if (!call(process_.guest_symbol("CTabChanged"), {bitmap_table_handle_}, ignored))
        return false;
      mem.w32(source_bitmap + 42, bitmap_table_handle_);
    }
  }
  mem.w32(source_bitmap, bitmap_storage_);
  mem.w16(source_bitmap + 4, row_bytes | (format != ClassicBitmapFormat::Monochrome ? 0x8000 : 0));
  for (uint32_t i = 0; i < 4; ++i) {
    mem.w16(source_bitmap + 6 + i * 2, (uint16_t)bounds[i]);
    mem.w16(scratch_ + 48 + i * 2, (uint16_t)source_rect[i]);
    mem.w16(scratch_ + 56 + i * 2, (uint16_t)destination_rect[i]);
  }
  // Neutral colors preserve indices; non-neutral port colors remap color sources.
  for (uint32_t i = 0; i < 3; ++i) {
    mem.w16(scratch_ + 16 + i * 2, format != ClassicBitmapFormat::Monochrome ? 0 : foreground[i]);
    mem.w16(scratch_ + 24 + i * 2, format != ClassicBitmapFormat::Monochrome ? 0xffff : background[i]);
  }
  uint32_t ignored;
  if (!call(rgb_fore_, {scratch_ + 16}, ignored) ||
      !call(rgb_back_, {scratch_ + 24}, ignored) ||
      !call(copy_bits_, {source_bitmap, mem.r32(pixmap_), scratch_ + 48,
                         scratch_ + 56, (uint16_t)mode, 0}, ignored)) return false;
  if (!read_screen_clip(screen, clip) || !write_screen(screen)) return false;
  if (recording_region_) {
    recording_drew_ = true;
    record_region_bounds(destination_rect[0], destination_rect[1],
                         destination_rect[2], destination_rect[3]);
  }
  return true;
}

bool LeopardClassicQuickDraw::finish() {
  uint32_t ignored;
  for (uint32_t region : {clip_region_, clip_rect_region_, saved_clip_, paint_region_})
    if (region && !call(process_.guest_symbol("DisposeRgn"), {region}, ignored)) return false;
  clip_region_ = clip_rect_region_ = saved_clip_ = paint_region_ = 0;
  if (presentation_context_ &&
      !call(process_.guest_symbol("CGContextRelease"), {presentation_context_}, ignored)) return false;
  presentation_context_ = 0;
  if (presentation_colors_ &&
      !call(process_.guest_symbol("CGColorSpaceRelease"), {presentation_colors_}, ignored)) return false;
  presentation_colors_ = 0;
  if (presentation_window_ &&
      (!call(process_.guest_symbol("CGSReleaseWindow"),
             {presentation_connection_, presentation_window_}, ignored) || ignored != 0)) {
    std::fprintf(stderr, "cocaine: cannot release Classic display window\n");
    return false;
  }
  presentation_window_ = 0;
  if (selected_ && !call(set_world_, {old_world_, old_device_}, ignored)) return false;
  selected_ = false;
  if (offscreen_world_ &&
      (!call(unlock_pixels_, {offscreen_pixmap_}, ignored) ||
       !call(dispose_world_, {offscreen_world_}, ignored))) return false;
  offscreen_world_ = 0;
  if (locked_ && !call(unlock_pixels_, {screen_pixmap_}, ignored)) return false;
  locked_ = false;
  if (screen_world_ && !call(dispose_world_, {screen_world_}, ignored)) return false;
  screen_world_ = world_ = 0;
  return !failed_;
}

LeopardClassicQuickDraw::~LeopardClassicQuickDraw() {
  if (cursor_control_) {
    __atomic_fetch_and(cursor_control_, ~(kSessionClassicCursorHidden | kSessionClassicFullscreen),
                       __ATOMIC_RELEASE);
    publish_session_cursor(cursor_control_, {});
    munmap(cursor_control_, kSessionPacingSize);
  }
  if ((world_ || presentation_window_) && !failed_) finish();
}
