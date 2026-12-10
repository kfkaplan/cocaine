#include "kernel/classic68k_sane.h"

#include <array>
#include <cfenv>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "m68k.h"
#include "m68kcpu.h"

namespace {

class Memory {
 public:
  bool valid(uint32_t address, uint32_t size) {
    return static_cast<uint64_t>(address) + size <= bytes_.size();
  }
  uint16_t read16(uint32_t address) {
    return static_cast<uint16_t>(bytes_[address]) << 8 | bytes_[address + 1];
  }
  uint32_t read32(uint32_t address) {
    return static_cast<uint32_t>(read16(address)) << 16 | read16(address + 2);
  }
  uint8_t read8(uint32_t address) { return bytes_[address]; }
  void write8(uint32_t address, uint8_t value) { bytes_[address] = value; }
  void write16(uint32_t address, uint16_t value) {
    bytes_[address] = static_cast<uint8_t>(value >> 8);
    bytes_[address + 1] = static_cast<uint8_t>(value);
  }
  void write32(uint32_t address, uint32_t value) {
    write16(address, static_cast<uint16_t>(value >> 16));
    write16(address + 2, static_cast<uint16_t>(value));
  }

 private:
  std::array<uint8_t, 0x10000> bytes_{};
};

}  // namespace

extern "C" unsigned int m68k_read_memory_8(unsigned int) { return 0; }
extern "C" unsigned int m68k_read_memory_16(unsigned int) { return 0; }
extern "C" unsigned int m68k_read_memory_32(unsigned int) { return 0; }
extern "C" void m68k_write_memory_8(unsigned int, unsigned int) {}
extern "C" void m68k_write_memory_16(unsigned int, unsigned int) {}
extern "C" void m68k_write_memory_32(unsigned int, unsigned int) {}

int main() {
  Memory memory;
  classic68k_sane::Manager manager({
      [&](uint32_t address, uint32_t size) { return memory.valid(address, size); },
      [&](uint32_t address) { return memory.read16(address); },
      [&](uint32_t address) { return memory.read32(address); },
      [&](uint32_t address, uint16_t value) { memory.write16(address, value); },
      [&](uint32_t address, uint32_t value) { memory.write32(address, value); },
      [&](uint32_t address) { return memory.read8(address); },
  });
  m68k_init();
  m68k_set_reg(M68K_REG_SP, 0x8000);

  constexpr uint32_t stack = 0x4000;
  constexpr uint32_t source = 0x1000;
  constexpr uint32_t destination = 0x1100;
  memory.write16(source, 0x2000);
  memory.write16(stack, 1);
  memory.write32(stack + 2, source);
  if (!manager.execute(stack) || manager.environment() != 0x2000 ||
      m68k_get_reg(nullptr, M68K_REG_SP) != stack + 6)
    return 1;

  memory.write16(stack, 3);
  memory.write32(stack + 2, destination);
  if (!manager.execute(stack) || memory.read16(destination) != 0x2000)
    return 2;

  memory.write32(source, 0x40080000);
  memory.write32(source + 4, 0);
  memory.write16(stack, 0x080e);
  memory.write32(stack + 2, destination);
  memory.write32(stack + 6, source);
  if (!manager.execute(stack) || memory.read16(destination) != 0x4000 ||
      memory.read32(destination + 2) != 0xc0000000 ||
      memory.read32(destination + 6) != 0)
    return 3;

  memory.write16(stack, 0x001e);
  if (manager.execute(stack))
    return 4;

  auto set_decimal = [&](bool negative, int16_t exponent, const char* digits) {
    memory.write8(source, negative ? 1 : 0);
    memory.write8(source + 1, 0);
    memory.write16(source + 2, static_cast<uint16_t>(exponent));
    const size_t length = std::strlen(digits);
    memory.write8(source + 4, static_cast<uint8_t>(length));
    for (size_t i = 0; i < length; ++i) memory.write8(source + 5 + i, digits[i]);
  };
  auto set_environment = [&](uint16_t value) {
    memory.write16(destination + 32, value);
    memory.write16(stack, 1);
    memory.write32(stack + 2, destination + 32);
    return manager.execute(stack);
  };
  auto convert = [&](uint16_t selector) {
    memory.write16(stack, selector);
    memory.write32(stack + 2, destination);
    memory.write32(stack + 6, source);
    return manager.execute(stack) && m68k_get_reg(nullptr, M68K_REG_SP) == stack + 10;
  };
  if (!set_environment(0)) return 5;
  set_decimal(false, 0, "0");
  if (!convert(0x0809) || memory.read32(destination) != 0 ||
      memory.read32(destination + 4) != 0) return 6;
  set_decimal(true, -1, "25");
  if (!convert(0x0809) || memory.read32(destination) != 0xc0040000 ||
      memory.read32(destination + 4) != 0) return 7;
  set_decimal(false, -2, "125");
  if (!convert(0x1009) || memory.read32(destination) != 0x3fa00000) return 8;

  if (fesetround(FE_UPWARD) || feclearexcept(FE_ALL_EXCEPT) || feraiseexcept(FE_INVALID))
    return 9;
  if (!set_environment(0x4000)) return 10;
  set_decimal(false, -1, "1");
  if (!convert(0x0809) || memory.read32(destination) != 0x3fb99999 ||
      memory.read32(destination + 4) != 0x99999999 ||
      manager.environment() != 0x5000 || fegetround() != FE_UPWARD ||
      fetestexcept(FE_ALL_EXCEPT) != FE_INVALID) return 11;
  if (fesetround(FE_TONEAREST) || feclearexcept(FE_ALL_EXCEPT)) return 12;

  if (!set_environment(0)) return 13;
  set_decimal(false, 400, "1");
  if (!convert(0x0809) || memory.read32(destination) != 0x7ff00000 ||
      memory.read32(destination + 4) != 0 ||
      (manager.environment() & 0x1400) != 0x1400) return 14;
  if (!set_environment(0)) return 15;
  set_decimal(true, -400, "1");
  if (!convert(0x0809) || memory.read32(destination) != 0x80000000 ||
      memory.read32(destination + 4) != 0 ||
      (manager.environment() & 0x1200) != 0x1200) return 16;

  memory.write8(source + 4, 37);
  if (convert(0x0809)) return 17;
  memory.write16(stack, 0x0809);
  memory.write32(stack + 2, destination);
  memory.write32(stack + 6, 0xfffc);
  if (manager.execute(stack)) return 18;

  for (const auto& test : std::array<std::array<uint32_t, 3>, 8>{{
      {0x00000000, 0x00000000, 4}, {0x80000000, 0x00000000, 0xfffc},
      {0x3ff00000, 0x00000000, 5}, {0x00000000, 0x00000001, 6},
      {0x7ff00000, 0x00000000, 3}, {0xfff00000, 0x00000000, 0xfffd},
      {0x7ff80000, 0x00000000, 2}, {0x7ff00000, 0x00000001, 1}}}) {
    memory.write32(source, test[0]);
    memory.write32(source + 4, test[1]);
    if (!convert(0x081c) || memory.read16(destination) != test[2]) return 19;
  }

  std::puts("68k SANE manager environment and conversion passed");
  return 0;
}
