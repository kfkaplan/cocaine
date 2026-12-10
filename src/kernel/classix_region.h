#pragma once

#include <CoreGraphics/CoreGraphics.h>
#include <cstdint>
#include <vector>

#include "kernel/classic_region.h"

namespace InterfaceLib {
struct Globals;
union UGrafPort;
struct Rect;
}
namespace PPCVM { struct MachineState; }

void classix_region_open(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_region_close(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_region_call(InterfaceLib::Globals*, PPCVM::MachineState*, const char*);
void classix_bitmap_to_region(InterfaceLib::Globals*, PPCVM::MachineState*);
bool classix_region_record_line(InterfaceLib::Globals*, InterfaceLib::UGrafPort&,
                               int16_t, int16_t, int16_t, int16_t);
bool classix_region_record_rect(InterfaceLib::Globals*, InterfaceLib::UGrafPort&,
                               const InterfaceLib::Rect&);
bool classix_region_pen_visible(InterfaceLib::UGrafPort&);
void classix_region_hide_pen(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_region_show_pen(InterfaceLib::Globals*, PPCVM::MachineState*);
void classix_init_gray_region(InterfaceLib::Globals*);
void classix_get_gray_region(InterfaceLib::Globals*, PPCVM::MachineState*);
classic_region::Region classix_read_region(InterfaceLib::Globals*, uint32_t);
void classix_write_region(InterfaceLib::Globals*, uint32_t, const classic_region::Region&);
std::vector<CGRect> classix_region_rects(const classic_region::Region&, CGFloat context_height);
