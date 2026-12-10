#pragma once

#include <cstdint>
#include <array>

namespace PPCVM { struct MachineState; }
namespace InterfaceLib { struct Globals; }

void classix_fixmath(PPCVM::MachineState* state, unsigned operation);
uint32_t classix_fixmath_leopard(unsigned operation, uint32_t first, uint32_t second);
void classix_widemath(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                      unsigned operation);
std::array<uint32_t, 4> classix_widemath_leopard(
    unsigned operation, const std::array<uint32_t, 6>& arguments);
