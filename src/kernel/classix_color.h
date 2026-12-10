#pragma once

#include <cstdint>
#include <cstddef>
#include <array>
#include <vector>

namespace InterfaceLib { struct Globals; }
namespace PPCVM { struct MachineState; }

extern "C" void classix_configure_color_manager(const char* launcher, const char* sysroot);
void classix_release_color_manager();
void classix_make_itable(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_get_ctable(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_dispose_ctable(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_invert_color(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_invalidate_device_inverse(InterfaceLib::Globals* globals);
void classix_discard_color_cache(InterfaceLib::Globals* globals, uint32_t table_handle);
void classix_index_to_color(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
bool classix_get_pict_palette(InterfaceLib::Globals* globals,
                             std::array<uint32_t, 256>& colors,
                             std::array<bool, 256>& present);
void classix_color_to_index(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
void classix_color_picker_convert(InterfaceLib::Globals* globals, PPCVM::MachineState* state,
                                  uint8_t operation);
void classix_color_picker_fraction(PPCVM::MachineState* state, uint8_t operation);
void classix_get_color(InterfaceLib::Globals* globals, PPCVM::MachineState* state);
std::vector<uint8_t> classix_shared_helper_request(const std::vector<uint8_t>& request,
                                                    size_t response_size);
