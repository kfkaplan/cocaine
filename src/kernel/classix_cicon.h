#pragma once

namespace InterfaceLib { struct Globals; }
namespace PPCVM { struct MachineState; }

void classix_get_cicon(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_dispose_cicon(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_plot_cicon(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_plot_cicon_handle(InterfaceLib::Globals*, PPCVM::MachineState*);
