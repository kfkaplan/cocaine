#include "kernel/classix_pef_validate.h"

#include <cstring>
#include <limits>
#include <vector>

namespace {
uint16_t be16(const uint8_t* p) { return uint16_t(p[0]) << 8 | p[1]; }
uint32_t be32(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
bool range(size_t start, size_t count, size_t size) {
  return start <= size && count <= size - start;
}

bool packed_data(const uint8_t* data, size_t size, size_t expected) {
  size_t in = 0, out = 0;
  auto number = [&](uint32_t& result) {
    result = 0;
    for (unsigned i = 0; i < 5; ++i) {
      if (in == size || result > (UINT32_MAX >> 7)) return false;
      const uint8_t byte = data[in++];
      result = (result << 7) | (byte & 127);
      if (!(byte & 128)) return true;
    }
    return false;
  };
  while (in < size && out < expected) {
    const uint8_t instruction = data[in++];
    const unsigned op = instruction >> 5;
    uint32_t arg = instruction & 31, extra = 0, repeat = 0;
    if (!arg && !number(arg)) return false;
    if (!arg) return false;
    uint64_t consumed = 0, produced = 0;
    switch (op) {
      case 0: produced = arg; break;
      case 1: consumed = produced = arg; break;
      case 2:
        if (!number(repeat)) return false;
        if (repeat > expected) return false;
        consumed = arg;
        produced = uint64_t(arg) * (uint64_t(repeat) + 1);
        break;
      case 3:
      case 4:
        if (!number(extra) || !number(repeat)) return false;
        if (repeat > expected) return false;
        consumed = uint64_t(extra) * repeat + (op == 3 ? arg : 0);
        produced = (uint64_t(arg) + extra) * repeat + arg;
        break;
      default: return false;
    }
    if (consumed > size - in || produced > expected - out) return false;
    in += static_cast<size_t>(consumed);
    out += static_cast<size_t>(produced);
  }
  return in == size && out == expected;
}

struct Section {
  uint32_t total, unpacked, packed, offset;
  uint8_t type;
};

bool relocate(const uint8_t* words, size_t count, size_t targetSize,
              const std::vector<Section>& sections, uint32_t imports) {
  uint64_t position = 0;
  uint64_t importIndex = 0;
  for (size_t i = 0; i < count; ++i) {
    const uint16_t word = be16(words + i * 2);
    const unsigned op = word >> 9;
    uint64_t advance = 0;
    if (op < 0x20) {
      advance = uint64_t((word >> 6) & 255) * 4 + uint64_t(word & 63) * 4;
    } else if (op == 0x20 || op == 0x21) {
      advance = uint64_t((word & 511) + 1) * 4;
    } else if (op == 0x22) {
      advance = uint64_t((word & 511) + 1) * 12;
    } else if (op == 0x23 || op == 0x24) {
      advance = uint64_t((word & 511) + 1) * 8;
    } else if (op == 0x25) {
      const uint32_t n = (word & 511) + 1;
      if (importIndex + n > imports) return false;
      importIndex += n;
      advance = uint64_t(n) * 4;
    } else if (op >= 0x30 && op <= 0x33) {
      const unsigned sub = (word >> 9) & 15, index = word & 511;
      if (sub == 0) {
        if (index >= imports) return false;
        importIndex = index + 1;
        advance = 4;
      } else {
        if (sub > 3 || index >= sections.size() || sections[index].type == 4)
          return false;
        if (sub == 3) advance = 4;
      }
    } else if (op >= 0x40 && op <= 0x47) {
      advance = (word & 4095) + 1;
    } else {
      return false;
    }
    position += advance;
    if (position > targetSize) return false;
  }
  return true;
}
}  // namespace

bool classix_validate_memory_pef(const uint8_t* data, size_t size,
                                std::vector<std::string>& librariesOut, std::string& error) {
  auto fail = [&](const char* reason) {
    error = reason;
    return false;
  };
  error.clear();
  librariesOut.clear();
  if (!data || size < 40 || std::memcmp(data, "Joy!peffpwpc", 12) || be32(data + 12) != 1)
    return fail("not a PowerPC PEF container");
  const size_t count = be16(data + 32), instantiated = be16(data + 34);
  if (!count || instantiated > count || !range(40, count * 28, size))
    return fail("invalid PEF section table");
  std::vector<Section> sections;
  sections.reserve(count);
  size_t loader = size, loaderSize = 0;
  const size_t names = 40 + instantiated * 28;
  for (size_t i = 0; i < count; ++i) {
    const uint8_t* h = data + 40 + i * 28;
    const uint32_t name = be32(h), total = be32(h + 8), unpacked = be32(h + 12);
    const uint32_t packed = be32(h + 16), offset = be32(h + 20);
    const uint8_t type = h[24];
    if (name != UINT32_MAX &&
        (!range(names, name, size) || names + name >= size ||
         !std::memchr(data + names + name, 0, size - names - name)))
      return fail("invalid PEF section name");
    if (!range(offset, packed, size)) return fail("truncated PEF section");
    if (type == 4) {
      if (loader != size || packed < 56) return fail("invalid PEF loader section");
      loader = offset;
      loaderSize = packed;
    } else {
      if (type != 0 && type != 1 && type != 2 && type != 3 && type != 6)
        return fail("unsupported PEF section type");
      if (unpacked > total || (type != 2 && packed != unpacked))
        return fail("invalid PEF section sizes");
      if (type == 2 && !packed_data(data + offset, packed, unpacked))
        return fail("invalid PEF packed section");
    }
    sections.push_back({total, unpacked, packed, offset, type});
  }
  if (loader == size) return fail("missing PEF loader");
  const uint8_t* h = data + loader;
  for (size_t i = 0; i < 3; ++i) {
    const uint32_t section = be32(h + 8 * i), offset = be32(h + 8 * i + 4);
    if (section != UINT32_MAX &&
        (section >= count || sections[section].type == 4 ||
         !range(offset, 8, sections[section].total)))
      return fail("invalid PEF entry point");
  }
  const uint32_t libraries = be32(h + 24), imports = be32(h + 28);
  const uint32_t relocations = be32(h + 32), relocOffset = be32(h + 36);
  const uint32_t strings = be32(h + 40), hash = be32(h + 44);
  const uint32_t power = be32(h + 48), exports = be32(h + 52);
  if (relocations && (count < 2 || sections[0].type == 4 || sections[1].type == 4))
    return fail("invalid PEF relocation sections");
  const uint64_t relocationBytes = uint64_t(relocations) * 12;
  if (relocOffset < 56 || relocationBytes > relocOffset - 56 || relocOffset > loaderSize ||
      strings > loaderSize || power > 20)
    return fail("invalid PEF loader offsets");
  const uint64_t importsEnd = 56 + uint64_t(libraries) * 24 + uint64_t(imports) * 4;
  if (importsEnd > relocOffset - relocationBytes)
    return fail("invalid PEF import table");
  const size_t symbols = 56 + size_t(libraries) * 24;
  std::vector<bool> assigned(imports, false);
  auto readName = [&](uint32_t offset, std::string& name) {
    if (!range(strings, offset, loaderSize) || strings + offset >= loaderSize) return false;
    const char* begin = reinterpret_cast<const char*>(h + strings + offset);
    const void* end = std::memchr(begin, 0, loaderSize - strings - offset);
    if (!end) return false;
    name.assign(begin, static_cast<const char*>(end));
    return true;
  };
  for (size_t i = 0; i < libraries; ++i) {
    const uint8_t* lib = h + 56 + i * 24;
    std::string name;
    if (!readName(be32(lib), name)) return fail("invalid PEF library name");
    const uint32_t n = be32(lib + 12), first = be32(lib + 16);
    if (uint64_t(first) + n > imports) return fail("invalid PEF library imports");
    for (size_t j = first; j < uint64_t(first) + n; ++j) {
      std::string symbol;
      if (assigned[j] || !readName(be32(h + symbols + j * 4) & 0xffffff, symbol))
        return fail("invalid PEF imported symbol");
      assigned[j] = true;
    }
    librariesOut.push_back(std::move(name));
  }
  for (bool present : assigned)
    if (!present) return fail("unassigned PEF imported symbol");
  const uint64_t hashSize = (uint64_t{1} << power) * 4;
  const uint64_t exportSize = uint64_t(exports) * 14;
  if (uint64_t(hash) + hashSize + exportSize > loaderSize)
    return fail("invalid PEF export table");
  const size_t keys = hash + static_cast<size_t>(hashSize);
  const size_t entries = keys + size_t(exports) * 4;
  for (size_t i = 0; i < exports; ++i) {
    const uint8_t* e = h + entries + i * 10;
    const uint32_t name = be32(e) & 0xffffff, length = be32(h + keys + i * 4) >> 16;
    const int16_t section = static_cast<int16_t>(be16(e + 8));
    if (!range(strings, name, loaderSize) ||
        !range(strings + name, length, loaderSize) ||
        section < 0 || size_t(section) >= count || sections[section].type == 4 ||
        be32(e + 4) >= sections[section].total)
      return fail("invalid or unsupported PEF export");
  }
  const size_t headers = relocOffset - static_cast<size_t>(relocationBytes);
  for (size_t i = 0; i < relocations; ++i) {
    const uint8_t* r = h + headers + i * 12;
    const uint16_t target = be16(r);
    const uint32_t words = be32(r + 4), first = be32(r + 8);
    if (target >= count || sections[target].type == 4 ||
        uint64_t(relocOffset) + first + uint64_t(words) * 2 > loaderSize ||
        !relocate(h + relocOffset + first, words, sections[target].total, sections, imports))
      return fail("invalid or unsupported PEF relocation");
  }
  return true;
}
