#pragma once

#include <cstdint>
#include <span>

namespace classic68k_traps {

struct TrapStub {
  uint16_t opcode;
  bool toolbox;
};

bool file_trap(uint32_t number);
bool legacy_toolbox_trap(uint32_t number);
uint32_t address(uint32_t number, bool toolbox, std::span<const TrapStub> entries,
                 uint32_t stub_base, bool color_bridge, bool filesystem_bridge);

}  // namespace classic68k_traps
