#include "ClassixDockVisibility.h"
#include "ClassixWindowStyle.h"

#include <cstdio>

int main() {
  struct Case { uint16_t proc_id; ClassixWindowStyle expected; };
  const Case cases[] = {
      {0, ClassixWindowStyle::Titled},
      {1, ClassixWindowStyle::Untitled},
      {2, ClassixWindowStyle::Untitled},
      {3, ClassixWindowStyle::Untitled},
      {4, ClassixWindowStyle::Titled},
      {5, ClassixWindowStyle::Titled},
      {8, ClassixWindowStyle::Titled},
      {12, ClassixWindowStyle::Titled},
      {2048, ClassixWindowStyle::Unsupported},
  };
  for (const auto& test : cases) {
    if (classix_window_style(test.proc_id) != test.expected) {
      std::fprintf(stderr, "incorrect window style for proc ID %u\n", test.proc_id);
      return 1;
    }
  }
  const ClassixDockRect screen{0, 0, 1726, 1050};
  const ClassixDockRect dock_reserved{0, 70, 1726, 1026};
  const ClassixDockRect dock = classix_dock_area(screen, dock_reserved, 80);
  if (classix_window_overlaps_dock({10, 70, 600, 900}, dock))
    return 2;
  if (!classix_window_overlaps_dock({10, 20, 600, 100}, dock))
    return 3;
  if (!classix_window_overlaps_dock({10, 0, 600, 70}, dock))
    return 4;

  const ClassixDockRect auto_hide = classix_dock_area(
      screen, {0, 0, 1726, 1026}, 80);
  if (!classix_window_overlaps_dock({10, 0, 600, 40}, auto_hide) ||
      classix_window_overlaps_dock({10, 80, 600, 900}, auto_hide))
    return 5;

  const ClassixDockRect left_dock = classix_dock_area(
      screen, {80, 0, 1726, 1026}, 80);
  if (!classix_window_overlaps_dock({0, 10, 60, 900}, left_dock) ||
      classix_window_overlaps_dock({90, 10, 600, 900}, left_dock))
    return 6;

  const ClassixDockRect right_dock = classix_dock_area(
      screen, {0, 0, 1646, 1026}, 80);
  if (!classix_window_overlaps_dock({1660, 10, 1726, 900}, right_dock) ||
      classix_window_overlaps_dock({100, 10, 1600, 900}, right_dock))
    return 7;
  return 0;
}
