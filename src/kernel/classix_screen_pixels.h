#pragma once

#include <cstdint>

namespace InterfaceLib { struct Globals; }

bool classix_prepare_window_pixels(InterfaceLib::Globals* globals,
                                  uint32_t pixMapAddress, uint32_t& baseAddress);
// Starts mirroring the main screen buffer at pixMapAddress into the windows.
void classix_track_screen_pixels(InterfaceLib::Globals* globals,
                                 uint32_t pixMapAddress);
void classix_publish_window_pixels(InterfaceLib::Globals* globals);
void classix_release_window_pixels(InterfaceLib::Globals* globals);
