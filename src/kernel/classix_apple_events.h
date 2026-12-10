#pragma once

namespace InterfaceLib {
struct Globals;
}

namespace PPCVM {
struct MachineState;
}

void classix_ae_install_handler(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_ae_get_handler(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_ae_remove_handler(InterfaceLib::Globals*, PPCVM::MachineState*);
