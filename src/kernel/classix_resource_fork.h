#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

inline bool classix_valid_resource_fork(const std::vector<uint8_t>& bytes) {
  const auto contains = [](size_t offset, size_t count, size_t size) {
    return offset <= size && count <= size - offset;
  };
  const auto read16 = [&](size_t offset) {
    return static_cast<uint16_t>((uint16_t{bytes[offset]} << 8) | bytes[offset + 1]);
  };
  const auto read32 = [&](size_t offset) {
    return (uint32_t{bytes[offset]} << 24) | (uint32_t{bytes[offset + 1]} << 16) |
        (uint32_t{bytes[offset + 2]} << 8) | bytes[offset + 3];
  };
  if (bytes.size() < 256) return false;
  const size_t data = read32(0), map = read32(4);
  const size_t dataSize = read32(8), mapSize = read32(12);
  if (!contains(data, dataSize, bytes.size()) ||
      !contains(map, mapSize, bytes.size()) || mapSize < 30)
    return false;
  const size_t typeOffset = read16(map + 24), nameOffset = read16(map + 26);
  if (!contains(typeOffset, 2, mapSize) || nameOffset > mapSize) return false;
  const size_t typeList = map + typeOffset;
  const uint16_t encodedTypes = read16(typeList);
  const size_t typeCount = encodedTypes == 0xffff ? 0 : size_t{encodedTypes} + 1;
  if (!contains(typeOffset + 2, typeCount * 8, mapSize)) return false;
  for (size_t type = 0; type < typeCount; ++type) {
    const size_t entry = typeList + 2 + type * 8;
    const size_t count = size_t{read16(entry + 4)} + 1;
    const size_t refsOffset = typeOffset + read16(entry + 6);
    if (!contains(refsOffset, count * 12, mapSize)) return false;
    for (size_t index = 0; index < count; ++index) {
      const size_t ref = map + refsOffset + index * 12;
      const uint16_t name = read16(ref + 2);
      if (name != 0xffff) {
        const size_t namePosition = nameOffset + name;
        if (!contains(namePosition, 1, mapSize) ||
            !contains(namePosition + 1, bytes[map + namePosition], mapSize))
          return false;
      }
      const size_t resourceOffset = (size_t{bytes[ref + 5]} << 16) |
          (size_t{bytes[ref + 6]} << 8) | bytes[ref + 7];
      if (!contains(resourceOffset, 4, dataSize)) return false;
      const size_t length = read32(data + resourceOffset);
      if (!contains(resourceOffset + 4, length, dataSize)) return false;
    }
  }
  return true;
}
