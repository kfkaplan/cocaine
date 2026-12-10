#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

enum class ClassicForkKind { NoCode, M68kCode, Invalid };

struct ClassicResource {
  uint16_t id;
  uint64_t offset;
  uint32_t size;
  uint8_t attributes = 0;
  uint32_t type = 0x434f4445;
  std::vector<uint8_t> name{};
};

struct ClassicWindowResource {
  std::array<int16_t, 4> bounds{};
  int16_t procedure = 0;
  bool visible = false;
  bool go_away = false;
  int32_t refcon = 0;
  std::vector<uint8_t> title;
  uint16_t position = 0;
};

// Decode a WIND resource. On failure, window is left unchanged.
bool parse_classic_window_resource(std::span<const uint8_t> bytes,
                                   ClassicWindowResource& window, std::string& err);

// The System 7 positioning word that follows the title of a WIND (title at
// offset 18) or DLOG (title at 20); 0 (noAutoCenter) when the resource
// predates it.
uint16_t classic_resource_position(std::span<const uint8_t> bytes, size_t title_offset);

// Whether a window definition ID draws a title bar above the content.
bool classic_window_titled(int16_t procedure);

// Moves bounds (top, left, bottom, right of a window's content, in global
// coordinates) as the Window Manager does for a positioning word: centered,
// alert position (a third of the free space above) or staggered, on the main
// screen or relative to parent (the front window's content, may be null).
// Returns false, leaving bounds alone, for noAutoCenter and unknown words.
bool classic_auto_position(uint16_t position, std::array<int16_t, 4>& bounds,
                           const std::array<int16_t, 4>& screen, int menu_bar,
                           int title_height, const std::array<int16_t, 4>* parent);

// Inspect an already-opened resource fork. Invalid data and I/O errors include
// a diagnostic in err; a valid fork without 68k code returns NoCode. Resource
// references, including duplicate type/ID pairs, are returned in map order.
ClassicForkKind inspect_classic_fork(int fd, std::string& err,
                                     std::vector<ClassicResource>* resources = nullptr);
