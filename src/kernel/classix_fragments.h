#pragma once

namespace CFM { class FragmentManager; }
namespace InterfaceLib { struct Globals; }
namespace PPCVM { struct MachineState; }

extern "C" void classix_configure_fragments(CFM::FragmentManager* manager);
void classix_release_fragments(InterfaceLib::Globals* globals);
void classix_get_mem_fragment(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_close_connection(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
// GetSharedLibrary, FindSymbol, CountSymbols and GetIndSymbol over the
// connections GetMemFragment and GetSharedLibrary make.
void classix_get_shared_library(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_find_symbol(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_count_symbols(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_get_ind_symbol(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
