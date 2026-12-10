#pragma once

#include <cstdint>

namespace InterfaceLib { struct Globals; }
namespace PPCVM { struct MachineState; }

uint32_t classix_datetime_current(InterfaceLib::Globals* globals);
void classix_datetime(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                      unsigned operation);
