#pragma once

#include "audio/classic_sound.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace classix_music {

struct ResourceView {
  const uint8_t* data = nullptr;
  size_t size = 0;
};

using ResourceLookup = bool (*)(void* context, uint32_t type, uint16_t id,
                                ResourceView& resource);

std::unique_ptr<classic_sound::MusicRenderer> create_renderer(
    ResourceView song, ResourceView midi, uint16_t midi_id, ResourceLookup lookup, void* context);

}  // namespace classix_music
