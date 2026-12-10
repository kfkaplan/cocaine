#pragma once

#include <cstdint>

namespace InterfaceLib { struct Globals; }
namespace PPCVM { struct MachineState; }

void classix_calc_vis_behind(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_paint_behind(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_recompute_window_visibility(InterfaceLib::Globals*, bool invalidate_exposed = false,
                                        uint32_t skip_invalidation = 0);
void classix_invalidate_window_content(InterfaceLib::Globals*, uint32_t);
void classix_draw_grow_icon(InterfaceLib::Globals*, uint32_t);
void classix_init_desktop_pattern(InterfaceLib::Globals*);
