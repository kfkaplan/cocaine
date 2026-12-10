#include "classic_region.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace classic_region {
namespace {

constexpr int sentinel = 32767;

bool fail(std::string* error, const char* message) {
  if (error) *error = message;
  return false;
}

uint16_t word(std::span<const uint8_t> bytes, size_t offset) {
  return static_cast<uint16_t>((uint16_t(bytes[offset]) << 8) | bytes[offset + 1]);
}

int16_t coord(uint16_t value) {
  return static_cast<int16_t>(value < 0x8000 ? int(value) : int(value) - 0x10000);
}

void put(std::vector<uint8_t>& bytes, int value) {
  uint16_t w = static_cast<uint16_t>(value);
  bytes.push_back(static_cast<uint8_t>(w >> 8));
  bytes.push_back(static_cast<uint8_t>(w));
}

struct Bounds {
  int16_t top = 0, left = 0, bottom = 0, right = 0;
};

Bounds bounds(const std::vector<Band>& bands) {
  if (bands.empty()) return {};
  Bounds b{bands.front().top, bands.front().spans.front().left,
           bands.back().bottom, bands.front().spans.back().right};
  for (const auto& band : bands) {
    b.left = std::min(b.left, band.spans.front().left);
    b.right = std::max(b.right, band.spans.back().right);
  }
  return b;
}

bool append_band(std::vector<Band>& bands, int16_t top, int16_t bottom,
                 std::vector<Span> spans, size_t& total, std::string* error) {
  if (spans.empty()) return true;
  if (!bands.empty() && bands.back().bottom == top && bands.back().spans == spans) {
    bands.back().bottom = bottom;
    return true;
  }
  if (bands.size() >= max_bands || spans.size() > max_spans - total)
    return fail(error, "region complexity limit exceeded");
  total += spans.size();
  bands.push_back({top, bottom, std::move(spans)});
  return true;
}

std::vector<int16_t> endpoints(const std::vector<Span>& spans) {
  std::vector<int16_t> result;
  result.reserve(spans.size() * 2);
  for (const auto& span : spans) {
    result.push_back(span.left);
    result.push_back(span.right);
  }
  return result;
}

std::vector<int16_t> xor_points(const std::vector<int16_t>& a,
                                const std::vector<int16_t>& b) {
  std::vector<int16_t> result;
  result.reserve(a.size() + b.size());
  std::set_symmetric_difference(a.begin(), a.end(), b.begin(), b.end(),
                                std::back_inserter(result));
  return result;
}

std::vector<Span> spans_from_points(const std::vector<int16_t>& points) {
  std::vector<Span> spans;
  spans.reserve(points.size() / 2);
  for (size_t i = 0; i < points.size(); i += 2)
    spans.push_back({points[i], points[i + 1]});
  return spans;
}

enum class Operation { Union, Intersection, Difference, ExclusiveOr };

std::vector<Span> combine_spans(const std::vector<Span>& a,
                                const std::vector<Span>& b, Operation operation) {
  const auto x = endpoints(a);
  const auto y = endpoints(b);
  size_t i = 0, j = 0;
  bool inside_a = false, inside_b = false, active = false;
  int16_t start = 0;
  std::vector<Span> result;
  while (i < x.size() || j < y.size()) {
    int value = i == x.size() ? y[j] : j == y.size() ? x[i] : std::min(x[i], y[j]);
    if (i < x.size() && x[i] == value) { inside_a = !inside_a; ++i; }
    if (j < y.size() && y[j] == value) { inside_b = !inside_b; ++j; }
    bool next;
    switch (operation) {
      case Operation::Union: next = inside_a || inside_b; break;
      case Operation::Intersection: next = inside_a && inside_b; break;
      case Operation::Difference: next = inside_a && !inside_b; break;
      case Operation::ExclusiveOr: next = inside_a != inside_b; break;
    }
    if (next && !active) start = static_cast<int16_t>(value);
    if (!next && active) result.push_back({start, static_cast<int16_t>(value)});
    active = next;
  }
  return result;
}

bool combine(const Region& a, const Region& b, Region& out, Operation operation,
             std::string* error) {
  const auto& aa = a.bands();
  const auto& bb = b.bands();
  std::vector<int16_t> ys;
  ys.reserve((aa.size() + bb.size()) * 2);
  for (const auto& band : aa) { ys.push_back(band.top); ys.push_back(band.bottom); }
  for (const auto& band : bb) { ys.push_back(band.top); ys.push_back(band.bottom); }
  std::sort(ys.begin(), ys.end());
  ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
  std::vector<Band> result;
  const std::vector<Span> empty;
  size_t i = 0, j = 0, total = 0;
  for (size_t k = 1; k < ys.size(); ++k) {
    int16_t top = ys[k - 1];
    while (i < aa.size() && aa[i].bottom <= top) ++i;
    while (j < bb.size() && bb[j].bottom <= top) ++j;
    const auto& as = i < aa.size() && aa[i].top <= top ? aa[i].spans : empty;
    const auto& bs = j < bb.size() && bb[j].top <= top ? bb[j].spans : empty;
    if (!append_band(result, top, ys[k], combine_spans(as, bs, operation), total, error))
      return false;
  }
  return make_region(result, out, error);
}

}  // namespace

bool make_region(std::span<const Band> bands, Region& out, std::string* error) {
  Region result;
  if (bands.size() > max_bands) return fail(error, "region complexity limit exceeded");
  size_t total = 0, input_spans = 0;
  bool first = true;
  int16_t previous_bottom = 0;
  for (const auto& band : bands) {
    if (band.top >= band.bottom || (!first && band.top < previous_bottom) ||
        band.spans.empty())
      return fail(error, "invalid or overlapping bands");
    if (band.spans.size() > max_spans - input_spans)
      return fail(error, "region complexity limit exceeded");
    input_spans += band.spans.size();
    std::vector<Span> spans;
    spans.reserve(band.spans.size());
    for (const auto& s : band.spans) {
      if (s.left >= s.right || (!spans.empty() && s.left < spans.back().right))
        return fail(error, "invalid or overlapping spans");
      if (!spans.empty() && s.left == spans.back().right) spans.back().right = s.right;
      else spans.push_back(s);
    }
    if (!append_band(result.bands_, band.top, band.bottom, std::move(spans), total, error))
      return false;
    first = false;
    previous_bottom = band.bottom;
  }
  out = std::move(result);
  if (error) error->clear();
  return true;
}

BitmapResult from_bitmap(uint16_t row_bytes, int16_t top, int16_t left,
                         int16_t bottom, int16_t right,
                         const std::function<bool(size_t, std::span<uint8_t>)>& read,
                         Region& out) {
  const int width = int(right) - left, height = int(bottom) - top;
  if ((row_bytes & 0xc000) || width < 0 || height < 0)
    return BitmapResult::invalid;
  if (!width || !height) {
    out = Region{};
    return BitmapResult::ok;
  }
  const size_t row_size = (size_t(width) + 7) / 8;
  if (row_bytes < row_size || !read) return BitmapResult::invalid;
  std::vector<uint8_t> row(row_size);
  std::vector<Band> bands;
  size_t total = 0;
  for (int y = 0; y < height; ++y) {
    if (!read(size_t(y) * row_bytes, row)) return BitmapResult::invalid;
    std::vector<Span> spans;
    int start = -1;
    for (int x = 0; x < width; ++x) {
      const bool set = (row[size_t(x) / 8] & (0x80u >> (x & 7))) != 0;
      if (set && start < 0) start = x;
      if (!set && start >= 0) {
        spans.push_back({static_cast<int16_t>(int(left) + start),
                         static_cast<int16_t>(int(left) + x)});
        start = -1;
      }
    }
    if (start >= 0)
      spans.push_back({static_cast<int16_t>(int(left) + start), right});
    if (!append_band(bands, static_cast<int16_t>(int(top) + y),
                     static_cast<int16_t>(int(top) + y + 1),
                     std::move(spans), total, nullptr))
      return BitmapResult::too_complex;
  }
  return make_region(bands, out) ? BitmapResult::ok : BitmapResult::too_complex;
}

bool decode(std::span<const uint8_t> bytes, Region& out, std::string* error) {
  if (bytes.size() < 10 || bytes.size() > max_wire_bytes || (bytes.size() & 1) ||
      word(bytes, 0) != bytes.size())
    return fail(error, "invalid region size");
  Bounds expected{coord(word(bytes, 2)), coord(word(bytes, 4)),
                  coord(word(bytes, 6)), coord(word(bytes, 8))};
  Region result;
  if (bytes.size() == 10) {
    if (expected.top < expected.bottom && expected.left < expected.right)
      result.bands_.push_back({expected.top, expected.bottom, {{expected.left, expected.right}}});
  } else {
    size_t pos = 10, total = 0;
    std::vector<int16_t> active;
    int previous_y = -32769;
    bool terminated = false;
    while (pos < bytes.size()) {
      int y = coord(word(bytes, pos));
      pos += 2;
      if (y == sentinel) { terminated = true; break; }
      if (y <= previous_y) return fail(error, "unordered transition rows");
      if (previous_y != -32769 && !active.empty()) {
        if (!append_band(result.bands_, static_cast<int16_t>(previous_y),
                         static_cast<int16_t>(y), spans_from_points(active), total, error))
          return false;
      }
      std::vector<int16_t> row;
      bool row_end = false;
      while (pos < bytes.size()) {
        int x = coord(word(bytes, pos));
        pos += 2;
        if (x == sentinel) { row_end = true; break; }
        if (!row.empty() && x <= row.back()) return fail(error, "unordered transition endpoints");
        row.push_back(static_cast<int16_t>(x));
      }
      if (!row_end || row.empty() || (row.size() & 1))
        return fail(error, "invalid transition row");
      active = xor_points(active, row);
      if (active.size() & 1) return fail(error, "invalid active endpoints");
      previous_y = y;
    }
    if (!terminated || pos != bytes.size() || !active.empty() || result.bands_.empty())
      return fail(error, "unterminated or empty complex region");
    Bounds actual = bounds(result.bands_);
    if (expected.top != actual.top || expected.left != actual.left ||
        expected.bottom != actual.bottom || expected.right != actual.right)
      return fail(error, "region bounds do not match transitions");
  }
  result.original_.assign(bytes.begin(), bytes.end());
  out = std::move(result);
  if (error) error->clear();
  return true;
}

bool encode(const Region& region, std::vector<uint8_t>& out, std::string* error) {
  if (!region.original_.empty()) {
    out = region.original_;
    if (error) error->clear();
    return true;
  }
  const auto& bands = region.bands_;
  Bounds b = bounds(bands);
  std::vector<uint8_t> bytes;
  put(bytes, 0);
  put(bytes, b.top); put(bytes, b.left); put(bytes, b.bottom); put(bytes, b.right);
  if (!(bands.empty() || (bands.size() == 1 && bands[0].spans.size() == 1))) {
    std::vector<int16_t> previous;
    auto emit = [&](int16_t y, const std::vector<int16_t>& current) {
      auto delta = xor_points(previous, current);
      if (delta.empty()) return true;
      if (y == sentinel || (!delta.empty() && delta.back() == sentinel) ||
          bytes.size() + 2 * (delta.size() + 2) + 2 > max_wire_bytes)
        return false;
      put(bytes, y);
      for (int16_t x : delta) put(bytes, x);
      put(bytes, sentinel);
      previous = current;
      return true;
    };
    for (size_t i = 0; i < bands.size(); ++i) {
      if (i && bands[i - 1].bottom < bands[i].top &&
          !emit(bands[i - 1].bottom, {}))
        return fail(error, "complex region is not representable");
      if (!emit(bands[i].top, endpoints(bands[i].spans)))
        return fail(error, "complex region is not representable");
    }
    if (!emit(bands.back().bottom, {}))
      return fail(error, "complex region is not representable");
    put(bytes, sentinel);
  }
  bytes[0] = static_cast<uint8_t>(bytes.size() >> 8);
  bytes[1] = static_cast<uint8_t>(bytes.size());
  out = std::move(bytes);
  if (error) error->clear();
  return true;
}

bool unite(const Region& a, const Region& b, Region& out, std::string* error) {
  return combine(a, b, out, Operation::Union, error);
}

bool intersect(const Region& a, const Region& b, Region& out, std::string* error) {
  return combine(a, b, out, Operation::Intersection, error);
}

bool subtract(const Region& a, const Region& b, Region& out, std::string* error) {
  return combine(a, b, out, Operation::Difference, error);
}

bool exclusive_or(const Region& a, const Region& b, Region& out, std::string* error) {
  return combine(a, b, out, Operation::ExclusiveOr, error);
}

bool offset(const Region& region, int16_t dh, int16_t dv, Region& out, std::string* error) {
  std::vector<uint8_t> bytes;
  if (!encode(region, bytes, error)) return false;
  const auto shift = [&](size_t pos, int delta, bool transition) {
    const int value = coord(word(bytes, pos)) + delta;
    if (value < -32768 || value > 32767 || (transition && value == sentinel))
      return false;
    bytes[pos] = static_cast<uint8_t>(static_cast<uint16_t>(value) >> 8);
    bytes[pos + 1] = static_cast<uint8_t>(value);
    return true;
  };
  for (size_t pos = 2; pos < 10; pos += 2)
    if (!shift(pos, pos == 2 || pos == 6 ? dv : dh, false))
      return fail(error, "offset region coordinate out of range");
  if (bytes.size() > 10) {
    size_t pos = 10;
    while (word(bytes, pos) != sentinel) {
      if (!shift(pos, dv, true)) return fail(error, "offset region coordinate out of range");
      pos += 2;
      while (word(bytes, pos) != sentinel) {
        if (!shift(pos, dh, true)) return fail(error, "offset region coordinate out of range");
        pos += 2;
      }
      pos += 2;
    }
  }
  return decode(bytes, out, error);
}

bool offset_pinned(const Region& region, int dh, int dv, Region& out, std::string* error) {
  const auto pin = [](int value) {
    return static_cast<int16_t>(std::clamp(value, -32768, sentinel - 1));
  };
  std::vector<Band> bands;
  for (const Band& band : region.bands()) {
    Band shifted{pin(band.top + dv), pin(band.bottom + dv), {}};
    if (shifted.top >= shifted.bottom) continue;
    for (const Span& span : band.spans) {
      const Span moved{pin(span.left + dh), pin(span.right + dh)};
      if (moved.left >= moved.right) continue;
      if (!shifted.spans.empty() && moved.left <= shifted.spans.back().right)
        shifted.spans.back().right = std::max(shifted.spans.back().right, moved.right);
      else
        shifted.spans.push_back(moved);
    }
    if (!shifted.spans.empty()) bands.push_back(std::move(shifted));
  }
  return make_region(bands, out, error);
}

bool contains_point(const Region& region, int16_t x, int16_t y) {
  for (const Band& band : region.bands()) {
    if (y < band.top) break;
    if (y >= band.bottom) continue;
    for (const Span& span : band.spans) {
      if (x < span.left) return false;
      if (x < span.right) return true;
    }
    return false;
  }
  return false;
}

bool intersects_rect(const Region& region, int16_t top, int16_t left,
                     int16_t bottom, int16_t right) {
  if (top >= bottom || left >= right) return false;
  for (const Band& band : region.bands()) {
    if (band.top >= bottom) break;
    if (band.bottom <= top) continue;
    for (const Span& span : band.spans) {
      if (span.left >= right) break;
      if (span.right > left) return true;
    }
  }
  return false;
}

}  // namespace classic_region
