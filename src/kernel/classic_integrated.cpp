#include "kernel/classic68k.h"

#include <algorithm>
#include <cmath>

bool classic_integrated_update_backing(
    uint16_t screen_width, uint16_t screen_height,
    const std::array<int16_t, 4>& bounds,
    std::span<const ClassicIntegratedRect> visible_content,
    std::span<const uint8_t> screen_pixels, std::span<uint8_t> backing_pixels,
    bool& changed,
    std::span<const ClassicIntegratedRect> invalid_content) {
  changed = false;
  const int width = bounds[3] - bounds[1];
  const int height = bounds[2] - bounds[0];
  if (!screen_width || !screen_height || width <= 0 || height <= 0 ||
      screen_pixels.size() != (size_t)screen_width * screen_height ||
      backing_pixels.size() != (size_t)width * height) return false;
  for (const auto& rect : visible_content) {
    const int top = std::max<int>(rect.top, bounds[0]);
    const int left = std::max<int>({rect.left, bounds[1], 0});
    const int bottom = std::min<int>(rect.bottom, bounds[2]);
    const int right = std::min<int>({rect.right, bounds[3], screen_width});
    if (left >= right) continue;
    for (int y = std::max(0, top); y < std::min<int>(screen_height, bottom); ++y) {
      if (invalid_content.empty()) {
        const auto source = screen_pixels.subspan((size_t)y * screen_width + left, right - left);
        const auto destination =
            backing_pixels.subspan((size_t)(y - bounds[0]) * width + left - bounds[1],
                                    source.size());
        if (!std::equal(source.begin(), source.end(), destination.begin())) {
          std::copy(source.begin(), source.end(), destination.begin());
          changed = true;
        }
        continue;
      }
      for (int x = left; x < right; ++x) {
        if (std::any_of(invalid_content.begin(), invalid_content.end(),
                [x, y](const ClassicIntegratedRect& invalid) {
                  return y >= invalid.top && y < invalid.bottom &&
                         x >= invalid.left && x < invalid.right;
                })) continue;
        const size_t destination = (size_t)(y - bounds[0]) * width + (x - bounds[1]);
        const uint8_t value = screen_pixels[(size_t)y * screen_width + x];
        if (backing_pixels[destination] != value) {
          backing_pixels[destination] = value;
          changed = true;
        }
      }
    }
  }
  return true;
}

bool classic_integrated_resize_backing(
    uint16_t old_width, uint16_t old_height,
    std::span<const uint8_t> old_pixels,
    uint16_t new_width, uint16_t new_height,
    std::span<uint8_t> new_pixels) {
  if (!old_width || !old_height || !new_width || !new_height ||
      old_pixels.size() != (size_t)old_width * old_height ||
      new_pixels.size() != (size_t)new_width * new_height) return false;
  std::fill(new_pixels.begin(), new_pixels.end(), 0);
  const size_t copy_width = std::min(old_width, new_width);
  const size_t copy_height = std::min(old_height, new_height);
  for (size_t y = 0; y < copy_height; ++y)
    std::copy_n(old_pixels.begin() + y * old_width, copy_width,
                new_pixels.begin() + y * new_width);
  return true;
}

bool classic_integrated_map_mouse_point(const std::array<int16_t, 4>& bounds,
                                        double view_x, double view_y,
                                        double view_width, double view_height,
                                        int16_t& guest_h, int16_t& guest_v) {
  const int width = bounds[3] - bounds[1];
  const int height = bounds[2] - bounds[0];
  if (width <= 0 || height <= 0 || view_width <= 0 || view_height <= 0 ||
      !std::isfinite(view_x) || !std::isfinite(view_y) ||
      !std::isfinite(view_width) || !std::isfinite(view_height)) return false;
  const double x = bounds[1] + view_x * width / view_width;
  const double y = bounds[0] + view_y * height / view_height;
  guest_h = (int16_t)std::floor(std::clamp(x, -32768.0, 32767.0));
  guest_v = (int16_t)std::floor(std::clamp(y, -32768.0, 32767.0));
  return true;
}
