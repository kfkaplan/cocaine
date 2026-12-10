#pragma once

#include <cstdint>
#include <functional>

namespace classic68k_sane {

struct Memory {
  std::function<bool(uint32_t, uint32_t)> valid;
  std::function<uint16_t(uint32_t)> read16;
  std::function<uint32_t(uint32_t)> read32;
  std::function<void(uint32_t, uint16_t)> write16;
  std::function<void(uint32_t, uint32_t)> write32;
  std::function<uint8_t(uint32_t)> read8;
};

class Manager {
 public:
  Manager() = default;
  explicit Manager(Memory memory);
  bool execute(uint32_t stack);
  uint16_t environment() const { return environment_; }

 private:
  Memory memory_;
  uint16_t environment_ = 0;
};

}  // namespace classic68k_sane
