#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace classic_bitmap_mask {
template <typename Foreground>
std::vector<uint8_t> flood_background(
    int width, int height, const std::vector<std::pair<int, int>>& seeds,
    bool from_edges, Foreground foreground) {
  std::vector<uint8_t> filled(static_cast<std::size_t>(width) * height, 0);
  std::vector<std::pair<int, int>> stack = seeds;
  if (from_edges) {
    for (int x = 0; x < width; ++x) {
      stack.push_back({x, 0});
      stack.push_back({x, height - 1});
    }
    for (int y = 0; y < height; ++y) {
      stack.push_back({0, y});
      stack.push_back({width - 1, y});
    }
  }
  while (!stack.empty()) {
    const auto [x, y] = stack.back();
    stack.pop_back();
    if (x < 0 || y < 0 || x >= width || y >= height) continue;
    uint8_t& done = filled[static_cast<std::size_t>(y) * width + x];
    if (done || foreground(x, y)) continue;
    done = 1;
    stack.push_back({x + 1, y});
    stack.push_back({x - 1, y});
    stack.push_back({x, y + 1});
    stack.push_back({x, y - 1});
  }
  return filled;
}
}  // namespace classic_bitmap_mask
