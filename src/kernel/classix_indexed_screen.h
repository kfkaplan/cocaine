#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <vector>

struct ClassixIndexedRect {
  int left, top, right, bottom;
};

struct ClassixIndexedWindow {
  uint32_t key;
  ClassixIndexedRect frame, content;
  uint8_t* pixels;
  size_t width, height, stride;
  std::array<uint32_t, 256> colors;
  std::vector<uint16_t> indices;
};

struct ClassixIndexedChange {
  size_t x, y;
  uint8_t index;
};

// Mirrors an 8-bit Classic screen buffer onto the 32-bit window surfaces that
// cover it. A Classic program can write the screen's pixels directly (through
// the main GDevice's PixMap) while QuickDraw draws into the window surfaces;
// each sync pushes the guest's direct writes to the windows and pulls the
// windows' QuickDraw drawing back into the screen buffer, so both views agree.
class ClassixIndexedScreen {
 public:
  void reset(size_t width, size_t height, const uint8_t* pixels) {
    if (!pixels || !width || !height ||
        width > static_cast<size_t>(std::numeric_limits<int>::max()) ||
        height > static_cast<size_t>(std::numeric_limits<int>::max()) ||
        height > std::numeric_limits<size_t>::max() / width)
      throw std::invalid_argument("invalid indexed screen dimensions");
    width_ = width;
    height_ = height;
    const size_t count = width * height;
    original_.assign(pixels, pixels + count);
    owners_.assign(count, -1);
    colors_.assign(count, kUnknown);
    surface_.assign(count, 0);
    windows_.clear();
  }

  void capture(size_t width, size_t height, uint8_t* pixels,
               const std::vector<ClassixIndexedWindow>& windows) {
    reset(width, height, pixels);
    sync(pixels, windows);
  }

  bool changed(const uint8_t* pixels) const {
    if (!pixels) throw std::invalid_argument("indexed screen has no pixels");
    return !std::equal(original_.begin(), original_.end(), pixels);
  }

  std::vector<std::vector<ClassixIndexedChange>> publish(
      uint8_t* pixels, const std::vector<ClassixIndexedWindow>& windows) {
    return sync(pixels, windows);
  }

  // Direct writes win over QuickDraw drawing to the same pixel since the last
  // sync: the order of the two can't be known, and the guest wrote last from
  // its own point of view. Writes outside every window's content are kept in
  // the buffer but have nowhere to be shown.
  std::vector<std::vector<ClassixIndexedChange>> sync(
      uint8_t* pixels, const std::vector<ClassixIndexedWindow>& windows) {
    if (!pixels || original_.empty())
      throw std::runtime_error("indexed screen is not captured");
    for (const auto& window : windows) validate(window);
    const bool relaid = !same_layout(windows);
    if (relaid) assign_owners(windows);
    std::vector<std::vector<ClassixIndexedChange>> changes(windows.size());
    std::vector<bool> palette_changed(windows.size(), true);
    if (!relaid)
      for (size_t i = 0; i < windows.size(); ++i)
        palette_changed[i] = windows_[i].colors != windows[i].colors;
    std::unordered_map<uint32_t, uint8_t> nearest;
    for (size_t y = 0; y < height_; ++y) {
      const size_t row = y * width_;
      for (size_t x = 0; x < width_; ++x) {
        const size_t offset = row + x;
        const uint8_t index = pixels[offset];
        const int owner = owners_[offset];
        if (owner < 0) {
          original_[offset] = index;
          continue;
        }
        const auto& window = windows[static_cast<size_t>(owner)];
        const size_t local_x = static_cast<size_t>(int64_t(x) - window.content.left);
        const size_t local_y = static_cast<size_t>(int64_t(y) - window.content.top);
        uint8_t* pixel = window.pixels + local_y * window.stride + local_x * 4;
        constexpr size_t block = 32;
        if (!relaid && !palette_changed[static_cast<size_t>(owner)] &&
            x + block <= width_ && local_x + block <= window.width &&
            std::all_of(owners_.begin() + offset, owners_.begin() + offset + block,
                        [owner](int value) { return value == owner; }) &&
            std::memcmp(pixels + offset, original_.data() + offset, block) == 0 &&
            std::memcmp(pixel, surface_.data() + offset, block * 4) == 0) {
          x += block - 1;
          continue;
        }
        const uint32_t shown = rgb_at(pixel);
        if (index != original_[offset]) {
          store(pixel, window.colors[index]);
          original_[offset] = index;
          colors_[offset] = window.colors[index];
          changes[static_cast<size_t>(owner)].push_back({local_x, local_y, index});
        } else if (colors_[offset] != shown) {
          uint8_t chosen = index;
          if (window.colors[index] != shown) {
            const size_t local = local_y * window.width + local_x;
            const uint16_t hint = window.indices.empty() ? 0xffff : window.indices[local];
            if (hint < 256 && window.colors[hint] == shown) {
              chosen = static_cast<uint8_t>(hint);
            } else {
              const auto found = nearest.find(shown);
              if (found != nearest.end()) {
                chosen = found->second;
              } else {
                chosen = nearest_index(shown, window.colors);
                nearest.emplace(shown, chosen);
              }
            }
          }
          pixels[offset] = chosen;
          original_[offset] = chosen;
          colors_[offset] = shown;
        } else if (!relaid) {
          const auto& before = windows_[static_cast<size_t>(owner)].colors;
          if (before[index] == shown && window.colors[index] != shown) {
            store(pixel, window.colors[index]);
            colors_[offset] = window.colors[index];
            changes[static_cast<size_t>(owner)].push_back({local_x, local_y, index});
          }
        }
        std::memcpy(&surface_[offset], pixel, 4);
      }
    }
    save(windows);
    return changes;
  }

  // Takes QuickDraw's drawing in one window's surface rectangle into the
  // screen buffer as soon as it happens. A later sync can't order drawing
  // against direct writes: a guest that erases through QuickDraw and then
  // writes the same index a pixel already had would lose that write. Only
  // pixels whose surface changed since it was last seen are taken; pending
  // direct writes elsewhere are left for the next sync. `indices` holds the
  // surface's palette hints for the rectangle, row by row, or is null.
  // Returns false when the window's layout or palette changed since the last
  // sync, which then has to reconcile everything itself.
  bool pull(uint8_t* pixels, const ClassixIndexedWindow& window,
            ClassixIndexedRect rect, const uint16_t* indices) {
    if (!pixels || original_.empty())
      throw std::runtime_error("indexed screen is not captured");
    if (!window.pixels) return false;
    size_t owner = windows_.size();
    for (size_t i = 0; i < windows_.size(); ++i)
      if (windows_[i].key == window.key) owner = i;
    if (owner == windows_.size()) return false;
    const auto& saved = windows_[owner];
    if (saved.pixels != window.pixels || saved.width != window.width ||
        saved.height != window.height || saved.stride != window.stride ||
        saved.colors != window.colors)
      return false;
    const int left = std::max(rect.left, 0);
    const int top = std::max(rect.top, 0);
    const int right = std::min<int64_t>(rect.right, static_cast<int64_t>(window.width));
    const int bottom = std::min<int64_t>(rect.bottom, static_cast<int64_t>(window.height));
    const size_t span = right > left ? static_cast<size_t>(right - left) : 0;
    std::unordered_map<uint32_t, uint8_t> nearest;
    for (int local_y = top; local_y < bottom; ++local_y) {
      const int64_t y = int64_t{saved.content.top} + local_y;
      if (y < 0 || y >= static_cast<int64_t>(height_)) continue;
      for (int local_x = left; local_x < right; ++local_x) {
        const int64_t x = int64_t{saved.content.left} + local_x;
        if (x < 0 || x >= static_cast<int64_t>(width_)) continue;
        const size_t offset = static_cast<size_t>(y) * width_ + static_cast<size_t>(x);
        if (owners_[offset] != static_cast<int>(owner)) continue;
        const uint8_t* pixel = window.pixels + size_t(local_y) * window.stride + size_t(local_x) * 4;
        if (std::memcmp(pixel, &surface_[offset], 4) == 0) continue;
        const uint32_t shown = rgb_at(pixel);
        uint8_t chosen = pixels[offset];
        if (window.colors[chosen] != shown) {
          const uint16_t hint = indices
              ? indices[size_t(local_y - top) * span + size_t(local_x - left)] : 0xffff;
          if (hint < 256 && window.colors[hint] == shown) {
            chosen = static_cast<uint8_t>(hint);
          } else {
            const auto found = nearest.find(shown);
            if (found != nearest.end()) {
              chosen = found->second;
            } else {
              chosen = nearest_index(shown, window.colors);
              nearest.emplace(shown, chosen);
            }
          }
        }
        pixels[offset] = chosen;
        original_[offset] = chosen;
        colors_[offset] = shown;
        std::memcpy(&surface_[offset], pixel, 4);
      }
    }
    return true;
  }

 private:
  static constexpr uint32_t kUnknown = 0xffffffffu;

  struct Window {
    uint32_t key;
    ClassixIndexedRect frame, content;
    size_t width, height, stride;
    uint8_t* pixels;
    std::array<uint32_t, 256> colors;
  };
  size_t width_ = 0, height_ = 0;
  std::vector<int> owners_;
  std::vector<uint8_t> original_;
  std::vector<uint32_t> colors_;
  std::vector<uint32_t> surface_;
  std::vector<Window> windows_;

  bool same_layout(const std::vector<ClassixIndexedWindow>& windows) const {
    if (windows.size() != windows_.size()) return false;
    for (size_t i = 0; i < windows.size(); ++i) {
      const auto& saved = windows_[i];
      const auto& window = windows[i];
      if (saved.key != window.key || !same(saved.frame, window.frame) ||
          !same(saved.content, window.content) || saved.width != window.width ||
          saved.height != window.height || saved.stride != window.stride ||
          saved.pixels != window.pixels)
        return false;
    }
    return true;
  }

  void assign_owners(const std::vector<ClassixIndexedWindow>& windows) {
    std::fill(owners_.begin(), owners_.end(), -1);
    std::fill(colors_.begin(), colors_.end(), kUnknown);
    std::vector<bool> covered(owners_.size(), false);
    const int width = static_cast<int>(width_), height = static_cast<int>(height_);
    for (size_t i = 0; i < windows.size(); ++i) {
      const auto& window = windows[i];
      if (window.pixels) {
        const int left = std::max(0, window.content.left);
        const int top = std::max(0, window.content.top);
        const int right = std::min(width, window.content.right);
        const int bottom = std::min(height, window.content.bottom);
        for (int y = top; y < bottom; ++y)
          for (int x = left; x < right; ++x) {
            const size_t offset = static_cast<size_t>(y) * width_ + x;
            if (!covered[offset]) owners_[offset] = static_cast<int>(i);
          }
      }
      const int left = std::max(0, window.frame.left);
      const int top = std::max(0, window.frame.top);
      const int right = std::min(width, window.frame.right);
      const int bottom = std::min(height, window.frame.bottom);
      for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x)
          covered[static_cast<size_t>(y) * width_ + x] = true;
    }
  }

  void save(const std::vector<ClassixIndexedWindow>& windows) {
    windows_.clear();
    windows_.reserve(windows.size());
    for (const auto& window : windows)
      windows_.push_back({window.key, window.frame, window.content, window.width,
                          window.height, window.stride, window.pixels, window.colors});
  }

  static bool same(ClassixIndexedRect a, ClassixIndexedRect b) {
    return a.left == b.left && a.top == b.top &&
           a.right == b.right && a.bottom == b.bottom;
  }
  static uint32_t rgb_at(const uint8_t* pixel) {
    return (uint32_t{pixel[1]} << 16) | (uint32_t{pixel[2]} << 8) | pixel[3];
  }
  static void store(uint8_t* pixel, uint32_t rgb) {
    pixel[1] = static_cast<uint8_t>(rgb >> 16);
    pixel[2] = static_cast<uint8_t>(rgb >> 8);
    pixel[3] = static_cast<uint8_t>(rgb);
  }
  static void validate(const ClassixIndexedWindow& window) {
    if (!window.pixels) {
      if (window.width || window.height || window.stride || !window.indices.empty())
        throw std::invalid_argument("invalid indexed screen obstruction");
      return;
    }
    if (!window.width || !window.height ||
        window.width > std::numeric_limits<size_t>::max() / 4 ||
        window.stride < window.width * 4 ||
        window.height > std::numeric_limits<size_t>::max() / window.width ||
        (!window.indices.empty() && window.indices.size() != window.width * window.height) ||
        int64_t{window.content.right} - window.content.left !=
            static_cast<int64_t>(window.width) ||
        int64_t{window.content.bottom} - window.content.top !=
            static_cast<int64_t>(window.height))
      throw std::invalid_argument("invalid indexed screen window");
  }
  static uint8_t nearest_index(uint32_t rgb, const std::array<uint32_t, 256>& colors) {
    uint32_t best = std::numeric_limits<uint32_t>::max();
    uint8_t result = 0;
    for (size_t i = 0; i < colors.size(); ++i) {
      const int dr = int((rgb >> 16) & 255) - int((colors[i] >> 16) & 255);
      const int dg = int((rgb >> 8) & 255) - int((colors[i] >> 8) & 255);
      const int db = int(rgb & 255) - int(colors[i] & 255);
      const uint32_t distance = dr * dr + dg * dg + db * db;
      if (distance < best) {
        best = distance;
        result = static_cast<uint8_t>(i);
        if (!distance) break;
      }
    }
    return result;
  }
};
