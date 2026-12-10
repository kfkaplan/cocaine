#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

std::vector<int16_t> classix_text_line_starts(
    const uint8_t* text, const float* advances, size_t length, float width);
