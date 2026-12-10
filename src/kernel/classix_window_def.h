#pragma once

#include "CommonDefinitions.h"
#include "kernel/classic_region.h"

#include <string>

namespace InterfaceLib {
struct Globals;
}

void classix_register_window_def(InterfaceLib::Globals*, uint32_t window,
                                 uint16_t proc_id, bool go_away, bool hilited);
void classix_draw_window_def(InterfaceLib::Globals*, uint32_t window);
void classix_hilite_window_def(InterfaceLib::Globals*, uint32_t window, bool hilited);
InterfaceLib::WindowPartCode classix_hit_window_def(
    InterfaceLib::Globals*, uint32_t& window, const InterfaceLib::Point& point,
    InterfaceLib::WindowPartCode host_part);
bool classix_window_def_regions(InterfaceLib::Globals*, uint32_t window,
                               const InterfaceLib::Point& origin,
                               classic_region::Region& structure,
                               classic_region::Region& content, std::string& error);
