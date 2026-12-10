#include "kernel/classic_region.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <random>
#include <string>
#include <vector>

using namespace classic_region;

namespace {

void word(std::vector<uint8_t>& v, int n) {
  auto w = static_cast<uint16_t>(n);
  v.push_back(static_cast<uint8_t>(w >> 8));
  v.push_back(static_cast<uint8_t>(w));
}

std::vector<uint8_t> wire(int top, int left, int bottom, int right,
                          std::initializer_list<int> data = {}) {
  std::vector<uint8_t> bytes;
  word(bytes, 10 + data.size() * 2);
  word(bytes, top); word(bytes, left); word(bytes, bottom); word(bytes, right);
  for (int n : data) word(bytes, n);
  return bytes;
}

Region make(std::initializer_list<Band> bands) {
  Region region;
  std::string error;
  assert(make_region(std::span<const Band>(bands.begin(), bands.size()), region, &error));
  return region;
}

bool contains(const Region& r, int x, int y) {
  for (const auto& band : r.bands())
    if (y >= band.top && y < band.bottom)
      for (const auto& span : band.spans)
        if (x >= span.left && x < span.right) return true;
  return false;
}

void round_trip(const Region& r) {
  std::vector<uint8_t> bytes, again;
  std::string error;
  assert(encode(r, bytes, &error));
  Region decoded;
  assert(decode(bytes, decoded, &error));
  assert(decoded.bands() == r.bands());
  assert(encode(decoded, again, &error));
  assert(bytes == again);
}

void must_reject(const std::vector<uint8_t>& bytes) {
  Region r = make({{0, 1, {{0, 1}}}});
  const auto before = r.bands();
  std::string error;
  assert(!decode(bytes, r, &error));
  assert(!error.empty());
  assert(r.bands() == before);
}

void test_wire() {
  auto rect = wire(-9, -12, 4, 17);
  Region r;
  std::string error;
  assert(decode(rect, r, &error));
  assert(r.bands() == make({{-9, 4, {{-12, 17}}}}).bands());
  std::vector<uint8_t> encoded;
  assert(encode(r, encoded));
  assert(encoded == rect);
  assert(encode(make({{-9, 4, {{-12, 17}}}}), encoded));
  assert(encoded == rect);

  auto empty = wire(1, 2, 1, 9);
  assert(decode(empty, r));
  assert(r.bands().empty());
  assert(encode(r, encoded) && encoded == empty);
  assert(encode(Region{}, encoded) && encoded == wire(0, 0, 0, 0));

  constexpr int stop = 32767;
  auto hole = wire(-5, -4, 5, 6, {
      -5, -4, 6, stop,
      -2, -1, 3, stop,
       2, -1, 3, stop,
       5, -4, 6, stop, stop});
  assert(decode(hole, r, &error));
  assert(r.bands() == make({{-5, -2, {{-4, 6}}},
                            {-2, 2, {{-4, -1}, {3, 6}}},
                            {2, 5, {{-4, 6}}}}).bands());
  assert(!contains(r, 0, 0) && contains(r, -2, 0));
  assert(encode(r, encoded) && encoded == hole);
  Region constructed = make({{-5, -2, {{-4, 6}}},
                              {-2, 2, {{-4, -1}, {3, 6}}},
                              {2, 5, {{-4, 6}}}});
  assert(encode(constructed, encoded) && encoded == hole);
  round_trip(constructed);

  auto changing_edge = wire(0, 0, 4, 5, {
      0, 0, 5, stop, 2, 3, 5, stop, 4, 0, 3, stop, stop});
  assert(decode(changing_edge, r));
  assert(r.bands() == make({{0, 2, {{0, 5}}}, {2, 4, {{0, 3}}}}).bands());
  assert(encode(r, encoded) && encoded == changing_edge);
  Region separated = make({{-3, -2, {{-5, -4}}}, {2, 3, {{4, 5}}}});
  round_trip(separated);

  // Complex rectangle is valid but must retain its wire representation.
  auto long_rect = wire(0, 0, 2, 3, {0, 0, 3, stop, 2, 0, 3, stop, stop});
  assert(decode(long_rect, r));
  assert(encode(r, encoded) && encoded == long_rect);
  Region normalized = make({{0, 1, {{0, 1}, {1, 3}}}, {1, 2, {{0, 3}}}});
  assert(normalized.bands() == make({{0, 2, {{0, 3}}}}).bands());
  assert(encode(normalized, encoded) && encoded == wire(0, 0, 2, 3));
}

void test_malformed() {
  constexpr int s = 32767;
  auto good = wire(0, 0, 4, 5, {0, 0, 5, s, 4, 0, 5, s, s});
  for (size_t n = 0; n < good.size(); ++n)
    must_reject(std::vector<uint8_t>(good.begin(), good.begin() + n));
  auto bad = good;
  bad[1] -= 2; must_reject(bad);
  bad = good; bad.push_back(0); bad.push_back(0); must_reject(bad);
  bad = good; bad[0] = 0x80; must_reject(bad);
  must_reject(wire(0, 0, 4, 5, {0, 0, 5, s, 4, 0, 5, s}));
  must_reject(wire(0, 0, 4, 5, {0, 0, 5, s, s}));
  must_reject(wire(0, 0, 4, 5, {0, 0, s, 4, 0, 5, s, s}));
  must_reject(wire(0, 0, 4, 5, {0, 0, 2, 5, s, 4, 0, 5, s, s}));
  must_reject(wire(0, 0, 4, 5, {0, 0, 5, 5, 6, s, 4, 0, 6, s, s}));
  must_reject(wire(0, 0, 4, 5, {0, 5, 0, s, 4, 0, 5, s, s}));
  must_reject(wire(0, 0, 4, 5, {0, s, s}));
  must_reject(wire(0, 0, 4, 5, {0, 0, 5, s, 0, 0, 5, s, s}));
  must_reject(wire(0, 0, 4, 6, {0, 0, 5, s, 4, 0, 5, s, s}));
  must_reject(wire(0, 0, 4, 5, {0, 0, 5, s, 4, 0, 5, s, s, s}));
  must_reject(wire(0, 0, 0, 0, {s}));

  Region out = make({{0, 1, {{0, 1}}}});
  const auto before = out.bands();
  std::vector<Band> invalid{{0, 2, {{0, 2}, {1, 3}}}};
  assert(!make_region(invalid, out));
  assert(out.bands() == before);
  invalid = {{0, 2, {{0, 2}}}, {1, 3, {{0, 2}}}};
  assert(!make_region(invalid, out));
  invalid = {{0, 1, {}}};
  assert(!make_region(invalid, out));
  must_reject(std::vector<uint8_t>(max_wire_bytes + 2));
}

void test_operations() {
  Region a = make({{-2, 3, {{-3, 2}}}});
  Region b = make({{0, 5, {{0, 4}}}});
  Region u, i, d, x;
  assert(unite(a, b, u));
  assert(intersect(a, b, i));
  assert(subtract(a, b, d));
  assert(exclusive_or(a, b, x));
  assert(u.bands() == make({{-2, 0, {{-3, 2}}}, {0, 3, {{-3, 4}}},
                            {3, 5, {{0, 4}}}}).bands());
  assert(i.bands() == make({{0, 3, {{0, 2}}}}).bands());
  assert(d.bands() == make({{-2, 0, {{-3, 2}}}, {0, 3, {{-3, 0}}}}).bands());
  assert(x.bands() == make({{-2, 0, {{-3, 2}}}, {0, 3, {{-3, 0}, {2, 4}}},
                            {3, 5, {{0, 4}}}}).bands());
  round_trip(u); round_trip(i); round_trip(d); round_trip(x);
  Region disjoint = make({{0, 5, {{6, 8}}}});
  assert(intersect(a, disjoint, i) && i.bands().empty());
  assert(unite(a, disjoint, u));
  round_trip(u);
  assert(unite(a, b, a));
  assert(a.bands() == make({{-2, 0, {{-3, 2}}}, {0, 3, {{-3, 4}}},
                            {3, 5, {{0, 4}}}}).bands());
  assert(subtract(a, b, a) && a.bands() == d.bands());
  assert(exclusive_or(b, b, b) && b.bands().empty());
}

void test_offset_and_queries() {
  Region r = make({{0, 3, {{0, 4}}}, {3, 5, {{0, 1}, {3, 4}}}});
  assert(offset(r, -2, 4, r));
  assert(r.bands() == make({{4, 7, {{-2, 2}}}, {7, 9, {{-2, -1}, {1, 2}}}}).bands());
  assert(contains_point(r, -2, 4));
  assert(!contains_point(r, -1, 7));
  assert(!contains_point(r, 2, 6));
  assert(intersects_rect(r, 7, -1, 8, 2));
  assert(!intersects_rect(r, 7, -1, 8, 1));
  assert(!intersects_rect(r, 9, -2, 10, 2));
  assert(!intersects_rect(r, 7, 2, 8, 1));
  round_trip(r);

  Region empty;
  assert(decode(wire(1, 2, 1, 9), empty));
  assert(offset(empty, 3, -1, empty));
  std::vector<uint8_t> bytes;
  assert(encode(empty, bytes) && bytes == wire(0, 5, 0, 12));
  Region extreme = make({{32766, 32767, {{0, 1}}}});
  const auto before = extreme.bands();
  std::string error;
  assert(!offset(extreme, 0, 1, extreme, &error));
  assert(!error.empty() && extreme.bands() == before);
  Region complex = make({{0, 1, {{0, 1}, {2, 3}}}});
  assert(!offset(complex, 32764, 0, extreme, &error));
  assert(extreme.bands() == before);

  Region pinned;
  assert(offset_pinned(complex, 32764, 0, pinned));
  assert(pinned.bands() == make({{0, 1, {{32764, 32765}}}}).bands());
  assert(offset_pinned(complex, 32766, 0, pinned) && pinned.bands().empty());
  assert(offset_pinned(r, -32768, 32767, pinned) && pinned.bands().empty());
  assert(offset_pinned(r, -2, -4, pinned) && pinned.bands() == make({{0, 3, {{-4, 0}}}, {3, 5, {{-4, -3}, {-1, 0}}}}).bands());
}

void test_limits() {
  Region r;
  std::vector<Band> too_many(max_bands + 1);
  assert(!make_region(too_many, r));
  std::vector<Band> dense{{0, 1, {}}};
  for (int x = -18000; x < 18000; x += 2)
    dense[0].spans.push_back({static_cast<int16_t>(x), static_cast<int16_t>(x + 1)});
  assert(make_region(dense, r));
  std::vector<uint8_t> output{42};
  assert(!encode(r, output) && output == std::vector<uint8_t>{42});
  r = make({{0, 1, {{0, 1}, {2, 32767}}}});
  assert(!encode(r, output) && output == std::vector<uint8_t>{42});
  r = make({{0, 32767, {{0, 1}, {2, 3}}}});
  assert(!encode(r, output));
  r = make({{-32768, 32767, {{-32768, 32767}}}});
  round_trip(r);

  // A small wire image can expand to far more spans than its input words.
  std::vector<uint8_t> bytes(10);
  word(bytes, 0);
  for (int x = 0; x < 4000; x += 2) { word(bytes, x); word(bytes, x + 1); }
  word(bytes, 32767);
  for (int y = 1; y < 150; ++y) {
    word(bytes, y); word(bytes, 4000); word(bytes, 4001); word(bytes, 32767);
  }
  word(bytes, 32767);
  bytes[0] = static_cast<uint8_t>(bytes.size() >> 8);
  bytes[1] = static_cast<uint8_t>(bytes.size());
  std::string error;
  assert(!decode(bytes, r, &error));
  assert(error == "region complexity limit exceeded");

  std::vector<Band> vertical{{0, 600, {}}}, horizontal;
  for (int x = 0; x < 2000; x += 2)
    vertical[0].spans.push_back({static_cast<int16_t>(x), static_cast<int16_t>(x + 1)});
  for (int y = 0; y < 600; y += 2)
    horizontal.push_back({static_cast<int16_t>(y), static_cast<int16_t>(y + 1), {{0, 2000}}});
  Region v, h, dest = make({{0, 1, {{0, 1}}}});
  assert(make_region(vertical, v) && make_region(horizontal, h));
  auto before = dest.bands();
  assert(!intersect(v, h, dest, &error));
  assert(error == "region complexity limit exceeded" && dest.bands() == before);
}

void test_bitmap() {
  const std::vector<uint8_t> pixels{
      0x91, 0x7f, 0xee,  // 10010001 0, with padding bits and bytes
      0x91, 0x00, 0xee,
      0x60, 0x80, 0xee,
      0x00, 0x00, 0xee};
  auto reader = [&](size_t offset, std::span<uint8_t> row) {
    if (offset > pixels.size() || row.size() > pixels.size() - offset) return false;
    std::copy_n(pixels.begin() + offset, row.size(), row.begin());
    return true;
  };
  Region result;
  assert(from_bitmap(3, -3, -5, 1, 4, reader, result) == BitmapResult::ok);
  assert(result.bands() == make({{-3, -1, {{-5, -4}, {-2, -1}, {2, 3}}},
                                 {-1, 0, {{-4, -2}, {3, 4}}}}).bands());
  round_trip(result);

  const auto before = result.bands();
  assert(from_bitmap(1, 0, 0, 1, 9, reader, result) == BitmapResult::invalid);
  assert(from_bitmap(0x8003, 0, 0, 1, 9, reader, result) == BitmapResult::invalid);
  assert(from_bitmap(0x4003, 0, 0, 1, 9, reader, result) == BitmapResult::invalid);
  assert(from_bitmap(3, 1, 0, 0, 9, reader, result) == BitmapResult::invalid);
  assert(from_bitmap(3, 0, 0, 5, 9, reader, result) == BitmapResult::invalid);
  assert(result.bands() == before);
  assert(from_bitmap(0, 0, 0, 0, 9, {}, result) == BitmapResult::ok);
  assert(result.bands().empty());
  assert(from_bitmap(2, 4, 6, 6, 15,
                     [](size_t, std::span<uint8_t> row) {
                       row[0] = 0xff; row[1] = 0xff; return true;
                     }, result) == BitmapResult::ok);
  std::vector<uint8_t> encoded;
  assert(encode(result, encoded) && encoded == wire(4, 6, 6, 15));
  assert(from_bitmap(1, 32766, -32768, 32767, -32767,
                     [](size_t, std::span<uint8_t> row) { row[0] = 0x80; return true; },
                     result) == BitmapResult::ok);
  round_trip(result);

  assert(from_bitmap(4096, 0, 0, 1, 32766,
                     [](size_t, std::span<uint8_t> row) {
                       std::fill(row.begin(), row.end(), 0xaa); return true;
                     }, result) == BitmapResult::ok);
  assert(!encode(result, encoded));
  result = make({{0, 1, {{0, 1}}}});
  const auto unchanged = result.bands();
  assert(from_bitmap(1, -32768, 0, 32767, 1,
                     [](size_t offset, std::span<uint8_t> row) {
                       row[0] = (offset & 1) ? 0 : 0x80;
                       return true;
                     }, result) == BitmapResult::too_complex);
  assert(result.bands() == unchanged);
}

Region random_region(std::mt19937& rng) {
  std::vector<Band> rows;
  for (int y = -5; y < 5; ++y) {
    std::vector<Span> spans;
    for (int x = -5; x < 5;) {
      if (!(rng() & 1)) { ++x; continue; }
      int start = x++;
      while (x < 5 && (rng() & 1)) ++x;
      spans.push_back({static_cast<int16_t>(start), static_cast<int16_t>(x)});
    }
    if (!spans.empty()) rows.push_back({static_cast<int16_t>(y), static_cast<int16_t>(y + 1), spans});
  }
  Region r;
  assert(make_region(rows, r));
  return r;
}

void test_random() {
  std::mt19937 rng(1701);
  for (int n = 0; n < 300; ++n) {
    Region a = random_region(rng), b = random_region(rng), u, i, d, z;
    assert(unite(a, b, u) && intersect(a, b, i) &&
           subtract(a, b, d) && exclusive_or(a, b, z));
    for (int y = -6; y <= 5; ++y)
      for (int x = -6; x <= 5; ++x) {
        assert(contains(u, x, y) == (contains(a, x, y) || contains(b, x, y)));
        assert(contains(i, x, y) == (contains(a, x, y) && contains(b, x, y)));
        assert(contains(d, x, y) == (contains(a, x, y) && !contains(b, x, y)));
        assert(contains(z, x, y) == (contains(a, x, y) != contains(b, x, y)));
      }
    round_trip(a); round_trip(b); round_trip(u); round_trip(i); round_trip(d); round_trip(z);
  }

  // Mutated inputs that happen to be valid must retain both bytes and geometry.
  auto seed = wire(-5, -4, 5, 6, {
      -5, -4, 6, 32767, -2, -1, 3, 32767,
      2, -1, 3, 32767, 5, -4, 6, 32767, 32767});
  for (int n = 0; n < 3000; ++n) {
    auto mutated = seed;
    for (unsigned j = 0, count = 1 + rng() % 4; j < count; ++j)
      mutated[rng() % mutated.size()] = static_cast<uint8_t>(rng());
    Region r;
    if (decode(mutated, r)) {
      std::vector<uint8_t> encoded;
      assert(encode(r, encoded) && encoded == mutated);
      round_trip(r);
    }
  }
}

}  // namespace

int main() {
  test_wire();
  test_malformed();
  test_operations();
  test_offset_and_queries();
  test_limits();
  test_bitmap();
  test_random();
  std::cout << "classic-region tests passed\n";
}
