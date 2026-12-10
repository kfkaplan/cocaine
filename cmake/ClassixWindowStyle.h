#pragma once

#include <cstdint>

enum class ClassixWindowStyle { Titled, Untitled, Unsupported };

constexpr bool classix_window_has_grow_box(uint16_t proc_id) {
  return proc_id == 0 || proc_id == 8;
}

constexpr ClassixWindowStyle classix_window_style(uint16_t proc_id) {
  switch (proc_id) {
    case 1:
    case 2:
    case 3:
      return ClassixWindowStyle::Untitled;
    case 0:
    case 4:
    case 5:
    case 8:
    case 12:
      return ClassixWindowStyle::Titled;
    default:
      return ClassixWindowStyle::Unsupported;
  }
}
