// QuickDraw calls Classix left unimplemented. Shapes Classix can't draw
// (ovals it only frames or paints, round rects, arcs, polygons, regions) are
// turned into regions and drawn band by band through Classix's own rectangle
// calls, so pen, pattern, colour and clipping stay Classix's.
#include "kernel/classix_toolbox_internal.h"

#include "kernel/classic_bitmap_mask.h"
#include "kernel/classix_pixpat.h"
#include "kernel/classix_region.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>

namespace {
using namespace classix_tb;
using classic_region::Band;
using classic_region::Region;
using classic_region::Span;

// GrafPort and CGrafPort offsets shared by both kinds of port.
constexpr uint32_t kPortBits = 2, kPortRect = 16, kClipRgn = 28, kBkPat = 32;
constexpr uint32_t kFillPat = 40, kPnLoc = 48, kPnSize = 52, kPnMode = 56, kPnPat = 58;
constexpr uint32_t kFillPixPat = 62, kColrBit = 88, kGrafProcs = 104;

bool is_color(Globals* g) { return current_port(g).IsColor(); }

// ---- regions -----------------------------------------------------------

Region region_from_rows(int top, const std::vector<std::vector<Span>>& rows) {
  std::vector<Band> bands;
  for (size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].empty()) continue;
    const int16_t y = static_cast<int16_t>(top + static_cast<int>(i));
    if (!bands.empty() && bands.back().bottom == y && bands.back().spans == rows[i])
      bands.back().bottom = static_cast<int16_t>(y + 1);
    else
      bands.push_back({y, static_cast<int16_t>(y + 1), rows[i]});
  }
  Region region;
  classic_region::make_region(bands, region);
  return region;
}

Region rect_region(const QRect& r) {
  Region region;
  if (r.empty()) return region;
  const std::vector<Band> bands{{r.top, r.bottom, {{r.left, r.right}}}};
  classic_region::make_region(bands, region);
  return region;
}

Region offset_region(const Region& region, int dh, int dv) {
  Region out;
  if (!classic_region::offset(region, static_cast<int16_t>(dh), static_cast<int16_t>(dv), out))
    return region;
  return out;
}

Region intersect_regions(const Region& a, const Region& b) {
  Region out;
  classic_region::intersect(a, b, out);
  return out;
}

Region unite_regions(const Region& a, const Region& b) {
  Region out;
  if (!classic_region::unite(a, b, out)) return a;
  return out;
}

Region subtract_regions(const Region& a, const Region& b) {
  Region out;
  if (!classic_region::subtract(a, b, out)) return a;
  return out;
}

// InsetRgn: positive amounts shrink each side, negative ones grow it.
Region inset_region(const Region& region, int dh, int dv) {
  Region result = region;
  auto pass = [&](int amount, bool horizontal) {
    const int steps = std::min(std::abs(amount), 1024);
    Region base = result;
    for (int step = 1; step <= steps; ++step)
      for (int sign : {-1, 1}) {
        const Region moved = offset_region(base, horizontal ? sign * step : 0,
                                           horizontal ? 0 : sign * step);
        result = amount > 0 ? intersect_regions(result, moved) : unite_regions(result, moved);
      }
  };
  pass(dh, true);
  pass(dv, false);
  return result;
}

QRect region_bounds(const Region& region) {
  QRect r;
  const auto& bands = region.bands();
  if (bands.empty()) return r;
  r.top = bands.front().top;
  r.bottom = bands.back().bottom;
  r.left = INT16_MAX;
  r.right = INT16_MIN;
  for (const auto& band : bands)
    for (const auto& span : band.spans) {
      r.left = std::min(r.left, span.left);
      r.right = std::max(r.right, span.right);
    }
  return r;
}

// ---- shapes ------------------------------------------------------------

Region oval_region(const QRect& r) {
  if (r.empty()) return {};
  const double cx = (r.left + r.right) / 2.0, cy = (r.top + r.bottom) / 2.0;
  const double a = (r.right - r.left) / 2.0, b = (r.bottom - r.top) / 2.0;
  std::vector<std::vector<Span>> rows(r.bottom - r.top);
  for (int y = r.top; y < r.bottom; ++y) {
    const double dy = (y + 0.5 - cy) / b;
    if (std::fabs(dy) >= 1) continue;
    const double half = a * std::sqrt(1 - dy * dy);
    const int left = std::max<int>(r.left, static_cast<int>(std::lround(cx - half)));
    const int right = std::min<int>(r.right, static_cast<int>(std::lround(cx + half)));
    if (right > left) rows[y - r.top].push_back({static_cast<int16_t>(left), static_cast<int16_t>(right)});
  }
  return region_from_rows(r.top, rows);
}

Region round_rect_region(const QRect& r, int oval_width, int oval_height) {
  if (r.empty()) return {};
  const int width = r.right - r.left, height = r.bottom - r.top;
  const double rx = std::clamp(oval_width, 0, width) / 2.0;
  const double ry = std::clamp(oval_height, 0, height) / 2.0;
  if (rx < 0.5 || ry < 0.5) return rect_region(r);
  std::vector<std::vector<Span>> rows(height);
  for (int y = r.top; y < r.bottom; ++y) {
    const double yc = y + 0.5;
    double dy = 0;
    if (yc < r.top + ry) dy = (r.top + ry - yc) / ry;
    else if (yc > r.bottom - ry) dy = (yc - (r.bottom - ry)) / ry;
    const double inset = dy > 0 ? rx * (1 - std::sqrt(std::max(0.0, 1 - dy * dy))) : 0;
    const int left = r.left + static_cast<int>(std::lround(inset));
    const int right = r.right - static_cast<int>(std::lround(inset));
    if (right > left) rows[y - r.top].push_back({static_cast<int16_t>(left), static_cast<int16_t>(right)});
  }
  return region_from_rows(r.top, rows);
}

// QuickDraw angles run clockwise from 12 o'clock and are scaled to the rect,
// so 45 degrees always points at the top-right corner.
double qd_angle(const QRect& r, double x, double y) {
  const double w = std::max(1, r.right - r.left), h = std::max(1, r.bottom - r.top);
  const double dx = (x - (r.left + r.right) / 2.0) / w;
  const double dy = (y - (r.top + r.bottom) / 2.0) / h;
  double degrees = std::atan2(dx, -dy) * 180 / M_PI;
  if (degrees < 0) degrees += 360;
  return degrees;
}

Region wedge_of(const Region& base, const QRect& r, int start, int arc) {
  if (arc < 0) { start += arc; arc = -arc; }
  if (arc >= 360) return base;
  if (arc == 0) return {};
  start = ((start % 360) + 360) % 360;
  const QRect bounds = region_bounds(base);
  std::vector<std::vector<Span>> rows(std::max(0, bounds.bottom - bounds.top));
  for (const auto& band : base.bands())
    for (int y = band.top; y < band.bottom; ++y)
      for (const auto& span : band.spans) {
        int run = -1;
        for (int x = span.left; x <= span.right; ++x) {
          bool inside = false;
          if (x < span.right) {
            double angle = qd_angle(r, x + 0.5, y + 0.5) - start;
            if (angle < 0) angle += 360;
            inside = angle <= arc;
          }
          if (inside && run < 0) run = x;
          if (!inside && run >= 0) {
            rows[y - bounds.top].push_back({static_cast<int16_t>(run), static_cast<int16_t>(x)});
            run = -1;
          }
        }
      }
  return region_from_rows(bounds.top, rows);
}

// A polygon handle: size(2), bbox(8), then (v, h) points.
std::vector<std::pair<int, int>> poly_points(Globals* g, uint32_t poly) {
  std::vector<std::pair<int, int>> points;
  const uint32_t p = deref(g, poly);
  if (!valid(g, p, 10)) return points;
  const unsigned size = r16(g, p);
  for (unsigned offset = 10; offset + 4 <= size && valid(g, p + offset, 4); offset += 4)
    points.emplace_back(s16(g, p + offset + 2), s16(g, p + offset));
  return points;
}

Region poly_region(Globals* g, uint32_t poly) {
  const auto points = poly_points(g, poly);
  if (points.size() < 3) return {};
  int top = INT16_MAX, bottom = INT16_MIN;
  for (const auto& [x, y] : points) { top = std::min(top, y); bottom = std::max(bottom, y); }
  if (bottom <= top) return {};
  std::vector<std::vector<Span>> rows(bottom - top);
  std::vector<double> crossings;
  for (int y = top; y < bottom; ++y) {
    const double yc = y + 0.5;
    crossings.clear();
    for (size_t i = 0; i < points.size(); ++i) {
      const auto [x0, y0] = points[i];
      const auto [x1, y1] = points[(i + 1) % points.size()];
      if ((y0 <= yc) == (y1 <= yc)) continue;
      crossings.push_back(x0 + (yc - y0) * (x1 - x0) / static_cast<double>(y1 - y0));
    }
    std::sort(crossings.begin(), crossings.end());
    for (size_t i = 0; i + 1 < crossings.size(); i += 2) {
      const int left = static_cast<int>(std::lround(crossings[i]));
      const int right = static_cast<int>(std::lround(crossings[i + 1]));
      if (right > left) {
        auto& row = rows[y - top];
        if (!row.empty() && row.back().right >= left)
          row.back().right = std::max<int16_t>(row.back().right, static_cast<int16_t>(right));
        else
          row.push_back({static_cast<int16_t>(left), static_cast<int16_t>(right)});
      }
    }
  }
  return region_from_rows(top, rows);
}

// ---- drawing -----------------------------------------------------------

enum class Verb { Frame = 0, Paint = 1, Erase = 2, Invert = 3, Fill = 4, FillColor = 5 };

struct PenSize { int h, v; };
PenSize pen_size(Globals* g) {
  const uint32_t port = current_port_address(g);
  return {s16(g, port + kPnSize + 2), s16(g, port + kPnSize)};
}

void draw_region(Globals* g, State* state, const Region& region, Verb verb, uint32_t pattern = 0) {
  Region shape = region;
  if (verb == Verb::Frame) {
    const PenSize size = pen_size(g);
    shape = subtract_regions(region, inset_region(region, size.h, size.v));
  }
  if ((verb == Verb::Frame || verb == Verb::Paint) && !classix_region_pen_visible(current_port(g)))
    return;
  if (verb == Verb::Fill && !pattern) {
    const uint32_t port = current_port_address(g);
    if (is_color(g) && deref(g, r32(g, port + kFillPixPat))) {
      verb = Verb::FillColor;
      pattern = r32(g, port + kFillPixPat);
    } else {
      pattern = port + kFillPat;
    }
  }
  Scratch rect(g, 8);
  for (const auto& band : shape.bands())
    for (const auto& span : band.spans) {
      write_rect(g, rect.address(), {band.top, span.left, band.bottom, span.right});
      switch (verb) {
        case Verb::Frame:
        case Verb::Paint: call(InterfaceLib_PaintRect, g, state, {rect.address()}); break;
        case Verb::Erase: call(InterfaceLib_EraseRect, g, state, {rect.address()}); break;
        case Verb::Invert: call(InterfaceLib_InvertRect, g, state, {rect.address()}); break;
        case Verb::Fill: call(InterfaceLib_FillRect, g, state, {rect.address(), pattern}); break;
        case Verb::FillColor: call(InterfaceLib_FillCRect, g, state, {rect.address(), pattern}); break;
      }
    }
}

Verb verb_of(uint32_t verb) { return verb <= 4 ? static_cast<Verb>(verb) : Verb::Paint; }

uint32_t make_owned_handle(Globals* g, State* state, uint32_t size) {
  return new_handle(g, state, size, true);
}

// ---- pixels ------------------------------------------------------------

// Reads one pixel of the current port as 16-bit RGB by copying it into a
// 1x1 32-bit pixmap, so any depth or GWorld works.
std::array<uint16_t, 3> read_port_pixel(Globals* g, State* state, int h, int v) {
  const uint32_t port = current_port_address(g);
  Scratch pixel(g, 4), map(g, sizeof(InterfaceLib::PixMap)), source(g, 8), dest(g, 8);
  auto& pm = *g->allocator.ToPointer<InterfaceLib::PixMap>(map.address());
  pm.baseAddr.Set(pixel.address());
  pm.rowBytes.Set(static_cast<int16_t>(0x8000 | 4));
  pm.bounds.top.Set(0); pm.bounds.left.Set(0); pm.bounds.bottom.Set(1); pm.bounds.right.Set(1);
  pm.hRes.Set(72 << 16); pm.vRes.Set(72 << 16);
  pm.pixelType.Set(16); pm.pixelSize.Set(32); pm.cmpCount.Set(3); pm.cmpSize.Set(8);
  write_rect(g, source.address(), {static_cast<int16_t>(v), static_cast<int16_t>(h),
                                   static_cast<int16_t>(v + 1), static_cast<int16_t>(h + 1)});
  write_rect(g, dest.address(), {0, 0, 1, 1});
  call(InterfaceLib_CopyBits, g, state, {port + kPortBits, map.address(), source.address(), dest.address(), 0, 0});
  const uint8_t* p = pixel.data();
  return {static_cast<uint16_t>(p[1] * 0x101), static_cast<uint16_t>(p[2] * 0x101),
          static_cast<uint16_t>(p[3] * 0x101)};
}

void write_rgb(Globals* g, uint32_t address, const std::array<uint16_t, 3>& rgb) {
  for (int i = 0; i < 3; ++i) w16(g, address + i * 2, rgb[i]);
}

// ---- pictures ----------------------------------------------------------

std::map<uint32_t, uint32_t> open_pictures;  // port -> picture handle
}  // namespace

// ---- rectangle and point arithmetic -------------------------------------

CLASSIX_TOOLBOX(SectRect) {
  const QRect a = read_rect(globals, state->r3), b = read_rect(globals, state->r4);
  QRect r{std::max(a.top, b.top), std::max(a.left, b.left), std::min(a.bottom, b.bottom),
          std::min(a.right, b.right)};
  const bool any = !r.empty() && !a.empty() && !b.empty();
  if (!any) r = {};
  write_rect(globals, state->r5, r);
  state->r3 = any;
}

CLASSIX_TOOLBOX(EqualRect) {
  const QRect a = read_rect(globals, state->r3), b = read_rect(globals, state->r4);
  state->r3 = a.top == b.top && a.left == b.left && a.bottom == b.bottom && a.right == b.right;
}

CLASSIX_TOOLBOX(EqualPt) { state->r3 = state->r3 == state->r4; }
CLASSIX_TOOLBOX(equalpt) { state->r3 = r32(globals, state->r3) == r32(globals, state->r4); }

static void sub_point(Globals* g, uint32_t source, uint32_t dest) {
  const uint32_t d = r32(g, dest);
  w32(g, dest, make_point(point_v(d) - point_v(source), point_h(d) - point_h(source)));
}
CLASSIX_TOOLBOX(SubPt) { sub_point(globals, state->r3, state->r4); }
CLASSIX_TOOLBOX(subpt) { sub_point(globals, r32(globals, state->r3), state->r4); }
CLASSIX_TOOLBOX(addpt) {
  const uint32_t s = r32(globals, state->r3), d = r32(globals, state->r4);
  w32(globals, state->r4, make_point(point_v(d) + point_v(s), point_h(d) + point_h(s)));
}

static uint32_t delta_point(uint32_t a, uint32_t b) {
  return make_point(point_v(a) - point_v(b), point_h(a) - point_h(b));
}
CLASSIX_TOOLBOX(DeltaPoint) { state->r3 = delta_point(state->r3, state->r4); }
CLASSIX_TOOLBOX(deltapoint) {
  state->r3 = delta_point(r32(globals, state->r3), r32(globals, state->r4));
}

static void points_to_rect(Globals* g, uint32_t a, uint32_t b, uint32_t dest) {
  write_rect(g, dest, {std::min(point_v(a), point_v(b)), std::min(point_h(a), point_h(b)),
                       std::max(point_v(a), point_v(b)), std::max(point_h(a), point_h(b))});
}
CLASSIX_TOOLBOX(Pt2Rect) { points_to_rect(globals, state->r3, state->r4, state->r5); }
CLASSIX_TOOLBOX(pt2rect) {
  points_to_rect(globals, r32(globals, state->r3), r32(globals, state->r4), state->r5);
}

static void point_to_angle(Globals* g, uint32_t rect, uint32_t point, uint32_t angle) {
  const QRect r = read_rect(g, rect);
  const double degrees = qd_angle(r, point_h(point), point_v(point));
  out16(g, angle, static_cast<uint16_t>(static_cast<int>(std::lround(degrees)) % 360));
}
CLASSIX_TOOLBOX(PtToAngle) { point_to_angle(globals, state->r3, state->r4, state->r5); }
CLASSIX_TOOLBOX(pttoangle) {
  point_to_angle(globals, state->r3, r32(globals, state->r4), state->r5);
}

static uint32_t pin_point(Globals* g, uint32_t rect, uint32_t point) {
  const QRect r = read_rect(g, rect);
  int v = point_v(point), h = point_h(point);
  v = std::max<int>(r.top, std::min<int>(v, r.bottom - 1));
  h = std::max<int>(r.left, std::min<int>(h, r.right - 1));
  return make_point(v, h);
}
CLASSIX_TOOLBOX(PinRect) { state->r3 = pin_point(globals, state->r3, state->r4); }
CLASSIX_TOOLBOX(pinrect) { state->r3 = pin_point(globals, state->r3, r32(globals, state->r4)); }

CLASSIX_TOOLBOX(ptinrect) {
  const uint32_t p = r32(globals, state->r3);
  const QRect r = read_rect(globals, state->r4);
  state->r3 = point_v(p) >= r.top && point_v(p) < r.bottom && point_h(p) >= r.left &&
              point_h(p) < r.right;
}
CLASSIX_TOOLBOX(ptinrgn) {
  state->r3 = call(InterfaceLib_PtInRgn, globals, state, {r32(globals, state->r3), state->r4});
}

static int scale_coord(int value, int from, int to) {
  return from ? static_cast<int>(static_cast<int64_t>(value) * to / from) : value;
}
static uint32_t map_point(const QRect& s, const QRect& d, uint32_t p) {
  return make_point(scale_coord(point_v(p) - s.top, s.bottom - s.top, d.bottom - d.top) + d.top,
                    scale_coord(point_h(p) - s.left, s.right - s.left, d.right - d.left) + d.left);
}

CLASSIX_TOOLBOX(ScalePt) {
  const QRect s = read_rect(globals, state->r4), d = read_rect(globals, state->r5);
  const uint32_t p = r32(globals, state->r3);
  int v = scale_coord(point_v(p), s.bottom - s.top, d.bottom - d.top);
  int h = scale_coord(point_h(p), s.right - s.left, d.right - d.left);
  if (point_v(p) && !v) v = 1;
  if (point_h(p) && !h) h = 1;
  w32(globals, state->r3, make_point(v, h));
}

CLASSIX_TOOLBOX(MapPt) {
  const QRect s = read_rect(globals, state->r4), d = read_rect(globals, state->r5);
  w32(globals, state->r3, map_point(s, d, r32(globals, state->r3)));
}

CLASSIX_TOOLBOX(MapRect) {
  const QRect s = read_rect(globals, state->r4), d = read_rect(globals, state->r5);
  const uint32_t a = state->r3;
  w32(globals, a, map_point(s, d, r32(globals, a)));
  w32(globals, a + 4, map_point(s, d, r32(globals, a + 4)));
}

CLASSIX_TOOLBOX(MapPoly) {
  const QRect s = read_rect(globals, state->r4), d = read_rect(globals, state->r5);
  const uint32_t p = deref(globals, state->r3);
  if (!valid(globals, p, 10)) return;
  const unsigned size = r16(globals, p);
  for (unsigned offset = 2; offset + 4 <= size; offset += 4)
    w32(globals, p + offset, map_point(s, d, r32(globals, p + offset)));
}

CLASSIX_TOOLBOX(OffsetPoly) {
  const uint32_t p = deref(globals, state->r3);
  if (!valid(globals, p, 10)) return;
  const int dh = static_cast<int16_t>(state->r4), dv = static_cast<int16_t>(state->r5);
  const unsigned size = r16(globals, p);
  for (unsigned offset = 2; offset + 4 <= size; offset += 4) {
    const uint32_t point = r32(globals, p + offset);
    w32(globals, p + offset, make_point(point_v(point) + dv, point_h(point) + dh));
  }
}

CLASSIX_TOOLBOX(MapRgn) {
  const QRect s = read_rect(globals, state->r4), d = read_rect(globals, state->r5);
  const Region source = classix_read_region(globals, state->r3);
  std::map<int, std::vector<Span>> rows;
  std::vector<Band> bands;
  for (const auto& band : source.bands()) {
    const int top = scale_coord(band.top - s.top, s.bottom - s.top, d.bottom - d.top) + d.top;
    const int bottom = scale_coord(band.bottom - s.top, s.bottom - s.top, d.bottom - d.top) + d.top;
    if (bottom <= top) continue;
    Band mapped{static_cast<int16_t>(top), static_cast<int16_t>(bottom), {}};
    for (const auto& span : band.spans) {
      const int left = scale_coord(span.left - s.left, s.right - s.left, d.right - d.left) + d.left;
      const int right = scale_coord(span.right - s.left, s.right - s.left, d.right - d.left) + d.left;
      if (right > left) mapped.spans.push_back({static_cast<int16_t>(left), static_cast<int16_t>(right)});
    }
    if (mapped.spans.empty()) continue;
    if (!bands.empty() && bands.back().bottom > mapped.top) mapped.top = bands.back().bottom;
    if (mapped.bottom > mapped.top) bands.push_back(mapped);
  }
  Region result;
  if (classic_region::make_region(bands, result)) classix_write_region(globals, state->r3, result);
}

CLASSIX_TOOLBOX(SlopeFromAngle) {
  const double degrees = static_cast<int16_t>(state->r3);
  const double slope = -std::tan(degrees * M_PI / 180);
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(std::clamp(slope, -32767.0, 32767.0) * 65536));
}

CLASSIX_TOOLBOX(AngleFromSlope) {
  const double slope = static_cast<int32_t>(state->r3) / 65536.0;
  double degrees = std::atan(-slope) * 180 / M_PI;
  if (degrees <= 0) degrees += 180;
  state->r3 = static_cast<uint32_t>(std::lround(degrees));
}

// ---- regions -----------------------------------------------------------

CLASSIX_TOOLBOX(InsetRgn) {
  const Region source = classix_read_region(globals, state->r3);
  classix_write_region(globals, state->r3,
                       inset_region(source, static_cast<int16_t>(state->r4), static_cast<int16_t>(state->r5)));
}

CLASSIX_TOOLBOX(FrameRgn) { draw_region(globals, state, classix_read_region(globals, state->r3), Verb::Frame); }
CLASSIX_TOOLBOX(PaintRgn) { draw_region(globals, state, classix_read_region(globals, state->r3), Verb::Paint); }
CLASSIX_TOOLBOX(EraseRgn) { draw_region(globals, state, classix_read_region(globals, state->r3), Verb::Erase); }
CLASSIX_TOOLBOX(InvertRgn) { draw_region(globals, state, classix_read_region(globals, state->r3), Verb::Invert); }
CLASSIX_TOOLBOX(FillRgn) {
  draw_region(globals, state, classix_read_region(globals, state->r3), Verb::Fill, state->r4);
}
CLASSIX_TOOLBOX(FillCRgn) {
  draw_region(globals, state, classix_read_region(globals, state->r3), Verb::FillColor, state->r4);
}

// ---- ovals, round rects, arcs, polygons ---------------------------------

CLASSIX_TOOLBOX(EraseOval) { draw_region(globals, state, oval_region(read_rect(globals, state->r3)), Verb::Erase); }
CLASSIX_TOOLBOX(InvertOval) { draw_region(globals, state, oval_region(read_rect(globals, state->r3)), Verb::Invert); }
CLASSIX_TOOLBOX(FillOval) {
  draw_region(globals, state, oval_region(read_rect(globals, state->r3)), Verb::Fill, state->r4);
}
CLASSIX_TOOLBOX(FillCOval) {
  draw_region(globals, state, oval_region(read_rect(globals, state->r3)), Verb::FillColor, state->r4);
}

static Region round_rect_args(Globals* g, State* s) {
  return round_rect_region(read_rect(g, s->r3), static_cast<int16_t>(s->r4), static_cast<int16_t>(s->r5));
}
CLASSIX_TOOLBOX(PaintRoundRect) { draw_region(globals, state, round_rect_args(globals, state), Verb::Paint); }
CLASSIX_TOOLBOX(EraseRoundRect) { draw_region(globals, state, round_rect_args(globals, state), Verb::Erase); }
CLASSIX_TOOLBOX(InvertRoundRect) { draw_region(globals, state, round_rect_args(globals, state), Verb::Invert); }
CLASSIX_TOOLBOX(FillRoundRect) {
  draw_region(globals, state, round_rect_args(globals, state), Verb::Fill, state->r6);
}
CLASSIX_TOOLBOX(FillCRoundRect) {
  draw_region(globals, state, round_rect_args(globals, state), Verb::FillColor, state->r6);
}

static void draw_arc(Globals* g, State* s, Verb verb, uint32_t pattern = 0) {
  const QRect r = read_rect(g, s->r3);
  Region oval = oval_region(r);
  if (verb == Verb::Frame) {
    if (!classix_region_pen_visible(current_port(g))) return;
    const PenSize size = pen_size(g);
    oval = subtract_regions(oval, inset_region(oval, size.h, size.v));
    verb = Verb::Paint;
  }
  draw_region(g, s, wedge_of(oval, r, static_cast<int16_t>(s->r4), static_cast<int16_t>(s->r5)), verb, pattern);
}
CLASSIX_TOOLBOX(FrameArc) { draw_arc(globals, state, Verb::Frame); }
CLASSIX_TOOLBOX(PaintArc) { draw_arc(globals, state, Verb::Paint); }
CLASSIX_TOOLBOX(EraseArc) { draw_arc(globals, state, Verb::Erase); }
CLASSIX_TOOLBOX(InvertArc) { draw_arc(globals, state, Verb::Invert); }
CLASSIX_TOOLBOX(FillArc) { draw_arc(globals, state, Verb::Fill, state->r6); }
CLASSIX_TOOLBOX(FillCArc) { draw_arc(globals, state, Verb::FillColor, state->r6); }

CLASSIX_TOOLBOX(InvertPoly) { draw_region(globals, state, poly_region(globals, state->r3), Verb::Invert); }
CLASSIX_TOOLBOX(FillPoly) { draw_region(globals, state, poly_region(globals, state->r3), Verb::Fill, state->r4); }
CLASSIX_TOOLBOX(FillCPoly) {
  draw_region(globals, state, poly_region(globals, state->r3), Verb::FillColor, state->r4);
}

// ---- standard bottleneck procedures --------------------------------------

CLASSIX_TOOLBOX(StdRect) {
  const uint32_t rect = state->r4;
  switch (state->r3 & 0xff) {
    case 0: call(InterfaceLib_FrameRect, globals, state, {rect}); break;
    case 1: call(InterfaceLib_PaintRect, globals, state, {rect}); break;
    case 2: call(InterfaceLib_EraseRect, globals, state, {rect}); break;
    case 3: call(InterfaceLib_InvertRect, globals, state, {rect}); break;
    default: draw_region(globals, state, rect_region(read_rect(globals, rect)), Verb::Fill); break;
  }
}

CLASSIX_TOOLBOX(StdOval) {
  const uint32_t verb = state->r3 & 0xff, rect = state->r4;
  if (verb == 0) call(InterfaceLib_FrameOval, globals, state, {rect});
  else if (verb == 1) call(InterfaceLib_PaintOval, globals, state, {rect});
  else draw_region(globals, state, oval_region(read_rect(globals, rect)), verb_of(verb));
}

CLASSIX_TOOLBOX(StdRRect) {
  const uint32_t verb = state->r3 & 0xff;
  if (verb == 0) {
    call(InterfaceLib_FrameRoundRect, globals, state, {state->r4, state->r5, state->r6});
    return;
  }
  draw_region(globals, state,
              round_rect_region(read_rect(globals, state->r4), static_cast<int16_t>(state->r5),
                                static_cast<int16_t>(state->r6)),
              verb_of(verb));
}

CLASSIX_TOOLBOX(StdArc) {
  State shifted = *state;
  shifted.r3 = state->r4;
  shifted.r4 = state->r5;
  shifted.r5 = state->r6;
  shifted.r6 = 0;
  draw_arc(globals, &shifted, verb_of(state->r3 & 0xff));
}

CLASSIX_TOOLBOX(StdPoly) {
  const uint32_t verb = state->r3 & 0xff, poly = state->r4;
  if (verb == 0) call(InterfaceLib_FramePoly, globals, state, {poly});
  else if (verb == 1) call(InterfaceLib_PaintPoly, globals, state, {poly});
  else if (verb == 2) call(InterfaceLib_ErasePoly, globals, state, {poly});
  else draw_region(globals, state, poly_region(globals, poly), verb_of(verb));
}

CLASSIX_TOOLBOX(StdRgn) {
  draw_region(globals, state, classix_read_region(globals, state->r4), verb_of(state->r3 & 0xff));
}

CLASSIX_TOOLBOX(StdLine) {
  call(InterfaceLib_LineTo, globals, state, {static_cast<uint32_t>(point_h(state->r3)),
                                              static_cast<uint32_t>(point_v(state->r3))});
}
CLASSIX_TOOLBOX(stdline) {
  const uint32_t p = r32(globals, state->r3);
  call(InterfaceLib_LineTo, globals, state, {static_cast<uint32_t>(point_h(p)), static_cast<uint32_t>(point_v(p))});
}

CLASSIX_TOOLBOX(StdComment) {}
CLASSIX_TOOLBOX(PicComment) {}
CLASSIX_TOOLBOX(StdPutPic) {}
CLASSIX_TOOLBOX(StdGetPic) {
  const uint32_t size = static_cast<int16_t>(state->r4) > 0 ? static_cast<int16_t>(state->r4) : 0;
  if (valid(globals, state->r3, size)) std::memset(ptr(globals, state->r3), 0, size);
}

static uint32_t vector_or_zero(Globals* g, const char* name) {
  try { return classix_toolbox_vector(g, name); }
  catch (...) { return 0; }
}

static void set_std_procs(Globals* g, uint32_t procs, bool color) {
  static const char* const kNames[] = {"StdText", "StdLine", "StdRect", "StdRRect", "StdOval",
                                       "StdArc", "StdPoly", "StdRgn", "StdBits", "StdComment",
                                       "StdTxMeas", "StdGetPic", "StdPutPic"};
  if (!valid(g, procs, color ? 80 : 52)) return;
  for (size_t i = 0; i < 13; ++i) w32(g, procs + i * 4, vector_or_zero(g, kNames[i]));
  if (color)
    for (size_t i = 13; i < 20; ++i) w32(g, procs + i * 4, 0);
}
CLASSIX_TOOLBOX(SetStdProcs) { set_std_procs(globals, state->r3, false); }
CLASSIX_TOOLBOX(SetStdCProcs) { set_std_procs(globals, state->r3, true); }

// ---- pen and port --------------------------------------------------------

CLASSIX_TOOLBOX(GetPen) { out32(globals, state->r3, r32(globals, current_port_address(globals) + kPnLoc)); }

static void read_pen_pattern(Globals* g, uint8_t out[8]) {
  const uint32_t port = current_port_address(g);
  const auto saved = g->penPatterns.find(port);
  if (saved != g->penPatterns.end()) std::memcpy(out, saved->second.pat, 8);
  else if (!is_color(g)) std::memcpy(out, ptr(g, port + kPnPat), 8);
  else std::memset(out, 0xff, 8);
}

CLASSIX_TOOLBOX(GetPenState) {
  const uint32_t port = current_port_address(globals), out = state->r3;
  if (!valid(globals, out, 18)) return;
  w32(globals, out, r32(globals, port + kPnLoc));
  w32(globals, out + 4, r32(globals, port + kPnSize));
  w16(globals, out + 8, r16(globals, port + kPnMode));
  read_pen_pattern(globals, ptr(globals, out + 10));
}

CLASSIX_TOOLBOX(SetPenState) {
  const uint32_t in = state->r3;
  if (!valid(globals, in, 18)) return;
  const uint32_t location = r32(globals, in), size = r32(globals, in + 4);
  call(InterfaceLib_MoveTo, globals, state, {static_cast<uint32_t>(point_h(location)),
                                              static_cast<uint32_t>(point_v(location))});
  call(InterfaceLib_PenSize, globals, state, {static_cast<uint32_t>(point_h(size)),
                                               static_cast<uint32_t>(point_v(size))});
  call(InterfaceLib_PenMode, globals, state, {r16(globals, in + 8)});
  call(InterfaceLib_PenPat, globals, state, {in + 10});
}

// BackPat on a colour port goes through a cached type-0 PixPat, as Color
// QuickDraw does, so EraseRect sees it.
CLASSIX_TOOLBOX(BackPat) {
  const uint32_t port = current_port_address(globals);
  if (!valid(globals, state->r3, 8)) return;
  if (!is_color(globals)) {
    std::memcpy(ptr(globals, port + kBkPat), ptr(globals, state->r3), 8);
    return;
  }
  static std::map<uint64_t, uint32_t> cache;
  uint64_t key = 0;
  for (int i = 0; i < 8; ++i) key = key << 8 | r8(globals, state->r3 + i);
  if (key == 0) {
    globals->pixPatBackgrounds.erase(port);
    w32(globals, port + kBkPat, 0);
    return;
  }
  uint32_t& handle = cache[key];
  if (!handle || !valid(globals, deref(globals, handle), 28) || r16(globals, deref(globals, handle)) != 0) {
    handle = make_owned_handle(globals, state, 28);
    if (!handle) return;
    std::memcpy(ptr(globals, deref(globals, handle) + 20), ptr(globals, state->r3), 8);
  }
  call(InterfaceLib_BackPixPat, globals, state, {handle});
}

CLASSIX_TOOLBOX(GetClip) {
  const uint32_t clip = r32(globals, current_port_address(globals) + kClipRgn);
  if (clip && state->r3) call(InterfaceLib_CopyRgn, globals, state, {clip, state->r3});
}

CLASSIX_TOOLBOX(SetClip) {
  if (!state->r3) return;
  auto& port = current_port(globals);
  const uint32_t clip = port.IsColor()
      ? port.color.clipRgn.Get() : port.gray.clipRgn.Get();
  if (!clip) return;

  const Region requested = classix_read_region(globals, state->r3);
  classix_write_region(globals, clip, requested);

  const uint32_t visible = port.IsColor()
      ? port.color.visRgn.Get() : port.gray.visRgn.Get();
  CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
  if (!context) throw std::runtime_error("SetClip requires a graphics context");
  const CGFloat height = CGBitmapContextGetHeight(context);
  globals->grafPorts.SetClipRects(
      port, classix_region_rects(requested, height),
      visible ? classix_region_rects(classix_read_region(globals, visible), height)
              : std::vector<CGRect>{},
      visible != 0);
}

CLASSIX_TOOLBOX(PortSize) {
  const uint32_t rect = current_port_address(globals) + kPortRect;
  QRect r = read_rect(globals, rect);
  r.right = static_cast<int16_t>(r.left + static_cast<int16_t>(state->r3));
  r.bottom = static_cast<int16_t>(r.top + static_cast<int16_t>(state->r4));
  write_rect(globals, rect, r);
}

CLASSIX_TOOLBOX(MovePortTo) {
  const uint32_t port = current_port_address(globals);
  const QRect rect = read_rect(globals, port + kPortRect);
  uint32_t bounds = port + kPortBits + 6;
  if (is_color(globals)) {
    const uint32_t map = deref(globals, r32(globals, port + kPortBits));
    if (!valid(globals, map, 14)) return;
    bounds = map + 6;
  }
  QRect b = read_rect(globals, bounds);
  const int width = b.right - b.left, height = b.bottom - b.top;
  b.left = static_cast<int16_t>(rect.left - static_cast<int16_t>(state->r3));
  b.top = static_cast<int16_t>(rect.top - static_cast<int16_t>(state->r4));
  b.right = static_cast<int16_t>(b.left + width);
  b.bottom = static_cast<int16_t>(b.top + height);
  write_rect(globals, bounds, b);
}

static void init_port(Globals* g, State* state, uint32_t port) {
  call(InterfaceLib_SetPort, g, state, {port});
  call(InterfaceLib_PenNormal, g, state);
  call(InterfaceLib_MoveTo, g, state, {0, 0});
  call(InterfaceLib_TextFont, g, state, {0});
  call(InterfaceLib_TextFace, g, state, {0});
  call(InterfaceLib_TextSize, g, state, {0});
}
CLASSIX_TOOLBOX(InitPort) { init_port(globals, state, state->r3); }
CLASSIX_TOOLBOX(InitCPort) { init_port(globals, state, state->r3); }

CLASSIX_TOOLBOX(SetPortPix) {
  if (is_color(globals)) w32(globals, current_port_address(globals) + kPortBits, state->r3);
}
CLASSIX_TOOLBOX(GrafDevice) {}
CLASSIX_TOOLBOX(ColorBit) { w16(globals, current_port_address(globals) + kColrBit, static_cast<uint16_t>(state->r3)); }
CLASSIX_TOOLBOX(HiliteColor) {}
CLASSIX_TOOLBOX(OpColor) {}
CLASSIX_TOOLBOX(SetPortCustomXFerProc) { state->r3 = err(kUnimpErr); }

// ---- patterns ------------------------------------------------------------

static uint32_t get_resource(Globals* g, State* state, uint32_t type, int16_t id) {
  return call(InterfaceLib_GetResource, g, state, {type, static_cast<uint32_t>(id)});
}

CLASSIX_TOOLBOX(GetPattern) { state->r3 = get_resource(globals, state, 'PAT ', static_cast<int16_t>(state->r3)); }

CLASSIX_TOOLBOX(GetIndPattern) {
  const uint32_t out = state->r3;
  const int index = static_cast<int16_t>(state->r5);
  const uint32_t list = get_resource(globals, state, 'PAT#', static_cast<int16_t>(state->r4));
  const uint32_t data = deref(globals, list);
  if (!valid(globals, out, 8) || !valid(globals, data, 2)) return;
  const int count = r16(globals, data);
  if (index < 1 || index > count || !valid(globals, data + 2 + (index - 1) * 8, 8)) return;
  std::memcpy(ptr(globals, out), ptr(globals, data + 2 + (index - 1) * 8), 8);
}

// ---- pixel maps, pixel patterns, devices ------------------------------------

static uint32_t main_pixmap(Globals* g) {
  const uint32_t device = deref(g, g->mainDeviceHandle);
  if (!valid(g, device, 26)) return 0;
  const uint32_t map = deref(g, r32(g, device + 22));
  return valid(g, map, sizeof(InterfaceLib::PixMap)) ? map : 0;
}

static uint32_t copy_handle(Globals* g, State* state, uint32_t handle) {
  const uint32_t data = deref(g, handle);
  const uint32_t size = handle_size(g, state, handle);
  if (!data || !size || !valid(g, data, size)) return 0;
  std::vector<uint8_t> bytes(ptr(g, data), ptr(g, data) + size);
  return handle_from_bytes(g, state, bytes.data(), size);
}

CLASSIX_TOOLBOX(NewPixMap) {
  const uint32_t handle = new_handle(globals, state, sizeof(InterfaceLib::PixMap));
  if (!handle) { state->r3 = 0; return; }
  const uint32_t map = deref(globals, handle);
  auto& pm = *globals->allocator.ToPointer<InterfaceLib::PixMap>(map);
  if (const uint32_t source = main_pixmap(globals)) {
    std::memcpy(ptr(globals, map), ptr(globals, source), sizeof(InterfaceLib::PixMap));
    pm.pmTable.Set(copy_handle(globals, state, pm.pmTable.Get()));
  } else {
    pm.rowBytes.Set(static_cast<int16_t>(0x8000));
    pm.hRes.Set(72 << 16); pm.vRes.Set(72 << 16);
    pm.pixelType.Set(16); pm.pixelSize.Set(32); pm.cmpCount.Set(3); pm.cmpSize.Set(8);
    pm.pmTable.Set(new_handle(globals, state, 8));
  }
  pm.baseAddr.Set(0);
  pm.bounds.top.Set(0); pm.bounds.left.Set(0); pm.bounds.bottom.Set(0); pm.bounds.right.Set(0);
  pm.rowBytes.Set(static_cast<int16_t>(0x8000));
  state->r3 = handle;
}

CLASSIX_TOOLBOX(DisposePixMap) {
  const uint32_t map = deref(globals, state->r3);
  if (valid(globals, map, sizeof(InterfaceLib::PixMap))) {
    const uint32_t table = r32(globals, map + 42);
    if (table) call(InterfaceLib_DisposeCTable, globals, state, {table});
  }
  if (state->r3) call(InterfaceLib_DisposeHandle, globals, state, {state->r3});
}

CLASSIX_TOOLBOX(CopyPixMap) {
  const uint32_t src = deref(globals, state->r3), dst = deref(globals, state->r4);
  constexpr uint32_t size = sizeof(InterfaceLib::PixMap);
  if (!valid(globals, src, size) || !valid(globals, dst, size)) return;
  const uint32_t old_table = r32(globals, dst + 42);
  std::memmove(ptr(globals, dst), ptr(globals, src), size);
  uint32_t table = old_table;
  const uint32_t src_table = r32(globals, src + 42);
  if (src_table && old_table) {
    const uint32_t bytes = handle_size(globals, state, src_table);
    if (set_handle_size(globals, state, old_table, bytes) == 0)
      std::memmove(ptr(globals, deref(globals, old_table)), ptr(globals, deref(globals, src_table)), bytes);
  } else if (src_table) {
    table = copy_handle(globals, state, src_table);
  }
  w32(globals, dst + 42, table);
}

CLASSIX_TOOLBOX(NewPixPat) {
  const uint32_t handle = new_handle(globals, state, 28);
  if (!handle) { state->r3 = 0; return; }
  State inner = *state;
  InterfaceLib_NewPixMap(globals, &inner);
  const uint32_t pat = deref(globals, handle);
  w16(globals, pat, 1);
  w32(globals, pat + 2, inner.r3);
  w32(globals, pat + 6, new_handle(globals, state, 0));
  w16(globals, pat + 14, 0xffff);
  std::memset(ptr(globals, pat + 20), 0xff, 8);
  state->r3 = handle;
}

CLASSIX_TOOLBOX(CopyPixPat) {
  const uint32_t src = deref(globals, state->r3), dst = deref(globals, state->r4);
  if (!valid(globals, src, 28) || !valid(globals, dst, 28)) return;
  w16(globals, dst, r16(globals, src));
  std::memcpy(ptr(globals, dst + 20), ptr(globals, src + 20), 8);
  const uint32_t src_map = r32(globals, src + 2), dst_map = r32(globals, dst + 2);
  if (src_map && dst_map) call(InterfaceLib_CopyPixMap, globals, state, {src_map, dst_map});
  const uint32_t src_data = r32(globals, src + 6), dst_data = r32(globals, dst + 6);
  if (src_data && dst_data) {
    const uint32_t bytes = handle_size(globals, state, src_data);
    if (set_handle_size(globals, state, dst_data, bytes) == 0 && bytes)
      std::memmove(ptr(globals, deref(globals, dst_data)), ptr(globals, deref(globals, src_data)), bytes);
  }
  w16(globals, dst + 14, 0xffff);
}

// An RGB pattern is an 8x8 32-bit pixel pattern of one colour.
CLASSIX_TOOLBOX(MakeRGBPat) {
  const uint32_t pat = deref(globals, state->r3);
  if (!valid(globals, pat, 28) || !valid(globals, state->r4, 6)) return;
  uint32_t map_handle = r32(globals, pat + 2);
  if (!valid(globals, deref(globals, map_handle), sizeof(InterfaceLib::PixMap))) {
    State inner = *state;
    InterfaceLib_NewPixMap(globals, &inner);
    map_handle = inner.r3;
    w32(globals, pat + 2, map_handle);
  }
  uint32_t data = r32(globals, pat + 6);
  if (!data) { data = new_handle(globals, state, 256); w32(globals, pat + 6, data); }
  else if (set_handle_size(globals, state, data, 256) != 0) return;
  auto& pm = *globals->allocator.ToPointer<InterfaceLib::PixMap>(deref(globals, map_handle));
  pm.baseAddr.Set(0);
  pm.rowBytes.Set(static_cast<int16_t>(0x8000 | 32));
  pm.bounds.top.Set(0); pm.bounds.left.Set(0); pm.bounds.bottom.Set(8); pm.bounds.right.Set(8);
  pm.packType.Set(0); pm.packSize.Set(0);
  pm.pixelType.Set(16); pm.pixelSize.Set(32); pm.cmpCount.Set(3); pm.cmpSize.Set(8);
  const uint8_t r = r8(globals, state->r4), g = r8(globals, state->r4 + 2), b = r8(globals, state->r4 + 4);
  uint8_t* pixels = ptr(globals, deref(globals, data));
  for (int i = 0; i < 64; ++i) {
    pixels[i * 4] = 0; pixels[i * 4 + 1] = r; pixels[i * 4 + 2] = g; pixels[i * 4 + 3] = b;
  }
  w16(globals, pat, 1);
  w16(globals, pat + 14, 0xffff);
  // The mono fallback: black for dark colours, white for light ones.
  std::memset(ptr(globals, pat + 20), (r * 30 + g * 59 + b * 11) / 100 < 128 ? 0xff : 0, 8);
}

CLASSIX_TOOLBOX(NewGDevice) {
  const uint32_t handle = new_handle(globals, state, 62);
  if (!handle) { state->r3 = 0; return; }
  const uint32_t device = deref(globals, handle);
  w16(globals, device, static_cast<uint16_t>(state->r3));  // gdRefNum
  w16(globals, device + 4, static_cast<uint16_t>(state->r4 == 0xffffffff ? 0 : 2));  // gdType
  State inner = *state;
  InterfaceLib_NewPixMap(globals, &inner);
  w32(globals, device + 22, inner.r3);
  w32(globals, device + 40, 0);
  state->r3 = handle;
}

CLASSIX_TOOLBOX(InitGDevice) { state->r3 = 0; }

CLASSIX_TOOLBOX(DisposeGDevice) {
  const uint32_t device = deref(globals, state->r3);
  if (!state->r3 || state->r3 == globals->mainDeviceHandle) return;
  if (valid(globals, device, 26)) {
    const uint32_t map = r32(globals, device + 22);
    if (map) call(InterfaceLib_DisposePixMap, globals, state, {map});
  }
  call(InterfaceLib_DisposeHandle, globals, state, {state->r3});
}

CLASSIX_TOOLBOX(GetMaxDevice) { state->r3 = globals->mainDeviceHandle; }

// DeviceLoop calls the drawing procedure once, for the one screen.
CLASSIX_TOOLBOX(DeviceLoop) {
  const uint32_t procedure = state->r4, user_data = state->r5;
  if (!procedure) return;
  const uint32_t device = globals->mainDeviceHandle;
  uint32_t depth = 32;
  if (const uint32_t map = main_pixmap(globals)) depth = r16(globals, map + 32);
  const uint32_t flags = 0x0001;  // singleDevice-like: colour device
  classix_toolbox_call_guest(globals, state, procedure, 0x3E80, {depth, flags, device, user_data});
}

CLASSIX_TOOLBOX(ScreenRes) {
  out16(globals, state->r3, 72);
  out16(globals, state->r4, 72);
}

CLASSIX_TOOLBOX(GetMaskTable) {
  static uint32_t table = 0;
  if (!table) {
    table = new_ptr(globals, state, 96);
    if (table) {
      for (int i = 0; i < 16; ++i) {
        w16(globals, table + i * 2, static_cast<uint16_t>(0xffff << (16 - i)));  // right masks
        w16(globals, table + 32 + i * 2, static_cast<uint16_t>(0x8000 >> i));      // bit table
        w16(globals, table + 64 + i * 2, static_cast<uint16_t>(0xffff >> i));     // left masks
      }
      w16(globals, table, 0);
    }
  }
  state->r3 = table;
}

// ---- cursors -------------------------------------------------------------

CLASSIX_TOOLBOX(GetCCursor) {
  const uint32_t resource = get_resource(globals, state, 'crsr', static_cast<int16_t>(state->r3));
  state->r3 = resource ? copy_handle(globals, state, resource) : 0;
}

CLASSIX_TOOLBOX(SetCCursor) {
  const uint32_t cursor = deref(globals, state->r3);
  if (valid(globals, cursor, 20 + 68)) call(InterfaceLib_SetCursor, globals, state, {cursor + 20});
}

CLASSIX_TOOLBOX(DisposeCCursor) {
  if (state->r3) call(InterfaceLib_DisposeHandle, globals, state, {state->r3});
}

CLASSIX_TOOLBOX(AllocCursor) {}
CLASSIX_TOOLBOX(ObscureCursor) {}
CLASSIX_TOOLBOX(ShieldCursor) {}
CLASSIX_TOOLBOX(shieldcursor) {}

// ---- pixels ----------------------------------------------------------------

CLASSIX_TOOLBOX(GetCPixel) {
  const auto rgb = read_port_pixel(globals, state, static_cast<int16_t>(state->r3), static_cast<int16_t>(state->r4));
  if (valid(globals, state->r5, 6)) write_rgb(globals, state->r5, rgb);
}

CLASSIX_TOOLBOX(GetPixel) {
  const auto rgb = read_port_pixel(globals, state, static_cast<int16_t>(state->r3), static_cast<int16_t>(state->r4));
  state->r3 = (rgb[0] + rgb[1] + rgb[2]) / 3 < 0x8000;
}

CLASSIX_TOOLBOX(SetCPixel) {
  if (!valid(globals, state->r5, 6)) return;
  Scratch saved(globals, 6), rect(globals, 8), black(globals, 8);
  call(InterfaceLib_GetForeColor, globals, state, {saved.address()});
  call(InterfaceLib_RGBForeColor, globals, state, {state->r5});
  const int16_t h = static_cast<int16_t>(state->r3), v = static_cast<int16_t>(state->r4);
  write_rect(globals, rect.address(), {v, h, static_cast<int16_t>(v + 1), static_cast<int16_t>(h + 1)});
  std::memset(black.data(), 0xff, 8);
  call(InterfaceLib_FillRect, globals, state, {rect.address(), black.address()});
  call(InterfaceLib_RGBForeColor, globals, state, {saved.address()});
}

// ---- packing and hex -------------------------------------------------------

CLASSIX_TOOLBOX(PackBits) {
  const uint32_t src_ptr = state->r3, dst_ptr = state->r4;
  const int count = static_cast<int16_t>(state->r5);
  uint32_t src = r32(globals, src_ptr), dst = r32(globals, dst_ptr);
  int i = 0;
  while (i < count) {
    int run = 1;
    while (i + run < count && run < 128 && r8(globals, src + i + run) == r8(globals, src + i)) ++run;
    if (run >= 2) {
      w8(globals, dst++, static_cast<uint8_t>(1 - run));
      w8(globals, dst++, r8(globals, src + i));
      i += run;
      continue;
    }
    int literal = 1;
    while (i + literal < count && literal < 128 &&
           !(i + literal + 1 < count && r8(globals, src + i + literal) == r8(globals, src + i + literal + 1)))
      ++literal;
    w8(globals, dst++, static_cast<uint8_t>(literal - 1));
    for (int k = 0; k < literal; ++k) w8(globals, dst++, r8(globals, src + i + k));
    i += literal;
  }
  w32(globals, src_ptr, src + count);
  w32(globals, dst_ptr, dst);
}

CLASSIX_TOOLBOX(UnpackBits) {
  const uint32_t src_ptr = state->r3, dst_ptr = state->r4;
  const int count = static_cast<int16_t>(state->r5);
  uint32_t src = r32(globals, src_ptr), dst = r32(globals, dst_ptr);
  int written = 0;
  while (written < count) {
    const int8_t flag = static_cast<int8_t>(r8(globals, src++));
    if (flag == -128) continue;
    if (flag >= 0) {
      for (int k = 0; k <= flag && written < count; ++k, ++written) w8(globals, dst++, r8(globals, src++));
    } else {
      const uint8_t value = r8(globals, src++);
      for (int k = 0; k < 1 - flag && written < count; ++k, ++written) w8(globals, dst++, value);
    }
  }
  w32(globals, src_ptr, src);
  w32(globals, dst_ptr, dst);
}

static void stuff_hex(Globals* g, uint32_t dest, const std::string& hex) {
  for (size_t i = 0; i + 1 < hex.size(); i += 2) {
    const uint8_t value = static_cast<uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16));
    w8(g, dest + i / 2, value);
  }
}
CLASSIX_TOOLBOX(StuffHex) { stuff_hex(globals, state->r3, pstring(globals, state->r4)); }
CLASSIX_TOOLBOX(stuffhex) { stuff_hex(globals, state->r3, c_string(globals, state->r4)); }

// ---- masks -----------------------------------------------------------------

namespace {
// Flood-fills 1-bit pixels: a destination bit is set where the fill from the
// seed points reaches through 0 bits of the source.
void flood_mask(Globals* g, uint32_t src, uint32_t dst, int src_row, int dst_row, int width, int height,
                const std::vector<std::pair<int, int>>& seeds, bool from_edges) {
  auto bit = [&](uint32_t base, int row_bytes, int x, int y) {
    return (r8(g, base + y * row_bytes + x / 8) >> (7 - x % 8)) & 1;
  };
  const auto filled = classic_bitmap_mask::flood_background(
      width, height, seeds, from_edges,
      [&](int x, int y) { return bit(src, src_row, x, y) != 0; });
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const bool set = from_edges ? !filled[static_cast<size_t>(y) * width + x]
                                  : filled[static_cast<size_t>(y) * width + x] || bit(src, src_row, x, y);
      const uint32_t byte = dst + y * dst_row + x / 8;
      const uint8_t mask = static_cast<uint8_t>(0x80 >> (x % 8));
      w8(g, byte, set ? (r8(g, byte) | mask) : (r8(g, byte) & ~mask));
    }
}
}  // namespace

// SeedFill(srcPtr, dstPtr, srcRow, dstRow, height, words, seedH, seedV)
CLASSIX_TOOLBOX(SeedFill) {
  flood_mask(globals, state->r3, state->r4, static_cast<int16_t>(state->r5), static_cast<int16_t>(state->r6),
             static_cast<int16_t>(state->r8) * 16, static_cast<int16_t>(state->r7),
             {{static_cast<int16_t>(state->r9), static_cast<int16_t>(state->r10)}}, false);
}

// CalcMask(srcPtr, dstPtr, srcRow, dstRow, height, words)
CLASSIX_TOOLBOX(CalcMask) {
  flood_mask(globals, state->r3, state->r4, static_cast<int16_t>(state->r5), static_cast<int16_t>(state->r6),
             static_cast<int16_t>(state->r8) * 16, static_cast<int16_t>(state->r7), {}, true);
}

namespace {
// The colour versions build a 1-bit mask from a rectangle of a BitMap or
// PixMap: pixels matching the seed's (or the edge's) colour are fillable.
void color_mask(Globals* g, State* state, uint32_t src_bits, uint32_t dst_bits, uint32_t src_rect,
                uint32_t dst_rect, int seed_h, int seed_v, bool from_edges) {
  const QRect s = read_rect(g, src_rect), d = read_rect(g, dst_rect);
  const int width = s.right - s.left, height = s.bottom - s.top;
  if (width <= 0 || height <= 0) return;
  Scratch pixels(g, static_cast<size_t>(width) * height * 4), map(g, sizeof(InterfaceLib::PixMap)), rect(g, 8);
  auto& pm = *g->allocator.ToPointer<InterfaceLib::PixMap>(map.address());
  pm.baseAddr.Set(pixels.address());
  pm.rowBytes.Set(static_cast<int16_t>(0x8000 | (width * 4)));
  pm.bounds.bottom.Set(static_cast<int16_t>(height)); pm.bounds.right.Set(static_cast<int16_t>(width));
  pm.hRes.Set(72 << 16); pm.vRes.Set(72 << 16);
  pm.pixelType.Set(16); pm.pixelSize.Set(32); pm.cmpCount.Set(3); pm.cmpSize.Set(8);
  write_rect(g, rect.address(), {0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)});
  call(InterfaceLib_CopyBits, g, state, {src_bits, map.address(), src_rect, rect.address(), 0, 0});
  auto colour = [&](int x, int y) {
    const uint8_t* p = pixels.data() + (static_cast<size_t>(y) * width + x) * 4;
    return uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3];
  };
  const int sx = std::clamp(seed_h - s.left, 0, width - 1), sy = std::clamp(seed_v - s.top, 0, height - 1);
  const uint32_t target = from_edges ? colour(0, 0) : colour(sx, sy);
  std::vector<uint8_t> filled(static_cast<size_t>(width) * height, 0);
  std::vector<std::pair<int, int>> stack;
  if (from_edges) {
    for (int x = 0; x < width; ++x) { stack.push_back({x, 0}); stack.push_back({x, height - 1}); }
    for (int y = 0; y < height; ++y) { stack.push_back({0, y}); stack.push_back({width - 1, y}); }
  } else {
    stack.push_back({sx, sy});
  }
  while (!stack.empty()) {
    const auto [x, y] = stack.back();
    stack.pop_back();
    if (x < 0 || y < 0 || x >= width || y >= height) continue;
    uint8_t& done = filled[static_cast<size_t>(y) * width + x];
    if (done || colour(x, y) != target) continue;
    done = 1;
    stack.push_back({x + 1, y}); stack.push_back({x - 1, y});
    stack.push_back({x, y + 1}); stack.push_back({x, y - 1});
  }
  // The destination is a 1-bit BitMap.
  const uint32_t base = r32(g, dst_bits);
  const int row_bytes = r16(g, dst_bits + 4) & 0x3fff;
  const QRect bounds = read_rect(g, dst_bits + 6);
  for (int y = 0; y < height && y < d.bottom - d.top; ++y)
    for (int x = 0; x < width && x < d.right - d.left; ++x) {
      const bool set = from_edges ? !filled[static_cast<size_t>(y) * width + x]
                                  : filled[static_cast<size_t>(y) * width + x];
      const int bx = d.left + x - bounds.left, by = d.top + y - bounds.top;
      if (bx < 0 || by < 0) continue;
      const uint32_t byte = base + by * row_bytes + bx / 8;
      if (!valid(g, byte)) continue;
      const uint8_t mask = static_cast<uint8_t>(0x80 >> (bx % 8));
      w8(g, byte, set ? (r8(g, byte) | mask) : (r8(g, byte) & ~mask));
    }
}
}  // namespace

// SeedCFill(srcBits, dstBits, srcRect, dstRect, seedH, seedV, matchProc, matchData)
CLASSIX_TOOLBOX(SeedCFill) {
  color_mask(globals, state, state->r3, state->r4, state->r5, state->r6, static_cast<int16_t>(state->r7),
             static_cast<int16_t>(state->r8), false);
}
// CalcCMask(srcBits, dstBits, srcRect, dstRect, seedRGB, matchProc, matchData)
CLASSIX_TOOLBOX(CalcCMask) {
  color_mask(globals, state, state->r3, state->r4, state->r5, state->r6, 0, 0, true);
}

// ---- pictures ----------------------------------------------------------------

// Pictures are opened and closed with their frame, but drawing between them
// isn't recorded: the picture plays back empty.
static uint32_t open_picture(Globals* g, State* state, uint32_t frame) {
  const uint32_t handle = new_handle(g, state, 10 + 2);
  if (!handle) return 0;
  const uint32_t data = deref(g, handle);
  w16(g, data, 12);
  write_rect(g, data + 2, read_rect(g, frame));
  w16(g, data + 10, 0x11ff);  // version 1, end of picture
  open_pictures[current_port_address(g)] = handle;
  call(InterfaceLib_HidePen, g, state);
  return handle;
}
CLASSIX_TOOLBOX(OpenPicture) { state->r3 = open_picture(globals, state, state->r3); }
CLASSIX_TOOLBOX(OpenCPicture) {
  // OpenCPictParams starts with srcRect.
  state->r3 = open_picture(globals, state, state->r3);
}
CLASSIX_TOOLBOX(ClosePicture) {
  if (open_pictures.erase(current_port_address(globals))) call(InterfaceLib_ShowPen, globals, state);
}
CLASSIX_TOOLBOX(KillPicture) {
  if (state->r3) call(InterfaceLib_DisposeHandle, globals, state, {state->r3});
}

// ---- offscreen -----------------------------------------------------------------

CLASSIX_TOOLBOX(GDeviceChanged) {}
CLASSIX_TOOLBOX(PixPatChanged) {
  const uint32_t pat = deref(globals, state->r3);
  if (valid(globals, pat, 28)) w16(globals, pat + 14, 0xffff);
}
CLASSIX_TOOLBOX(PortChanged) {}
CLASSIX_TOOLBOX(CTabChanged) {
  const uint32_t table = deref(globals, state->r3);
  if (valid(globals, table, 4)) w32(globals, table, ++globals->colorTableSeed);
}
CLASSIX_TOOLBOX(AllowPurgePixels) {}
CLASSIX_TOOLBOX(NoPurgePixels) {}
CLASSIX_TOOLBOX(OffscreenVersion) { state->r3 = 0x130; }
CLASSIX_TOOLBOX(PixMap32Bit) { state->r3 = 0; }
CLASSIX_TOOLBOX(QDDone) { state->r3 = 1; }

// UpdateGWorld(&gworld, depth, rect, ctab, device, flags): keeps a world of
// the same size and depth, otherwise replaces it.
CLASSIX_TOOLBOX(UpdateGWorld) {
  const uint32_t world_ptr = state->r3;
  if (!valid(globals, world_ptr, 4)) { state->r3 = err(kParamErr); return; }
  const uint32_t world = r32(globals, world_ptr);
  const QRect wanted = read_rect(globals, state->r5);
  int depth = static_cast<int16_t>(state->r4);
  if (world) {
    const uint32_t map = deref(globals, r32(globals, world + kPortBits));
    if (valid(globals, map, sizeof(InterfaceLib::PixMap))) {
      const QRect have = read_rect(globals, map + 6);
      const int have_depth = r16(globals, map + 32);
      if (have.right - have.left == wanted.right - wanted.left &&
          have.bottom - have.top == wanted.bottom - wanted.top && (depth == 0 || depth == have_depth)) {
        state->r3 = 0;
        return;
      }
    }
  }
  Scratch out(globals, 4);
  const uint32_t error = call(InterfaceLib_NewGWorld, globals, state,
                              {out.address(), state->r4, state->r5, state->r6, state->r7, state->r8 & 0xff});
  if (static_cast<int32_t>(error) != 0) { state->r3 = error; return; }
  if (world) call(InterfaceLib_DisposeGWorld, globals, state, {world});
  w32(globals, world_ptr, r32(globals, out.address()));
  state->r3 = 1 << 1;  // reallocPix
}

// NewScreenBuffer(globalRect, purgeable, &gdh, &offscreenPixMap)
static void new_screen_buffer(Globals* g, State* state) {
  Scratch world(g, 4);
  const uint32_t error = call(InterfaceLib_NewGWorld, g, state, {world.address(), 0, state->r3, 0, 0, 0});
  if (static_cast<int32_t>(error) != 0) { state->r3 = error; return; }
  out32(g, state->r5, g->mainDeviceHandle);
  out32(g, state->r6, call(InterfaceLib_GetGWorldPixMap, g, state, {r32(g, world.address())}));
  state->r3 = 0;
}
CLASSIX_TOOLBOX(NewScreenBuffer) { new_screen_buffer(globals, state); }
CLASSIX_TOOLBOX(NewTempScreenBuffer) { new_screen_buffer(globals, state); }
CLASSIX_TOOLBOX(DisposeScreenBuffer) {
  const auto port = globals->gworldPixMapPorts.find(deref(globals, state->r3));
  if (port != globals->gworldPixMapPorts.end())
    call(InterfaceLib_DisposeGWorld, globals, state, {port->second});
}

// ---- colour-search and colour-table helpers ---------------------------------

CLASSIX_TOOLBOX(AddSearch) {}
CLASSIX_TOOLBOX(AddComp) {}
CLASSIX_TOOLBOX(DelSearch) {}
CLASSIX_TOOLBOX(DelComp) {}
CLASSIX_TOOLBOX(SaveEntries) {}
CLASSIX_TOOLBOX(RestoreEntries) {}
CLASSIX_TOOLBOX(RealColor) { state->r3 = 1; }
CLASSIX_TOOLBOX(GetSubTable) {}
