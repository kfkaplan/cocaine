#include "kernel/classic68k_traps.h"

namespace classic68k_traps {

// The parameter-block File Manager traps forwarded to Leopard, by trap number.
bool file_trap(uint32_t number) {
  switch (number) {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x07: case 0x08: case 0x09: case 0x0a:
    case 0x0b: case 0x0c: case 0x0d: case 0x10: case 0x11: case 0x12: case 0x13: case 0x15:
    case 0x17: case 0x18: case 0x41: case 0x42: case 0x44: case 0x45:
      return true;
    default:
      return false;
  }
}

bool legacy_toolbox_trap(uint32_t number) {
  number &= 0x1ff;
  return number > 0x4f && number != 0x54 && number != 0x57;
}

uint32_t address(uint32_t number, bool toolbox, std::span<const TrapStub> entries,
                 uint32_t stub_base, bool color_bridge, bool filesystem_bridge) {
  const uint32_t mask = toolbox ? 0x3ff : 0xff;
  if (!toolbox && ((number & mask) == 0x46 || (number & mask) == 0x47)) {
    const uint16_t opcode = 0xa000 | (number & 0x7ff);
    for (size_t i = 1; i < entries.size(); ++i)
      if (!entries[i].toolbox && entries[i].opcode == opcode)
        return stub_base + 4 * static_cast<uint32_t>(i);
  }
  if (!toolbox && ((number & mask) == 0x1d || (number & mask) == 0x62 ||
                   (number & mask) == 0x61 ||
                   (number & mask) == 0x4c || (number & mask) == 0x4d ||
                   (number & mask) == 0x22 || (number & mask) == 0x40) &&
      (number & 0x400)) {
    for (size_t i = 1; i < entries.size(); ++i)
      if (!entries[i].toolbox && (entries[i].opcode & mask) == (number & mask) &&
          (entries[i].opcode & 0x400))
        return stub_base + 4 * static_cast<uint32_t>(i);
  }
  if (!toolbox && !filesystem_bridge &&
      ((number & mask) == 0x14 || (number & mask) == 0x60 || file_trap(number & mask)))
    return stub_base;
  if (toolbox && !color_bridge &&
      ((number & mask) == (0xa8ec & mask) || (number & mask) == (0xa8d3 & mask) ||
       (number & mask) == (0xa8f6 & mask) ||
       (number & mask) == (0xa900 & mask) || (number & mask) == (0xa902 & mask) ||
       (number & mask) == (0xa884 & mask) || (number & mask) == (0xa885 & mask) ||
       (number & mask) == (0xa8b5 & mask) ||
       ((number & mask) >= (0xa887 & mask) && (number & mask) <= (0xa88c & mask)) ||
       ((number & mask) >= (0xa8a1 & mask) && (number & mask) <= (0xa8a5 & mask)) ||
       ((number & mask) >= (0xa8b0 & mask) && (number & mask) <= (0xa8b4 & mask)) ||
       ((number & mask) >= (0xa8b7 & mask) && (number & mask) <= (0xa8bb & mask)) ||
       ((number & mask) >= (0xa8be & mask) && (number & mask) <= (0xa8c2 & mask)) ||
       ((number & mask) >= (0xa891 & mask) && (number & mask) <= (0xa894 & mask)) ||
       (number & mask) == (0xa896 & mask) || (number & mask) == (0xa897 & mask) ||
       (number & mask) == (0xa878 & mask) ||
       ((number & mask) >= (0xa879 & mask) && (number & mask) <= (0xa87c & mask)) ||
       ((number & mask) >= (0xa89a & mask) && (number & mask) <= (0xa89d & mask)) ||
       (number & mask) == (0xa89e & mask) ||
       ((number & mask) >= (0xaa00 & mask) && (number & mask) <= (0xaa02 & mask)) ||
       ((number & mask) >= (0xaa07 & mask) && (number & mask) <= (0xaa0e & mask)) ||
       (number & mask) == (0xaa12 & mask) ||
       ((number & mask) >= (0xaa14 & mask) && (number & mask) <= (0xaa18 & mask)) ||
       ((number & mask) >= (0xaa19 & mask) && (number & mask) <= (0xaa1c & mask)) ||
       (number & mask) == (0xaa26 & mask) ||
       (number & mask) == (0xaa33 & mask) || (number & mask) == (0xaa34 & mask) ||
       (number & mask) == (0xaa35 & mask) || (number & mask) == (0xaa36 & mask) ||
       (number & mask) == (0xaa39 & mask) ||
       (number & mask) == (0xaa48 & mask) ||
       (number & mask) == (0xa905 & mask) || (number & mask) == (0xa926 & mask) ||
       (number & mask) == (0xaa3f & mask) || (number & mask) == (0xaa40 & mask) ||
       ((number & mask) >= (0xaa90 & mask) && (number & mask) <= (0xaaa2 & mask)) ||
       (number & mask) == (0xaa24 & mask) ||
       ((number & mask) >= (0xaa27 & mask) && (number & mask) <= (0xaa2c & mask)) ||
       (number & mask) == (0xaa31 & mask) || (number & mask) == (0xaa32 & mask)))
    return stub_base;
  for (size_t i = 1; i < entries.size(); ++i)
    if (entries[i].toolbox == toolbox && (entries[i].opcode & mask) == (number & mask))
      return stub_base + 4 * static_cast<uint32_t>(i);
  return stub_base;
}


}  // namespace classic68k_traps
