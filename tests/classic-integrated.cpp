#include "kernel/classic68k.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <vector>

int main() {
  if (!classic_window_covers_display({0, 0, 480, 640}, true, false, 640, 480) ||
      !classic_window_covers_display({-20, -10, 500, 650}, true, false, 640, 480) ||
      classic_window_covers_display({20, 0, 480, 640}, true, false, 640, 480) ||
      classic_window_covers_display({0, 0, 480, 640}, false, false, 640, 480) ||
      classic_window_covers_display({0, 0, 480, 640}, true, true, 640, 480) ||
      classic_window_covers_display({0, 0, 480, 640}, true, false, 0, 480)) return 15;
  constexpr uint16_t width = 4, height = 4;
  const std::array<int16_t, 4> back_bounds{0, 0, 4, 4};
  const std::array<int16_t, 4> front_bounds{1, 1, 3, 3};
  const std::array<ClassicIntegratedRect, 1> all{{{0, 0, 4, 4}}};
  const std::array<ClassicIntegratedRect, 4> back_visible{{
      {0, 0, 1, 4}, {1, 0, 3, 1}, {1, 3, 3, 4}, {3, 0, 4, 4}}};
  std::vector<uint8_t> screen(width * height, 1);
  screen[0] = 9;  // the retained background/menu-bar pixels are part of the framebuffer
  std::vector<uint8_t> back(width * height, 0);
  std::vector<uint8_t> expected_back(width * height, 1);
  expected_back[0] = 9;
  std::vector<uint8_t> front((front_bounds[2] - front_bounds[0]) *
                             (front_bounds[3] - front_bounds[1]), 0);
  bool changed = false;
  if (!classic_integrated_update_backing(width, height, back_bounds, all,
                                         screen, back, changed) ||
      !changed || back[0] != 9) return 1;

  screen[5] = screen[6] = screen[9] = screen[10] = 2;
  if (!classic_integrated_update_backing(width, height, front_bounds, all,
                                         screen, front, changed) ||
      !changed || front != std::vector<uint8_t>(4, 2)) return 2;
  if (!classic_integrated_update_backing(width, height, back_bounds, back_visible,
                                         screen, back, changed) ||
      changed || back != expected_back) return 3;

  std::fill(screen.begin(), screen.end(), 7);
  if (!classic_integrated_update_backing(width, height, back_bounds, {},
                                         screen, back, changed) ||
      changed || back != expected_back) return 4;

  std::fill(screen.begin(), screen.end(), 3);
  if (!classic_integrated_update_backing(width, height, back_bounds, all,
                                         screen, back, changed) ||
      !changed || back != std::vector<uint8_t>(16, 3)) return 5;
  screen[5] = 9;
  const std::array<ClassicIntegratedRect, 1> invalid{{{1, 1, 2, 2}}};
  if (!classic_integrated_update_backing(width, height, back_bounds, all,
                                         screen, back, changed, invalid) ||
      changed || back[5] != 3) return 12;
  if (!classic_integrated_update_backing(width, height, back_bounds, all,
                                         screen, back, changed) ||
      !changed || back[5] != 9) return 13;

  if (classic_integrated_update_backing(width, height, back_bounds, all,
                                       std::span<const uint8_t>(screen).first(3),
                                       back, changed)) return 6;

  const std::array<int16_t, 4> clipped_bounds{-1, -2, 3, 3};
  const std::array<ClassicIntegratedRect, 1> oversized{{{-3, -3, 6, 6}}};
  std::vector<uint8_t> clipped_backing(20, 0), expected_clipped(20, 0);
  for (size_t y = 0; y < 3; ++y)
    for (size_t x = 0; x < 3; ++x)
      expected_clipped[(y + 1) * 5 + x + 2] = screen[y * width + x];
  if (!classic_integrated_update_backing(width, height, clipped_bounds, oversized,
                                         screen, clipped_backing, changed) ||
      !changed || clipped_backing != expected_clipped ||
      !classic_integrated_update_backing(width, height, clipped_bounds, oversized,
                                         screen, clipped_backing, changed) ||
      changed || clipped_backing != expected_clipped) return 14;

  const std::array<uint8_t, 6> old_backing{1, 2, 3, 4, 5, 6};
  std::array<uint8_t, 12> larger_backing{};
  if (!classic_integrated_resize_backing(3, 2, old_backing, 4, 3,
                                         larger_backing) ||
      larger_backing != std::array<uint8_t, 12>{1, 2, 3, 0,
                                                4, 5, 6, 0,
                                                0, 0, 0, 0}) return 10;
  std::array<uint8_t, 2> smaller_backing{};
  if (!classic_integrated_resize_backing(3, 2, old_backing, 2, 1,
                                         smaller_backing) ||
      smaller_backing != std::array<uint8_t, 2>{1, 2} ||
      classic_integrated_resize_backing(3, 2,
          std::span<const uint8_t>(old_backing).first(5), 2, 1,
          smaller_backing)) return 11;

  int16_t guest_h = 0, guest_v = 0;
  if (!classic_integrated_map_mouse_point({20, 20, 120, 220}, 25, 40,
                                          200, 100, guest_h, guest_v) ||
      guest_h != 45 || guest_v != 60) return 7;
  if (!classic_integrated_map_mouse_point({20, 20, 120, 220}, 500, -5,
                                          200, 100, guest_h, guest_v) ||
      guest_h != 520 || guest_v != 15) return 8;
  if (!classic_integrated_map_mouse_point({20, 20, 120, 220}, -100, 300,
                                          400, 200, guest_h, guest_v) ||
      guest_h != -30 || guest_v != 170) return 8;
  if (!classic_integrated_map_mouse_point({20, 20, 120, 220}, 1e6, -1e6,
                                          200, 100, guest_h, guest_v) ||
      guest_h != 32767 || guest_v != -32768) return 8;
  if (classic_integrated_map_mouse_point({20, 20, 120, 220},
                                         std::numeric_limits<double>::quiet_NaN(), 0,
                                         200, 100, guest_h, guest_v)) return 9;
  if (classic_integrated_map_mouse_point({20, 20, 20, 220}, 0, 0,
                                         220, 100, guest_h, guest_v)) return 9;
  return 0;
}
