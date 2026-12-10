#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

// Coordinates and bands describe half-open pixel intervals. A decoded region
// retains its original bytes so an unchanged region can be re-encoded exactly.
namespace classic_region {

struct Span {
  int16_t left, right;
  bool operator==(const Span&) const = default;
};

struct Band {
  int16_t top, bottom;
  std::vector<Span> spans;
  bool operator==(const Band&) const = default;
};

// Limits apply to normalized output as well as input. The wire size is a
// positive signed 16-bit byte count; 0x7fff is a complex-format sentinel.
inline constexpr size_t max_wire_bytes = 32766;
inline constexpr size_t max_bands = 16384;
inline constexpr size_t max_spans = 262144;

class Region {
 public:
  const std::vector<Band>& bands() const { return bands_; }

 private:
  std::vector<Band> bands_;
  std::vector<uint8_t> original_;
  friend bool make_region(std::span<const Band>, Region&, std::string*);
  friend bool decode(std::span<const uint8_t>, Region&, std::string*);
  friend bool encode(const Region&, std::vector<uint8_t>&, std::string*);
};

// Input bands must be ordered and non-overlapping, with ordered,
// non-overlapping nonempty spans. Touching spans/bands are normalized.
// All functions leave their output unchanged on failure. Error is optional.
bool make_region(std::span<const Band> bands, Region& out, std::string* error = nullptr);
enum class BitmapResult { ok, invalid, too_complex };
// Reader receives a byte offset from baseAddr and the bytes needed for one row.
BitmapResult from_bitmap(uint16_t row_bytes, int16_t top, int16_t left,
                         int16_t bottom, int16_t right,
                         const std::function<bool(size_t, std::span<uint8_t>)>& read,
                         Region& out);
// The byte span must contain exactly one complete region, without padding.
bool decode(std::span<const uint8_t> bytes, Region& out, std::string* error = nullptr);
// Newly constructed results use the 10-byte rectangle form where possible;
// otherwise encode XOR transition rows. A result may exceed the wire limit
// or use sentinel coordinates and therefore be unencodable.
bool encode(const Region& region, std::vector<uint8_t>& out, std::string* error = nullptr);
bool unite(const Region& a, const Region& b, Region& out, std::string* error = nullptr);
bool intersect(const Region& a, const Region& b, Region& out, std::string* error = nullptr);
bool subtract(const Region& a, const Region& b, Region& out, std::string* error = nullptr);
bool exclusive_or(const Region& a, const Region& b, Region& out, std::string* error = nullptr);
bool offset(const Region& region, int16_t dh, int16_t dv, Region& out,
            std::string* error = nullptr);
// Like offset, but coordinates leaving the 16-bit plane are pinned to its
// edge and the parts that become empty are dropped, so it does not fail
// because of the offset.
bool offset_pinned(const Region& region, int dh, int dv, Region& out,
                   std::string* error = nullptr);
bool contains_point(const Region& region, int16_t x, int16_t y);
bool intersects_rect(const Region& region, int16_t top, int16_t left,
                     int16_t bottom, int16_t right);

}  // namespace classic_region
