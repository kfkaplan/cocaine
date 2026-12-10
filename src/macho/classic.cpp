#include "macho/classic.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <cstring>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common.h"

namespace {
u16 be16(const u8* p) { return (u16)((u16)p[0] << 8 | p[1]); }
u32 be32(const u8* p) {
  return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

bool read_at(int fd, u64 offset, void* buffer, size_t size) {
  u8* bytes = static_cast<u8*>(buffer);
  while (size) {
    const ssize_t n = pread(fd, bytes, size, (off_t)offset);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    bytes += n;
    offset += (u64)n;
    size -= (size_t)n;
  }
  return true;
}
}

bool parse_classic_window_resource(std::span<const uint8_t> bytes,
                                   ClassicWindowResource& window, std::string& err) {
  err.clear();
  constexpr size_t title_offset = 18;
  if (bytes.size() <= title_offset || bytes[title_offset] > bytes.size() - title_offset - 1) {
    err = "truncated WIND resource";
    return false;
  }
  ClassicWindowResource parsed;
  for (size_t i = 0; i < parsed.bounds.size(); ++i)
    parsed.bounds[i] = std::bit_cast<int16_t>(be16(bytes.data() + i * 2));
  parsed.procedure = std::bit_cast<int16_t>(be16(bytes.data() + 8));
  parsed.visible = bytes[10] != 0;
  parsed.go_away = bytes[12] != 0;
  parsed.refcon = std::bit_cast<int32_t>(be32(bytes.data() + 14));
  parsed.title.assign(bytes.begin() + title_offset + 1,
                      bytes.begin() + title_offset + 1 + bytes[title_offset]);
  parsed.position = classic_resource_position(bytes, title_offset);
  window = std::move(parsed);
  return true;
}

uint16_t classic_resource_position(std::span<const uint8_t> bytes, size_t title_offset) {
  if (bytes.size() <= title_offset) return 0;
  size_t at = title_offset + 1 + bytes[title_offset];
  at += at & 1;
  return bytes.size() >= at + 2 ? be16(bytes.data() + at) : 0;
}

bool classic_window_titled(int16_t procedure) {
  // WDEF 0's dBoxProc, plainDBox and altDBoxProc variants have no title bar.
  return procedure < 1 || procedure > 3;
}

bool classic_auto_position(uint16_t position, std::array<int16_t, 4>& bounds,
                           const std::array<int16_t, 4>& screen, int menu_bar,
                           int title_height, const std::array<int16_t, 4>* parent) {
  // Codes are 0x000A plus a method in bits 11-12 (1 center, 2 alert position,
  // 3 stagger) and a reference in bits 13-15 (0x2000 main screen, 0x4000 the
  // parent window's screen, 0x8000 the parent window).
  if ((position & 0x07ff) != 0x000a) return false;
  const unsigned method = (position >> 11) & 3;
  if (method == 0 || !(position & 0xe000)) return false;
  const int width = bounds[3] - bounds[1], height = bounds[2] - bounds[0];
  if (width <= 0 || height <= 0) return false;
  const int screen_top = screen[0] + std::max(0, menu_bar);
  int top = screen_top, left = screen[1], bottom = screen[2], right = screen[3];
  if ((position & 0x8000) && parent) {
    top = (*parent)[0] - title_height;
    left = (*parent)[1];
    bottom = (*parent)[2];
    right = (*parent)[3];
  }
  const int frame_height = height + title_height;
  int new_left, new_top;
  if (method == 3) {
    // Stagger down and right from the front window, else from the top left.
    if (parent) {
      new_left = (*parent)[1] + 20;
      new_top = (*parent)[0] + 20;
    } else {
      new_left = left + 10;
      new_top = top + title_height + 10;
    }
  } else {
    new_left = left + (right - left - width) / 2;
    const int free = bottom - top - frame_height;
    new_top = top + title_height + (method == 1 ? free / 2 : free / 3);
  }
  // Keep the window on the screen where it fits.
  new_left = std::max<int>(screen[1], std::min(new_left, screen[3] - width));
  new_top = std::max(screen_top + title_height, std::min(new_top, screen[2] - height));
  if (new_left < INT16_MIN || new_left + width > INT16_MAX ||
      new_top < INT16_MIN || new_top + height > INT16_MAX)
    return false;
  bounds = {(int16_t)new_top, (int16_t)new_left, (int16_t)(new_top + height),
            (int16_t)(new_left + width)};
  return true;
}

ClassicForkKind inspect_classic_fork(int fd, std::string& err, std::vector<ClassicResource>* resources) {
  err.clear();
  if (resources) resources->clear();
  struct stat st;
  if (fstat(fd, &st) != 0) {
    err = std::string("cannot stat resource fork: ") + strerror(errno);
    return ClassicForkKind::Invalid;
  }
  if (st.st_size == 0) return ClassicForkKind::NoCode;
  std::array<u8, 16> header;
  if (st.st_size < (off_t)header.size() || !read_at(fd, 0, header.data(), header.size())) {
    err = "cannot read resource fork header";
    return ClassicForkKind::Invalid;
  }
  const u64 data_at = be32(header.data()), map_at = be32(header.data() + 4);
  const u64 data_len = be32(header.data() + 8), map_len = be32(header.data() + 12);
  if (data_at + data_len > (u64)st.st_size || map_at + map_len > (u64)st.st_size ||
      map_len < 30 || map_len > 16 * 1024 * 1024) {
    err = "invalid resource fork bounds";
    return ClassicForkKind::Invalid;
  }
  std::vector<u8> map((size_t)map_len);
  if (!read_at(fd, map_at, map.data(), map.size())) {
    err = "cannot read resource map";
    return ClassicForkKind::Invalid;
  }
  const size_t types = be16(map.data() + 24);
  const size_t names = be16(map.data() + 26);
  if (types > map.size() - 2) {
    err = "invalid resource type list";
    return ClassicForkKind::Invalid;
  }
  const u16 encoded_count = be16(map.data() + types);
  const size_t count = encoded_count == 0xffff ? 0 : (size_t)encoded_count + 1;
  if (count > (map.size() - types - 2) / 8) {
    err = "truncated resource type list";
    return ClassicForkKind::Invalid;
  }
  bool code_zero = false, code_segment = false;
  std::unordered_set<u16> code_ids;
  for (size_t i = 0; i < count; ++i) {
    const u8* type = map.data() + types + 2 + i * 8;
    const u32 resource_type = be32(type);
    const bool is_code = resource_type == 0x434f4445;
    if (!is_code && !resources) continue;
    const size_t n = (size_t)be16(type + 4) + 1;
    const size_t refs = types + be16(type + 6);
    if (refs > map.size() || n > (map.size() - refs) / 12) {
      err = "truncated resource list";
      return ClassicForkKind::Invalid;
    }
    for (size_t j = 0; j < n; ++j) {
      const u8* ref = map.data() + refs + j * 12;
      const u16 id = be16(ref);
      const u16 name_offset = be16(ref + 2);
      std::vector<u8> name;
      if (name_offset != 0xffff) {
        const size_t at = names + name_offset;
        if (at >= map.size()) {
          err = "invalid resource name offset";
          return ClassicForkKind::Invalid;
        }
        const size_t length = map[at];
        if (length > map.size() - at - 1) {
          err = "truncated resource name";
          return ClassicForkKind::Invalid;
        }
        if (resources) name.assign(map.begin() + at + 1, map.begin() + at + 1 + length);
      }
      const u64 offset = (u32)ref[5] << 16 | (u32)ref[6] << 8 | ref[7];
      if (offset + 4 > data_len) {
        err = "invalid resource offset";
        return ClassicForkKind::Invalid;
      }
      std::array<u8, 4> length;
      if (!read_at(fd, data_at + offset, length.data(), length.size())) {
        err = "cannot read resource length";
        return ClassicForkKind::Invalid;
      }
      const u32 size = be32(length.data());
      if (offset + 4 + size > data_len) {
        err = "truncated resource";
        return ClassicForkKind::Invalid;
      }
      // Resource Manager ID lookup selects the first matching reference, even
      // when the map contains duplicates; classify the code it would load.
      if (is_code && code_ids.insert(id).second) {
        if (id == 0 && size >= 16) code_zero = true;
        if (id > 0 && id < 0x8000 && size >= 4) code_segment = true;
      }
      if (resources)
        resources->push_back({id, data_at + offset + 4, size, ref[4], resource_type, std::move(name)});
    }
  }
  return code_zero && code_segment ? ClassicForkKind::M68kCode : ClassicForkKind::NoCode;
}
