#pragma once

#include <cstdint>
#include <memory>

namespace InterfaceLib { struct Globals; }

struct ClassixScreenPixelsChange;
struct ClassixScreenPixelsChangeDeleter {
  void operator()(ClassixScreenPixelsChange*) const;
};
using ClassixPreparedScreenPixels =
    std::unique_ptr<ClassixScreenPixelsChange, ClassixScreenPixelsChangeDeleter>;

ClassixPreparedScreenPixels classix_prepare_screen_pixels_change(
    InterfaceLib::Globals* globals, uint32_t base, int width, int height);
void classix_commit_screen_pixels_change(InterfaceLib::Globals* globals,
                                         ClassixPreparedScreenPixels change);
bool classix_prepare_window_pixels(InterfaceLib::Globals* globals,
                                  uint32_t pixMapAddress, uint32_t& baseAddress);
// Starts mirroring the main screen buffer at pixMapAddress into the windows.
void classix_track_screen_pixels(InterfaceLib::Globals* globals,
                                 uint32_t pixMapAddress);
void classix_publish_window_pixels(InterfaceLib::Globals* globals);
void classix_release_window_pixels(InterfaceLib::Globals* globals);
