#pragma once

#include "kernel/classix_control_record.h"

#include <algorithm>
#include <cstdint>

namespace InterfaceLib { struct Globals; }

struct ClassixScrollbarGeometry {
  bool vertical;
  int start, end, button, thumbStart, thumbEnd;
};

inline ClassixScrollbarGeometry classix_scrollbar_geometry(const ClassixControlRecord& control) {
  const auto& bounds = control.bounds;
  const int width = bounds.right.Get() - bounds.left.Get();
  const int height = bounds.bottom.Get() - bounds.top.Get();
  const bool vertical = height >= width;
  const int start = vertical ? bounds.top.Get() : bounds.left.Get();
  const int end = vertical ? bounds.bottom.Get() : bounds.right.Get();
  const int length = std::max(0, end - start);
  const int button = std::min({16, std::max(0, vertical ? width : height), length / 2});
  const int track = length - 2 * button;
  const int thumb = std::min(16, track);
  const int minimum = control.minimum.Get(), maximum = control.maximum.Get();
  const int value = std::clamp<int>(control.value.Get(), minimum, std::max(minimum, maximum));
  const int offset = maximum > minimum
      ? int(int64_t(track - thumb) * (value - minimum) / (maximum - minimum)) : 0;
  return {vertical, start, end, button, start + button + offset,
          start + button + offset + thumb};
}

inline uint32_t classix_scrollbar_part(const ClassixControlRecord& control, int h, int v) {
  const auto& r = control.bounds;
  if (!control.visible || static_cast<uint8_t>(control.hilite) == 255 ||
      h < r.left.Get() || h >= r.right.Get() || v < r.top.Get() || v >= r.bottom.Get())
    return 0;
  const auto geometry = classix_scrollbar_geometry(control);
  const int position = geometry.vertical ? v : h;
  if (position < geometry.start + geometry.button) return 20;
  if (position >= geometry.end - geometry.button) return 21;
  if (position < geometry.thumbStart) return 22;
  if (position >= geometry.thumbEnd) return 23;
  return 129;
}

void classix_draw_scrollbar(InterfaceLib::Globals*, const ClassixControlRecord&);
uint16_t classix_control_procedure(uint32_t control);
