#pragma once

namespace classic_presentation {

inline bool covers_display(double left, double bottom, double right, double top,
                           double display_left, double display_bottom,
                           double display_right, double display_top) {
  return display_right > display_left && display_top > display_bottom &&
      left <= display_left && bottom <= display_bottom &&
      right >= display_right && top >= display_top;
}

}  // namespace classic_presentation
