#pragma once

struct ClassixDockRect {
  double left;
  double bottom;
  double right;
  double top;
};

inline ClassixDockRect classix_dock_area(ClassixDockRect screen,
                                         ClassixDockRect visible,
                                         double fallback_height) {
  const double bottom_inset = visible.bottom - screen.bottom;
  const double left_inset = visible.left - screen.left;
  const double right_inset = screen.right - visible.right;
  if (left_inset > bottom_inset && left_inset >= right_inset)
    return {screen.left, screen.bottom, visible.left, screen.top};
  if (right_inset > bottom_inset && right_inset > left_inset)
    return {visible.right, screen.bottom, screen.right, screen.top};
  const double height = bottom_inset > 0 ? bottom_inset : fallback_height;
  const double top = screen.bottom + height < screen.top
      ? screen.bottom + height : screen.top;
  return {screen.left, screen.bottom, screen.right, top};
}

inline bool classix_window_overlaps_dock(ClassixDockRect window,
                                         ClassixDockRect dock) {
  return window.left < dock.right && window.right > dock.left &&
         window.bottom < dock.top && window.top > dock.bottom;
}
