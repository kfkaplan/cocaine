#include "kernel/classix_text_layout.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

static bool check(const char* text, float width,
                  const std::vector<int16_t>& expected) {
  const size_t length = std::strlen(text);
  const std::vector<float> advances(length, 1);
  const auto actual = classix_text_line_starts(
      reinterpret_cast<const uint8_t*>(text), advances.data(), length, width);
  if (actual == expected) return true;
  std::fprintf(stderr, "unexpected line starts for \"%s\"\n", text);
  return false;
}

int main() {
  const uint8_t text[] = {'a', 'b', 'c'};
  const float advances[] = {2, 1, 2};
  if (classix_text_line_starts(text, advances, 3, 3) !=
      std::vector<int16_t>{0, 2}) return 1;
  const std::vector<uint8_t> long_text(16001, '\r');
  const std::vector<float> widths(long_text.size(), 0);
  try {
    classix_text_line_starts(long_text.data(), widths.data(), long_text.size(), 1);
    std::fprintf(stderr, "line capacity overflow was not rejected\n");
    return 1;
  } catch (const std::length_error&) {
  }
  return !(check("", 4, {0}) &&
           check("one two three", 5, {0, 4, 8}) &&
           check("abcdefgh", 3, {0, 3, 6}) &&
           check("ab\rcd\r", 8, {0, 3, 6}) &&
           check("ab cd", 0, {0, 1, 2, 3, 4}) &&
           check("abc\rdef", 3, {0, 4}));
}
