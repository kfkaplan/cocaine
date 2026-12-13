#pragma once

#include "CommonDefinitions.h"
#include "kernel/classic_region.h"

#include <string>

namespace InterfaceLib {
struct Globals;
}

extern "C" void classix_register_window_def(InterfaceLib::Globals*, uint32_t window,
                                 uint16_t proc_id, bool go_away, bool hilited);
extern "C" void classix_set_window_title(InterfaceLib::Globals*, uint32_t window, const std::string&);
extern "C" void classix_dispose_window_title(InterfaceLib::Globals*, uint32_t window);
void classix_init_aux_windows(InterfaceLib::Globals*);
void classix_create_aux_window(InterfaceLib::Globals*, uint32_t window, uint16_t proc_id);
extern "C" void classix_dispose_aux_window(InterfaceLib::Globals*, uint32_t window);
void classix_release_aux_windows(InterfaceLib::Globals*);
bool classix_get_aux_window(InterfaceLib::Globals*, uint32_t window, uint32_t& handle);
void classix_apply_window_resource_color(InterfaceLib::Globals*, uint32_t window,
                                        uint16_t resource_id);
void classix_draw_window_def(InterfaceLib::Globals*, uint32_t window);
void classix_hilite_window_def(InterfaceLib::Globals*, uint32_t window, bool hilited);
InterfaceLib::WindowPartCode classix_hit_window_def(
    InterfaceLib::Globals*, uint32_t& window, const InterfaceLib::Point& point,
    InterfaceLib::WindowPartCode host_part);
extern "C" bool classix_window_def_regions(InterfaceLib::Globals*, uint32_t window,
                               const InterfaceLib::Point& origin,
                               classic_region::Region& structure,
                               classic_region::Region& content, std::string& error);
