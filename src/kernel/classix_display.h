#pragma once

#include <cstdint>
#include <vector>

namespace InterfaceLib { struct Globals; }
namespace PPCVM { struct MachineState; }

bool classix_display_supports_mode(InterfaceLib::Globals*, uint32_t mode, uint32_t depth);
std::vector<uint32_t> classix_display_modes(InterfaceLib::Globals*);
int16_t classix_display_set_mode(InterfaceLib::Globals*, PPCVM::MachineState*,
                                uint32_t device, uint32_t mode, uint32_t depth,
                                uint32_t depthAddress);
void classix_release_display_state(InterfaceLib::Globals*);
