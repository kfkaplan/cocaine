#include "kernel/classic68k_traps.h"

#include <array>
#include <cstdio>

int main() {
  constexpr std::array entries{
      classic68k_traps::TrapStub{0xa89f, true},
      classic68k_traps::TrapStub{0xa9a0, true},
      classic68k_traps::TrapStub{0xa02e, false},
      classic68k_traps::TrapStub{0xa562, false},
      classic68k_traps::TrapStub{0xa900, true},
      classic68k_traps::TrapStub{0xa903, true},
      classic68k_traps::TrapStub{0xa017, false},
  };
  constexpr uint32_t base = 0x2300;
  using classic68k_traps::address;

  if (address(0x1a0, true, entries, base, true, true) != base + 4 ||
      address(0x02e, false, entries, base, true, true) != base + 8 ||
      address(0x462, false, entries, base, true, true) != base + 12 ||
      address(0x100, true, entries, base, true, true) != base + 16 ||
      address(0x100, true, entries, base, false, true) != base ||
      address(0x103, true, entries, base, true, true) != base + 20 ||
      address(0x103, true, entries, base, false, true) != base + 20 ||
      address(0x18, false, entries, base, true, false) != base ||
      address(0x18, false, entries, base, true, true) != base ||
      address(0x17, false, entries, base, true, true) != base + 24 ||
      address(0x17, false, entries, base, true, false) != base) {
    std::fprintf(stderr, "Classic trap routing returned an unexpected stub address\n");
    return 1;
  }
  if (!classic68k_traps::file_trap(0x18) || !classic68k_traps::file_trap(0x17) ||
      classic68k_traps::file_trap(0x16) ||
      !classic68k_traps::legacy_toolbox_trap(0x100) ||
      classic68k_traps::legacy_toolbox_trap(0x54) ||
      classic68k_traps::legacy_toolbox_trap(0x4f)) {
    std::fprintf(stderr, "Classic trap classification returned an unexpected result\n");
    return 1;
  }
  return 0;
}
