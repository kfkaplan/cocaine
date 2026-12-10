#include "classix_text_layout.h"

#include <stdexcept>

std::vector<int16_t> classix_text_line_starts(
    const uint8_t* text, const float* advances, size_t length, float width) {
  if (length > 32767 || (length && (!text || !advances)))
    throw std::invalid_argument("invalid TextEdit layout input");

  std::vector<int16_t> lines{0};
  auto append_line = [&](size_t offset) {
    if (lines.size() >= 16001)
      throw std::length_error("TextEdit text exceeds its line capacity");
    lines.push_back(static_cast<int16_t>(offset));
  };
  size_t start = 0;
  while (start < length) {
    size_t index = start;
    size_t break_at = start;
    float used = 0;
    while (index < length && text[index] != '\r') {
      if (index > start && used + advances[index] > width)
        break;
      used += advances[index];
      ++index;
      if (text[index - 1] == ' ' || text[index - 1] == '\t')
        break_at = index;
    }
    if (index == length)
      break;
    if (text[index] == '\r')
      start = index + 1;
    else
      start = break_at > start ? break_at : index;
    append_line(start);
  }
  return lines;
}
