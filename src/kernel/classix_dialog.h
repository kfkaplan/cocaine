#pragma once

#include <cstdint>

namespace InterfaceLib { struct Globals; struct Rect; }
namespace PPCVM { struct MachineState; }

void classix_get_new_dialog(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_dispose_dialog(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_draw_dialog(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_count_ditl(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_find_dialog_item(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_get_dialog_item(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_set_dialog_item(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_get_dialog_item_text(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_set_dialog_item_text(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_select_dialog_item_text(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_set_dialog_default_item(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_set_dialog_cancel_item(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_standard_dialog_filter(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_modal_dialog(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_alert(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_get_alert_stage(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_reset_alert_stage(InterfaceLib::Globals*, PPCVM::MachineState*);
// Applies a WIND, DLOG or ALRT positioning word to a window's global bounds.
void classix_auto_position(InterfaceLib::Globals*, InterfaceLib::Rect&, uint16_t position,
                           int16_t procedure);
