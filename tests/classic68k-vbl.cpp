#include "kernel/classic68k_vbl.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstdint>

int main() {
  std::array<uint8_t, 0x5000> memory{};
  bool external = false;
  auto valid = [&](uint32_t address, uint32_t size) {
    return static_cast<uint64_t>(address) + size <= memory.size();
  };
  auto read16 = [&](uint32_t address) -> uint16_t {
    return static_cast<uint16_t>(memory[address]) << 8 | memory[address + 1];
  };
  auto read32 = [&](uint32_t address) -> uint32_t {
    return static_cast<uint32_t>(read16(address)) << 16 | read16(address + 2);
  };
  auto write16 = [&](uint32_t address, uint16_t value) {
    memory[address] = static_cast<uint8_t>(value >> 8);
    memory[address + 1] = static_cast<uint8_t>(value);
  };
  auto write32 = [&](uint32_t address, uint32_t value) {
    write16(address, static_cast<uint16_t>(value >> 16));
    write16(address + 2, static_cast<uint16_t>(value));
  };

  classic68k_vbl::Manager manager({
      valid,
      read16,
      read32,
      write16,
      write32,
      [&] { return external; },
      0x2210,
      0x2220,
  });
  setenv("COCAINE_CLASSIX_TRACE_SOUND", "0", 1);

  if (!manager.sync_queue() || !manager.tasks().empty() ||
      read32(0x162) != 0 || read32(0x166) != 0)
    return 1;

  external = true;
  if (!manager.sync_queue() || manager.tasks().size() != 1 ||
      manager.tasks().front() != 0x2210 || read32(0x162) != 0x2210 ||
      read32(0x166) != 0x2210 || read16(0x2214) != 1 ||
      read32(0x2216) != 0x2220 || read16(0x221a) != 1 ||
      read16(0x221c) != 0 || read16(0x2220) != 0x4e75)
    return 2;

  write16(0x2004, 1);
  write32(0x2006, 0x2400);
  write16(0x200a, 1);
  write16(0x200c, 0);
  write16(0x2400, 0x4e75);
  if (manager.operation(0x2000, true) != 0 ||
      manager.tasks().size() != 2 || read32(0x2210) != 0x2000 ||
      read32(0x2000) != 0 || read32(0x166) != 0x2000)
    return 3;
  if (manager.operation(0x2000, true) != -1)
    return 4;

  manager.pending() = {0x2210, 0x2000};
  if (manager.operation(0x2000, false) != 0 ||
      manager.tasks().size() != 1 || manager.tasks().front() != 0x2210 ||
      manager.pending().size() != 1 || manager.pending().front() != 0x2210 ||
      read32(0x2000) != 0 || read32(0x2210) != 0 ||
      read32(0x166) != 0x2210)
    return 5;

  write16(0x2004, 2);
  if (manager.operation(0x2000, true) != -2)
    return 6;

  write16(0x2004, 1);
  write16(0x200c, 1);
  if (manager.operation(0x2000, true) != -1)
    return 7;
  write16(0x200c, 0);
  write32(0x2006, 0x2401);
  if (manager.operation(0x2000, true) != -1)
    return 8;
  write32(0x2006, 0x2400);
  write32(0x2210, 0x2000);
  write32(0x2000, 0);
  write32(0x166, 0x2210);
  if (manager.sync_queue())
    return 9;
  write32(0x166, 0x2000);
  manager.pending() = {0x2000, 0x2100};
  if (!manager.sync_queue() || manager.tasks().size() != 2 ||
      manager.pending().size() != 1 || manager.pending().front() != 0x2000)
    return 10;

  std::puts("68k VBL manager queue, installation and removal passed");
  return 0;
}
