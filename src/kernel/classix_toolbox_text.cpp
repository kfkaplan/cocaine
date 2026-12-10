// Text calls Classix left unimplemented: QuickDraw text measurement, fonts,
// Text Utilities, string comparison, date and time strings, the Script
// Manager's Roman answers and the lowercase C-string glue. Text is measured
// with the same Core Graphics font Classix draws with, so widths match.
#include "kernel/classix_toolbox_internal.h"

#include "kernel/classix_bitmap_font.h"
#include "kernel/classix_text_font.h"

#include <CoreGraphics/CoreGraphics.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include <string>
#include <vector>

namespace {
using namespace classix_tb;

constexpr uint32_t kTxFont = 68, kTxFace = 70, kTxMode = 72, kTxSize = 74, kSpExtra = 76;
constexpr uint32_t kChExtra = 12;
constexpr int64_t kMacEpochToUnix = 2082844800;

int text_size(Globals* g) {
  const int size = s16(g, current_port_address(g) + kTxSize);
  return size > 0 ? size : 12;
}

// ---- Mac Roman case and diacritics -------------------------------------------

struct RomanTables {
  uint8_t upper[256], lower[256], plain[256];
  RomanTables() {
    for (int i = 0; i < 256; ++i) upper[i] = lower[i] = plain[i] = static_cast<uint8_t>(i);
    for (int c = 'a'; c <= 'z'; ++c) {
      upper[c] = static_cast<uint8_t>(c - 32);
      lower[c - 32] = static_cast<uint8_t>(c);
    }
    // lowercase accented letter, its uppercase, and its base letter
    static const uint8_t pairs[][3] = {
        {0x87, 0xE7, 'a'}, {0x88, 0xCB, 'a'}, {0x89, 0xE5, 'a'}, {0x8A, 0x80, 'a'}, {0x8B, 0xCC, 'a'},
        {0x8C, 0x81, 'a'}, {0x8D, 0x82, 'c'}, {0x8E, 0x83, 'e'}, {0x8F, 0xE9, 'e'}, {0x90, 0xE6, 'e'},
        {0x91, 0xE8, 'e'}, {0x92, 0xEA, 'i'}, {0x93, 0xED, 'i'}, {0x94, 0xEB, 'i'}, {0x95, 0xEC, 'i'},
        {0x96, 0x84, 'n'}, {0x97, 0xEE, 'o'}, {0x98, 0xF1, 'o'}, {0x99, 0xEF, 'o'}, {0x9A, 0x85, 'o'},
        {0x9B, 0xCD, 'o'}, {0x9C, 0xF2, 'u'}, {0x9D, 0xF4, 'u'}, {0x9E, 0xF3, 'u'}, {0x9F, 0x86, 'u'},
        {0xD8, 0xD9, 'y'}, {0xBF, 0xAF, 'o'}, {0xBE, 0xAE, 'a'}, {0xCF, 0xCE, 'o'}};
    for (const auto& p : pairs) {
      upper[p[0]] = p[1];
      lower[p[1]] = p[0];
      plain[p[0]] = p[2];
      plain[p[1]] = static_cast<uint8_t>(p[2] - 32);
    }
  }
};
const RomanTables& roman() {
  static const RomanTables tables;
  return tables;
}

void transform(Globals* g, uint32_t text, int length, bool up, bool down, bool strip) {
  if (length <= 0 || !valid(g, text, length)) return;
  const auto& t = roman();
  uint8_t* p = ptr(g, text);
  for (int i = 0; i < length; ++i) {
    uint8_t c = p[i];
    if (strip) c = t.plain[c];
    if (up) c = t.upper[c];
    if (down) c = t.lower[c];
    p[i] = c;
  }
}

std::string bytes(Globals* g, uint32_t text, int length) {
  if (length <= 0 || !valid(g, text, length)) return {};
  return std::string(reinterpret_cast<const char*>(ptr(g, text)), length);
}

// Primary comparison ignores case and diacriticals; ties are broken by the
// exact bytes, as the International Utilities order strings.
int compare(const std::string& a, const std::string& b, bool case_sensitive, bool diacritical_sensitive) {
  const auto& t = roman();
  auto key = [&](uint8_t c, bool fold_case, bool strip) {
    if (strip) c = t.plain[c];
    if (fold_case) c = t.upper[c];
    return c;
  };
  const size_t n = std::min(a.size(), b.size());
  for (size_t i = 0; i < n; ++i) {
    const uint8_t x = key(a[i], !case_sensitive, !diacritical_sensitive);
    const uint8_t y = key(b[i], !case_sensitive, !diacritical_sensitive);
    if (x != y) return x < y ? -1 : 1;
  }
  if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
  return 0;
}

int intl_order(const std::string& a, const std::string& b) {
  const int primary = compare(a, b, false, false);
  return primary ? primary : compare(a, b, true, true);
}

uint32_t result_of(int order) { return static_cast<uint32_t>(order); }

// ---- measurement ----------------------------------------------------------------

double measure(Globals* g, const std::string& text) {
  if (text.empty()) return 0;
  auto& port = current_port(g);
  CGContextRef context = g->grafPorts.ContextOfGrafPort(port);
  double width = 0;
  if (context) {
    const CGPoint original = CGContextGetTextPosition(context);
    CGContextSaveGState(context);
    CGContextSetAlpha(context, 0);
    CGContextSetTextPosition(context, 0, 0);
    CGContextShowText(context, text.data(), text.size());
    width = CGContextGetTextPosition(context).x;
    CGContextRestoreGState(context);
    CGContextSetTextPosition(context, original.x, original.y);
  } else {
    width = text.size() * text_size(g) * 0.55;
  }
  const uint32_t port_address = current_port_address(g);
  const double space_extra = static_cast<int32_t>(r32(g, port_address + kSpExtra)) / 65536.0;
  if (space_extra != 0) width += space_extra * std::count(text.begin(), text.end(), ' ');
  if (port.IsColor()) {
    const double char_extra = s16(g, port_address + kChExtra) / 4096.0;
    width += char_extra * text.size();
  }
  return width;
}

int16_t width_of(Globals* g, const std::string& text) {
  return static_cast<int16_t>(std::lround(measure(g, text)));
}

struct Metrics { int ascent, descent, widMax, leading; };

Metrics font_metrics(int16_t font, int size, int face = 0) {
  if (size <= 0) size = 12;
  Metrics m{static_cast<int>(std::ceil(size * 0.8)), static_cast<int>(std::ceil(size * 0.25)), size, 0};
  const char* name = classix_text_font_name(font);
  if (const ClassixBitmapStrike* strike = classix_bitmap_strike(name, size)) {
    m = {strike->ascent, strike->descent, strike->widMax, strike->leading};
  } else if (CFStringRef cf = CFStringCreateWithCString(kCFAllocatorDefault, name, kCFStringEncodingUTF8)) {
    if (CGFontRef cg = CGFontCreateWithFontName(cf)) {
      const double units = CGFontGetUnitsPerEm(cg);
      if (units > 0) {
        m.ascent = static_cast<int>(std::ceil(CGFontGetAscent(cg) * size / units));
        m.descent = static_cast<int>(std::ceil(-CGFontGetDescent(cg) * size / units));
        m.leading = static_cast<int>(std::lround(CGFontGetLeading(cg) * size / units));
        const CGRect box = CGFontGetFontBBox(cg);
        m.widMax = std::max(1, static_cast<int>(std::ceil(box.size.width * size / units)));
      }
      CGFontRelease(cg);
    }
    CFRelease(cf);
  }
  if (face & 1) m.widMax += 1;   // bold
  if (face & 2) m.widMax += size / 4;  // italic
  return m;
}

Metrics port_metrics(Globals* g) {
  const uint32_t port = current_port_address(g);
  return font_metrics(s16(g, port + kTxFont), text_size(g),
                      current_port(g).IsColor() ? r8(g, port + kTxFace) : r8(g, port + kTxFace));
}

void write_font_info(Globals* g, uint32_t info, const Metrics& m) {
  if (!valid(g, info, 8)) return;
  w16(g, info, static_cast<uint16_t>(m.ascent));
  w16(g, info + 2, static_cast<uint16_t>(m.descent));
  w16(g, info + 4, static_cast<uint16_t>(m.widMax));
  w16(g, info + 6, static_cast<uint16_t>(m.leading));
}

void draw_bytes(Globals* g, State* state, uint32_t text, int length) {
  if (length > 0 && text) call(InterfaceLib_DrawText, g, state, {text, 0, static_cast<uint32_t>(length)});
}

// Writes count+1 cumulative widths.
void measure_locations(Globals* g, uint32_t text, int length, uint32_t locations) {
  const std::string s = bytes(g, text, length);
  if (!valid(g, locations, (s.size() + 1) * 2)) return;
  for (size_t i = 0; i <= s.size(); ++i)
    w16(g, locations + i * 2, static_cast<uint16_t>(width_of(g, s.substr(0, i))));
}

// The character offset nearest a pixel position.
int pixel_to_offset(Globals* g, const std::string& s, int pixel, bool& leading_edge) {
  int previous = 0;
  for (size_t i = 1; i <= s.size(); ++i) {
    const int width = width_of(g, s.substr(0, i));
    if (pixel < width) {
      const bool left_half = pixel < (previous + width) / 2;
      leading_edge = left_half;
      return static_cast<int>(left_half ? i - 1 : i);
    }
    previous = width;
  }
  leading_edge = false;
  return static_cast<int>(s.size());
}

// Shortens text to fit a width, with an ellipsis at the end or middle.
bool truncate_to(Globals* g, std::string& s, int width, bool middle) {
  if (width_of(g, s) <= width) return false;
  const std::string ellipsis = "\xC9";
  if (width_of(g, ellipsis) > width) { s.clear(); return true; }
  std::string candidate;
  for (size_t keep = s.size(); keep-- > 0;) {
    if (middle) {
      const size_t front = (keep + 1) / 2, back = keep / 2;
      candidate = s.substr(0, front) + ellipsis + s.substr(s.size() - back);
    } else {
      candidate = s.substr(0, keep) + ellipsis;
    }
    if (width_of(g, candidate) <= width) break;
  }
  s = candidate;
  return true;
}

// ---- dates ----------------------------------------------------------------------

std::tm mac_time(int64_t seconds) {
  const std::time_t t = static_cast<std::time_t>(seconds - kMacEpochToUnix);
  std::tm out{};
  gmtime_r(&t, &out);  // Mac times are already local
  return out;
}

std::string date_string(int64_t seconds, int form) {
  const std::tm t = mac_time(seconds);
  char buffer[64];
  if (form == 0) std::strftime(buffer, sizeof buffer, "%m/%d/%y", &t);
  else if (form == 1) std::strftime(buffer, sizeof buffer, "%A, %B %d, %Y", &t);
  else std::strftime(buffer, sizeof buffer, "%a, %b %d, %Y", &t);
  std::string s = buffer;
  // Drop leading zeros of the month and day, as the Mac does.
  if (form == 0) {
    if (s[0] == '0') s.erase(0, 1);
    const size_t slash = s.find('/');
    if (slash != std::string::npos && s[slash + 1] == '0') s.erase(slash + 1, 1);
  } else {
    const size_t comma = s.rfind(", ");
    const size_t space = s.rfind(' ', comma - 1);
    if (space != std::string::npos && s[space + 1] == '0') s.erase(space + 1, 1);
  }
  return s;
}

std::string time_string(int64_t seconds, bool with_seconds) {
  const std::tm t = mac_time(seconds);
  char buffer[32];
  const int hour = t.tm_hour % 12 ? t.tm_hour % 12 : 12;
  if (with_seconds)
    std::snprintf(buffer, sizeof buffer, "%d:%02d:%02d %s", hour, t.tm_min, t.tm_sec, t.tm_hour < 12 ? "AM" : "PM");
  else
    std::snprintf(buffer, sizeof buffer, "%d:%02d %s", hour, t.tm_min, t.tm_hour < 12 ? "AM" : "PM");
  return buffer;
}

int64_t long_date_time(Globals* g, uint32_t address) {
  if (!valid(g, address, 8)) return kMacEpochToUnix;
  return static_cast<int64_t>(uint64_t{r32(g, address)} << 32 | r32(g, address + 4));
}

std::vector<int> numbers_in(const std::string& s, size_t& used) {
  std::vector<int> out;
  size_t i = 0;
  while (i < s.size() && out.size() < 3) {
    while (i < s.size() && !std::isdigit(static_cast<unsigned char>(s[i]))) {
      if (!out.empty() && std::isalpha(static_cast<unsigned char>(s[i]))) break;
      ++i;
    }
    if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i]))) break;
    int value = 0;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) value = value * 10 + (s[i++] - '0');
    out.push_back(value);
  }
  used = i;
  return out;
}

std::map<std::pair<int, int>, int32_t> script_variables;
std::map<int, int32_t> script_manager_variables;
bool antialiased_text = true;
}  // namespace

// ---- QuickDraw text -------------------------------------------------------------

CLASSIX_TOOLBOX(TextWidth) {
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(
      width_of(globals, bytes(globals, state->r3 + static_cast<int16_t>(state->r4), static_cast<int16_t>(state->r5)))));
}

CLASSIX_TOOLBOX(CharWidth) {
  state->r3 = static_cast<uint32_t>(
      static_cast<int32_t>(width_of(globals, std::string(1, static_cast<char>(state->r3)))));
}

CLASSIX_TOOLBOX(GetFontInfo) { write_font_info(globals, state->r3, port_metrics(globals)); }

CLASSIX_TOOLBOX(StdText) { draw_bytes(globals, state, state->r4, static_cast<int16_t>(state->r3)); }
CLASSIX_TOOLBOX(stdtext) { draw_bytes(globals, state, state->r4, static_cast<int16_t>(state->r3)); }

// StdTxMeas(byteCount, textAddr, &numer, &denom, &info)
CLASSIX_TOOLBOX(StdTxMeas) {
  write_font_info(globals, state->r7, port_metrics(globals));
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(
      width_of(globals, bytes(globals, state->r4, static_cast<int16_t>(state->r3)))));
}

CLASSIX_TOOLBOX(MeasureText) {
  measure_locations(globals, state->r4, static_cast<int16_t>(state->r3), state->r5);
}
CLASSIX_TOOLBOX(MeasureJust) {
  measure_locations(globals, state->r3, static_cast<int16_t>(state->r4), state->r6);
}
CLASSIX_TOOLBOX(MeasureJustified) {
  measure_locations(globals, state->r3, static_cast<int32_t>(state->r4), state->r6);
}

CLASSIX_TOOLBOX(TextMode) {
  w16(globals, current_port_address(globals) + kTxMode, static_cast<uint16_t>(state->r3));
}
CLASSIX_TOOLBOX(SpaceExtra) { w32(globals, current_port_address(globals) + kSpExtra, state->r3); }
CLASSIX_TOOLBOX(CharExtra) {
  if (current_port(globals).IsColor())
    w16(globals, current_port_address(globals) + kChExtra, static_cast<uint16_t>(static_cast<int32_t>(state->r3) >> 4));
}

CLASSIX_TOOLBOX(DrawJust) { draw_bytes(globals, state, state->r3, static_cast<int16_t>(state->r4)); }
CLASSIX_TOOLBOX(DrawJustified) { draw_bytes(globals, state, state->r3, static_cast<int32_t>(state->r4)); }
CLASSIX_TOOLBOX(PortionLine) { state->r3 = 0x10000; }
CLASSIX_TOOLBOX(PortionText) { state->r3 = 0x10000; }

// Pixel2Char(textBuf, textLen, slop, pixelWidth, &leadingEdge)
CLASSIX_TOOLBOX(Pixel2Char) {
  bool leading = false;
  const int offset = pixel_to_offset(globals, bytes(globals, state->r3, static_cast<int16_t>(state->r4)),
                                     static_cast<int16_t>(state->r6), leading);
  if (valid(globals, state->r7, 1)) w8(globals, state->r7, leading);
  state->r3 = static_cast<uint32_t>(offset);
}

// PixelToChar(textBuf, textLength, slop, pixelWidth, &leadingEdge, &widthRemaining, run, numer, denom)
CLASSIX_TOOLBOX(PixelToChar) {
  const std::string s = bytes(globals, state->r3, static_cast<int32_t>(state->r4));
  const double pixel = static_cast<int32_t>(state->r6) / 65536.0;
  bool leading = false;
  const int offset = pixel_to_offset(globals, s, static_cast<int>(pixel), leading);
  if (valid(globals, state->r7, 1)) w8(globals, state->r7, leading);
  const double total = measure(globals, s);
  out32(globals, state->r8, pixel > total ? static_cast<uint32_t>(static_cast<int32_t>((pixel - total) * 65536)) : 0xffffffff);
  state->r3 = static_cast<uint32_t>(offset);
}

// Char2Pixel(textBuf, textLen, slop, offset, direction)
CLASSIX_TOOLBOX(Char2Pixel) {
  const std::string s = bytes(globals, state->r3, static_cast<int16_t>(state->r4));
  const size_t offset = std::min<size_t>(s.size(), std::max<int>(0, static_cast<int16_t>(state->r6)));
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(width_of(globals, s.substr(0, offset))));
}

// CharToPixel(textBuf, textLength, slop, offset, direction, run, numer, denom)
CLASSIX_TOOLBOX(CharToPixel) {
  const std::string s = bytes(globals, state->r3, static_cast<int32_t>(state->r4));
  const size_t offset = std::min<size_t>(s.size(), std::max<int32_t>(0, static_cast<int32_t>(state->r6)));
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(width_of(globals, s.substr(0, offset))));
}

// TruncText(width, textPtr, &length, truncWhere)
CLASSIX_TOOLBOX(TruncText) {
  if (!valid(globals, state->r5, 2)) { state->r3 = err(kParamErr); return; }
  std::string s = bytes(globals, state->r4, s16(globals, state->r5));
  const bool truncated = truncate_to(globals, s, static_cast<int16_t>(state->r3), (state->r6 & 0xffff) == 0x4000);
  if (truncated) {
    std::memcpy(ptr(globals, state->r4), s.data(), s.size());
    w16(globals, state->r5, static_cast<uint16_t>(s.size()));
  }
  state->r3 = truncated;
}

// TruncString(width, theString, truncWhere)
CLASSIX_TOOLBOX(TruncString) {
  std::string s = pstring(globals, state->r4);
  const bool truncated = truncate_to(globals, s, static_cast<int16_t>(state->r3), (state->r5 & 0xffff) == 0x4000);
  if (truncated) write_pascal(globals, state->r4, s);
  state->r3 = truncated;
}

CLASSIX_TOOLBOX(VisibleLength) {
  const std::string s = bytes(globals, state->r3, static_cast<int32_t>(state->r4));
  size_t end = s.size();
  while (end && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) --end;
  state->r3 = static_cast<uint32_t>(end);
}

// HiliteText(textPtr, textLength, firstOffset, secondOffset, offsets[3])
CLASSIX_TOOLBOX(HiliteText) {
  if (!valid(globals, state->r7, 12)) return;
  std::memset(ptr(globals, state->r7), 0, 12);
  w16(globals, state->r7, static_cast<uint16_t>(state->r5));
  w16(globals, state->r7 + 2, static_cast<uint16_t>(state->r6));
}

// GetFormatOrder(ordering, firstFormat, lastFormat, lineRight, rlDirProc, dirParam)
CLASSIX_TOOLBOX(GetFormatOrder) {
  const int first = static_cast<int16_t>(state->r4), last = static_cast<int16_t>(state->r5);
  for (int i = 0; i <= last - first; ++i)
    if (valid(globals, state->r3 + i * 2, 2)) w16(globals, state->r3 + i * 2, static_cast<uint16_t>(first + i));
}

// StyledLineBreak(textPtr, textLen, textStart, textEnd, flags, &textWidth, &textOffset)
CLASSIX_TOOLBOX(StyledLineBreak) {
  const std::string s = bytes(globals, state->r3, static_cast<int32_t>(state->r4));
  const int start = static_cast<int32_t>(state->r5);
  const int end = std::min<int>(static_cast<int32_t>(state->r6), static_cast<int>(s.size()));
  if (!valid(globals, state->r8, 4) || !valid(globals, state->r9, 4) || start >= end) { state->r3 = 2; return; }
  const double available = static_cast<int32_t>(r32(globals, state->r8)) / 65536.0;
  const bool first_run = r32(globals, state->r9) != 0;
  int fit = start, last_break = -1;
  for (int i = start; i < end; ++i) {
    if (measure(globals, s.substr(start, i + 1 - start)) > available) break;
    fit = i + 1;
    if (s[i] == ' ' || s[i] == '\r') last_break = i + 1;
  }
  if (fit >= end) {
    w32(globals, state->r8, static_cast<uint32_t>(static_cast<int32_t>(
        (available - measure(globals, s.substr(start, end - start))) * 65536)));
    w32(globals, state->r9, static_cast<uint32_t>(end));
    state->r3 = 2;  // smBreakOverflow: the whole run fits
    return;
  }
  if (last_break > start) {
    w32(globals, state->r9, static_cast<uint32_t>(last_break));
    state->r3 = 0;  // smBreakWord
  } else {
    w32(globals, state->r9, static_cast<uint32_t>(first_run ? std::max(fit, start + 1) : start));
    state->r3 = 1;  // smBreakChar
  }
}

CLASSIX_TOOLBOX(stringwidth) {
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(width_of(globals, c_string(globals, state->r3))));
}
CLASSIX_TOOLBOX(drawstring) {
  const std::string s = c_string(globals, state->r3);
  Scratch text(globals, s.size() + 1);
  std::memcpy(text.data(), s.data(), s.size());
  draw_bytes(globals, state, text.address(), static_cast<int>(s.size()));
}

// ---- fonts ------------------------------------------------------------------------

static std::string family_name(int16_t id) {
  for (const auto& [name, family] : classix_builtin_font_families())
    if (family == id) return std::string(name);
  for (const auto& family : classix_local_font_families())
    if (family.id == id) return family.name;
  return {};
}

CLASSIX_TOOLBOX(GetFontName) { write_pascal(globals, state->r4, family_name(static_cast<int16_t>(state->r3))); }
CLASSIX_TOOLBOX(getfontname) {
  const std::string name = family_name(static_cast<int16_t>(state->r3));
  if (valid(globals, state->r4, name.size() + 1)) std::memcpy(ptr(globals, state->r4), name.c_str(), name.size() + 1);
}
CLASSIX_TOOLBOX(getfnum) {
  out16(globals, state->r4, static_cast<uint16_t>(classix_text_font_id(c_string(globals, state->r3))));
}

CLASSIX_TOOLBOX(GetAppFont) { state->r3 = 1; }
CLASSIX_TOOLBOX(GetSysFont) { state->r3 = 0; }
CLASSIX_TOOLBOX(GetDefFontSize) { state->r3 = 12; }
CLASSIX_TOOLBOX(RealFont) { state->r3 = 1; }
CLASSIX_TOOLBOX(IsOutline) { state->r3 = 1; }
CLASSIX_TOOLBOX(FlushFonts) { state->r3 = 0; }
CLASSIX_TOOLBOX(SetFontLock) {}
CLASSIX_TOOLBOX(SetFractEnable) {}
CLASSIX_TOOLBOX(SetFScaleDisable) {}
CLASSIX_TOOLBOX(SetOutlinePreferred) {}
CLASSIX_TOOLBOX(GetOutlinePreferred) { state->r3 = 1; }
CLASSIX_TOOLBOX(SetPreserveGlyph) {}
CLASSIX_TOOLBOX(GetPreserveGlyph) { state->r3 = 0; }
CLASSIX_TOOLBOX(IsAntiAliasedTextEnabled) {
  out16(globals, state->r3, 0);
  state->r3 = antialiased_text;
}
CLASSIX_TOOLBOX(SetAntiAliasedTextEnabled) {
  antialiased_text = (state->r3 & 0xff) != 0;
  state->r3 = 0;
}

// FetchFontInfo(fontID, fontSize, fontStyle, &info)
CLASSIX_TOOLBOX(FetchFontInfo) {
  write_font_info(globals, state->r6, font_metrics(static_cast<int16_t>(state->r3), static_cast<int16_t>(state->r4),
                                                   static_cast<int16_t>(state->r5)));
  state->r3 = 0;
}

// FontMetrics(&FMetricRec): ascent, descent, leading, widMax as Fixed, wTabHandle.
CLASSIX_TOOLBOX(FontMetrics) {
  if (!valid(globals, state->r3, 20)) return;
  const Metrics m = port_metrics(globals);
  w32(globals, state->r3, static_cast<uint32_t>(m.ascent) << 16);
  w32(globals, state->r3 + 4, static_cast<uint32_t>(m.descent) << 16);
  w32(globals, state->r3 + 8, static_cast<uint32_t>(m.leading) << 16);
  w32(globals, state->r3 + 12, static_cast<uint32_t>(m.widMax) << 16);
  w32(globals, state->r3 + 16, 0);
}

// FMSwapFont returns an FMOutput describing the requested font.
CLASSIX_TOOLBOX(FMSwapFont) {
  static uint32_t output = 0;
  if (!output) output = new_ptr(globals, state, 26);
  if (!output) { state->r3 = 0; return; }
  const uint32_t input = state->r3;
  int16_t family = 0, size = 12;
  uint8_t face = 0;
  if (valid(globals, input, 16)) {
    family = s16(globals, input);
    size = s16(globals, input + 2);
    face = r8(globals, input + 4);
  }
  const Metrics m = font_metrics(family, size, face);
  std::memset(ptr(globals, output), 0, 26);
  w8(globals, output + 13, static_cast<uint8_t>(m.ascent));
  w8(globals, output + 14, static_cast<uint8_t>(m.descent));
  w8(globals, output + 15, static_cast<uint8_t>(m.widMax));
  w8(globals, output + 16, static_cast<uint8_t>(m.leading));
  w8(globals, output + 17, face);
  w32(globals, output + 18, 0x00010001);
  w32(globals, output + 22, 0x00010001);
  state->r3 = output;
}

// QDTextBounds(byteCount, textAddr, &bounds)
CLASSIX_TOOLBOX(QDTextBounds) {
  const Metrics m = port_metrics(globals);
  const int width = width_of(globals, bytes(globals, state->r4, static_cast<int16_t>(state->r3)));
  if (valid(globals, state->r5, 8))
    write_rect(globals, state->r5, {static_cast<int16_t>(-m.ascent), 0, static_cast<int16_t>(m.descent),
                                    static_cast<int16_t>(width)});
}

// OutlineMetrics(byteCount, textPtr, numer, denom, &yMax, &yMin, awArray, lsbArray, boundsArray)
CLASSIX_TOOLBOX(OutlineMetrics) {
  const Metrics m = port_metrics(globals);
  const std::string s = bytes(globals, state->r4, static_cast<int16_t>(state->r3));
  out16(globals, state->r7, static_cast<uint16_t>(m.ascent));
  out16(globals, state->r8, static_cast<uint16_t>(-m.descent));
  for (size_t i = 0; i < s.size(); ++i) {
    const int advance = width_of(globals, s.substr(i, 1));
    if (state->r9) out32(globals, state->r9 + i * 4, static_cast<uint32_t>(advance) << 16);
    if (state->r10) out32(globals, state->r10 + i * 4, 0);
  }
  state->r3 = 0;
}

// ---- Text Utilities -----------------------------------------------------------------

CLASSIX_TOOLBOX(C2PStr) {
  const std::string s = c_string(globals, state->r3);
  if (state->r3) write_pascal(globals, state->r3, s);
}
CLASSIX_TOOLBOX(P2CStr) {
  if (!state->r3) return;
  const std::string s = pstring(globals, state->r3);
  std::memcpy(ptr(globals, state->r3), s.data(), s.size());
  w8(globals, state->r3 + static_cast<uint32_t>(s.size()), 0);
}

CLASSIX_TOOLBOX(GetString) { state->r3 = call(InterfaceLib_GetResource, globals, state, {'STR ', state->r3 & 0xffff}); }

CLASSIX_TOOLBOX(NewString) {
  const uint32_t length = state->r3 ? r8(globals, state->r3) + 1u : 1u;
  std::vector<uint8_t> data(length, 0);
  if (state->r3) std::memcpy(data.data(), ptr(globals, state->r3), length);
  state->r3 = handle_from_bytes(globals, state, data.data(), length);
}
CLASSIX_TOOLBOX(newstring) {
  const std::string s = c_string(globals, state->r3);
  std::vector<uint8_t> data(s.size() + 1);
  data[0] = static_cast<uint8_t>(std::min<size_t>(s.size(), 255));
  std::memcpy(data.data() + 1, s.data(), data[0]);
  state->r3 = handle_from_bytes(globals, state, data.data(), data[0] + 1u);
}

static void set_string(Globals* g, State* state, uint32_t handle, const std::string& s) {
  if (!handle) return;
  const uint32_t length = static_cast<uint32_t>(std::min<size_t>(s.size(), 255));
  if (set_handle_size(g, state, handle, length + 1) != 0) return;
  write_pascal(g, deref(g, handle), s);
}
CLASSIX_TOOLBOX(SetString) { set_string(globals, state, state->r3, pstring(globals, state->r4)); }
CLASSIX_TOOLBOX(setstring) { set_string(globals, state, state->r3, c_string(globals, state->r4)); }

CLASSIX_TOOLBOX(getindstring) {
  Scratch text(globals, 256);
  call(InterfaceLib_GetIndString, globals, state, {text.address(), state->r4, state->r5});
  const std::string s = pstring(globals, text.address());
  if (valid(globals, state->r3, s.size() + 1)) std::memcpy(ptr(globals, state->r3), s.c_str(), s.size() + 1);
}

CLASSIX_TOOLBOX(numtostring) {
  const std::string s = std::to_string(static_cast<int32_t>(state->r3));
  if (valid(globals, state->r4, s.size() + 1)) std::memcpy(ptr(globals, state->r4), s.c_str(), s.size() + 1);
}
CLASSIX_TOOLBOX(stringtonum) {
  const std::string s = c_string(globals, state->r3);
  out32(globals, state->r4, static_cast<uint32_t>(static_cast<int32_t>(std::strtol(s.c_str(), nullptr, 10))));
}

CLASSIX_TOOLBOX(UpperString) {
  if (state->r3) transform(globals, state->r3 + 1, r8(globals, state->r3), true, false, (state->r4 & 0xff) == 0);
}
CLASSIX_TOOLBOX(upperstring) {
  const std::string s = c_string(globals, state->r3);
  transform(globals, state->r3, static_cast<int>(s.size()), true, false, (state->r4 & 0xff) == 0);
}
CLASSIX_TOOLBOX(UppercaseText) { transform(globals, state->r3, static_cast<int16_t>(state->r4), true, false, false); }
CLASSIX_TOOLBOX(LowercaseText) { transform(globals, state->r3, static_cast<int16_t>(state->r4), false, true, false); }
CLASSIX_TOOLBOX(StripDiacritics) { transform(globals, state->r3, static_cast<int16_t>(state->r4), false, false, true); }
CLASSIX_TOOLBOX(UppercaseStripDiacritics) {
  transform(globals, state->r3, static_cast<int16_t>(state->r4), true, false, true);
}
CLASSIX_TOOLBOX(UpperText) { transform(globals, state->r3, static_cast<int16_t>(state->r4), true, false, false); }
CLASSIX_TOOLBOX(LowerText) { transform(globals, state->r3, static_cast<int16_t>(state->r4), false, true, false); }
CLASSIX_TOOLBOX(StripText) { transform(globals, state->r3, static_cast<int16_t>(state->r4), false, false, true); }
CLASSIX_TOOLBOX(StripUpperText) { transform(globals, state->r3, static_cast<int16_t>(state->r4), true, false, true); }
CLASSIX_TOOLBOX(UprText) {
  transform(globals, state->r3, static_cast<int16_t>(state->r4), true, false, false);
  state->r3 = 0;
}
CLASSIX_TOOLBOX(LwrText) {
  transform(globals, state->r3, static_cast<int16_t>(state->r4), false, true, false);
  state->r3 = 0;
}

static bool word_char(char c) {
  const auto u = static_cast<unsigned char>(c);
  return std::isalnum(u) || u >= 0x80 || c == '_' || c == '\'';
}

// FindWord(textPtr, textLength, offset, leadingEdge, breaks, offsets[3])
static void find_word(Globals* g, uint32_t text, int length, int offset, bool leading, uint32_t offsets) {
  const std::string s = bytes(g, text, length);
  if (!valid(g, offsets, 12)) return;
  std::memset(ptr(g, offsets), 0, 12);
  if (s.empty()) return;
  int at = std::clamp(leading ? offset : offset - 1, 0, static_cast<int>(s.size()) - 1);
  const bool kind = word_char(s[at]);
  int start = at, end = at + 1;
  while (start > 0 && word_char(s[start - 1]) == kind && (kind || s[start - 1] == s[at])) --start;
  while (end < static_cast<int>(s.size()) && word_char(s[end]) == kind && (kind || s[end] == s[at])) ++end;
  w16(g, offsets, static_cast<uint16_t>(start));
  w16(g, offsets + 2, static_cast<uint16_t>(end));
}
CLASSIX_TOOLBOX(FindWord) {
  find_word(globals, state->r3, static_cast<int16_t>(state->r4), static_cast<int16_t>(state->r5),
            (state->r6 & 0xff) != 0, state->r8);
}
CLASSIX_TOOLBOX(NFindWord) {
  find_word(globals, state->r3, static_cast<int16_t>(state->r4), static_cast<int16_t>(state->r5),
            (state->r6 & 0xff) != 0, state->r8);
}
CLASSIX_TOOLBOX(FindWordBreaks) {
  find_word(globals, state->r3, static_cast<int32_t>(state->r4), static_cast<int32_t>(state->r5),
            (state->r6 & 0xff) != 0, state->r8);
}

// FindScriptRun(textPtr, textLen, &lenUsed): everything is Roman.
CLASSIX_TOOLBOX(FindScriptRun) {
  out32(globals, state->r5, state->r4);
  state->r3 = 0;
}

// ---- string comparison --------------------------------------------------------------

CLASSIX_TOOLBOX(RelString) {
  state->r3 = result_of(compare(pstring(globals, state->r3), pstring(globals, state->r4), (state->r5 & 0xff) != 0,
                                (state->r6 & 0xff) != 0));
}
CLASSIX_TOOLBOX(relstring) {
  state->r3 = result_of(compare(c_string(globals, state->r3), c_string(globals, state->r4), (state->r5 & 0xff) != 0,
                                (state->r6 & 0xff) != 0));
}
CLASSIX_TOOLBOX(equalstring) {
  state->r3 = compare(c_string(globals, state->r3), c_string(globals, state->r4), (state->r5 & 0xff) != 0,
                      (state->r6 & 0xff) != 0) == 0;
}

CLASSIX_TOOLBOX(IUCompString) { state->r3 = result_of(intl_order(pstring(globals, state->r3), pstring(globals, state->r4))); }
CLASSIX_TOOLBOX(IUCompPString) { state->r3 = result_of(intl_order(pstring(globals, state->r3), pstring(globals, state->r4))); }
CLASSIX_TOOLBOX(iucompstring) {
  state->r3 = result_of(intl_order(c_string(globals, state->r3), c_string(globals, state->r4)));
}
CLASSIX_TOOLBOX(iucomppstring) {
  state->r3 = result_of(intl_order(c_string(globals, state->r3), c_string(globals, state->r4)));
}
CLASSIX_TOOLBOX(IUEqualString) { state->r3 = pstring(globals, state->r3) != pstring(globals, state->r4); }
CLASSIX_TOOLBOX(IUEqualPString) { state->r3 = pstring(globals, state->r3) != pstring(globals, state->r4); }
CLASSIX_TOOLBOX(iuequalstring) { state->r3 = c_string(globals, state->r3) != c_string(globals, state->r4); }
CLASSIX_TOOLBOX(iuequalpstring) { state->r3 = c_string(globals, state->r3) != c_string(globals, state->r4); }

static std::pair<std::string, std::string> mag_args(Globals* g, State* s) {
  return {bytes(g, s->r3, static_cast<int16_t>(s->r5)), bytes(g, s->r4, static_cast<int16_t>(s->r6))};
}
CLASSIX_TOOLBOX(IUMagString) {
  const auto [a, b] = mag_args(globals, state);
  state->r3 = result_of(intl_order(a, b));
}
CLASSIX_TOOLBOX(IUMagPString) {
  const auto [a, b] = mag_args(globals, state);
  state->r3 = result_of(intl_order(a, b));
}
CLASSIX_TOOLBOX(IUMagIDString) {
  const auto [a, b] = mag_args(globals, state);
  state->r3 = a != b;
}
CLASSIX_TOOLBOX(IUMagIDPString) {
  const auto [a, b] = mag_args(globals, state);
  state->r3 = a != b;
}
CLASSIX_TOOLBOX(IUTextOrder) {
  const auto [a, b] = mag_args(globals, state);
  state->r3 = result_of(intl_order(a, b));
}
CLASSIX_TOOLBOX(IUStringOrder) {
  state->r3 = result_of(intl_order(pstring(globals, state->r3), pstring(globals, state->r4)));
}
CLASSIX_TOOLBOX(iustringorder) {
  state->r3 = result_of(intl_order(c_string(globals, state->r3), c_string(globals, state->r4)));
}
CLASSIX_TOOLBOX(IUScriptOrder) { state->r3 = 0; }
CLASSIX_TOOLBOX(IULangOrder) { state->r3 = 0; }
CLASSIX_TOOLBOX(ScriptOrder) { state->r3 = 0; }

// ---- dates and times --------------------------------------------------------------------

static void put_string(Globals* g, uint32_t out, const std::string& s, bool c) {
  if (!out) return;
  if (c) {
    if (valid(g, out, s.size() + 1)) std::memcpy(ptr(g, out), s.c_str(), s.size() + 1);
  } else {
    write_pascal(g, out, s);
  }
}

CLASSIX_TOOLBOX(IUDateString) { put_string(globals, state->r5, date_string(state->r3, state->r4 & 0xff), false); }
CLASSIX_TOOLBOX(IUDatePString) { put_string(globals, state->r5, date_string(state->r3, state->r4 & 0xff), false); }
CLASSIX_TOOLBOX(IULDateString) {
  put_string(globals, state->r5, date_string(long_date_time(globals, state->r3), state->r4 & 0xff), false);
}
CLASSIX_TOOLBOX(IUTimeString) { put_string(globals, state->r5, time_string(state->r3, state->r4 & 0xff), false); }
CLASSIX_TOOLBOX(IUTimePString) { put_string(globals, state->r5, time_string(state->r3, state->r4 & 0xff), false); }
CLASSIX_TOOLBOX(IULTimeString) {
  put_string(globals, state->r5, time_string(long_date_time(globals, state->r3), state->r4 & 0xff), false);
}
CLASSIX_TOOLBOX(iudatestring) { put_string(globals, state->r5, date_string(state->r3, state->r4 & 0xff), true); }
CLASSIX_TOOLBOX(iudatepstring) { put_string(globals, state->r5, date_string(state->r3, state->r4 & 0xff), true); }
CLASSIX_TOOLBOX(iuldatestring) {
  put_string(globals, state->r5, date_string(long_date_time(globals, state->r3), state->r4 & 0xff), true);
}
CLASSIX_TOOLBOX(iutimestring) { put_string(globals, state->r5, time_string(state->r3, state->r4 & 0xff), true); }
CLASSIX_TOOLBOX(iutimepstring) { put_string(globals, state->r5, time_string(state->r3, state->r4 & 0xff), true); }
CLASSIX_TOOLBOX(iultimestring) {
  put_string(globals, state->r5, time_string(long_date_time(globals, state->r3), state->r4 & 0xff), true);
}

CLASSIX_TOOLBOX(InitDateCache) { state->r3 = 0; }

// StringToDate(textPtr, textLen, cache, &lengthUsed, &LongDateRec): month/day/year.
CLASSIX_TOOLBOX(StringToDate) {
  const std::string s = bytes(globals, state->r3, static_cast<int32_t>(state->r4));
  size_t used = 0;
  const auto n = numbers_in(s, used);
  out32(globals, state->r6, static_cast<uint32_t>(used));
  if (n.size() < 2 || !valid(globals, state->r7, 28)) { state->r3 = 0x8000; return; }
  int year = n.size() > 2 ? n[2] : mac_time(static_cast<int64_t>(std::time(nullptr)) + kMacEpochToUnix).tm_year + 1900;
  if (year < 100) year += year < 40 ? 2000 : 1900;
  w16(globals, state->r7 + 2, static_cast<uint16_t>(year));
  w16(globals, state->r7 + 4, static_cast<uint16_t>(n[0]));
  w16(globals, state->r7 + 6, static_cast<uint16_t>(n[1]));
  state->r3 = n.size() > 2 ? 0 : 0x0002;  // longDateFound / leftOverChars-free; year assumed otherwise
}

// StringToTime(textPtr, textLen, cache, &lengthUsed, &LongDateRec): h:mm[:ss] [AM|PM].
CLASSIX_TOOLBOX(StringToTime) {
  const std::string s = bytes(globals, state->r3, static_cast<int32_t>(state->r4));
  size_t used = 0;
  const auto n = numbers_in(s, used);
  if (n.empty() || !valid(globals, state->r7, 28)) { state->r3 = 0x8000; return; }
  int hour = n[0];
  std::string rest = s.substr(used);
  for (auto& c : rest) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  const size_t pm = rest.find("PM"), am = rest.find("AM");
  if (pm != std::string::npos) { if (hour < 12) hour += 12; used += pm + 2; }
  else if (am != std::string::npos) { if (hour == 12) hour = 0; used += am + 2; }
  out32(globals, state->r6, static_cast<uint32_t>(used));
  w16(globals, state->r7 + 8, static_cast<uint16_t>(hour));
  w16(globals, state->r7 + 10, static_cast<uint16_t>(n.size() > 1 ? n[1] : 0));
  w16(globals, state->r7 + 12, static_cast<uint16_t>(n.size() > 2 ? n[2] : 0));
  state->r3 = 0;
}

// ToggleDate(&LongDateTime, field, delta, ch, params): steps one field.
CLASSIX_TOOLBOX(ToggleDate) {
  const uint32_t address = state->r3;
  if (!valid(globals, address, 8)) { state->r3 = 1; return; }
  int64_t seconds = long_date_time(globals, address);
  static const int64_t kFieldSeconds[] = {0, 0, 0, 86400, 3600, 60, 1};
  const int field = static_cast<int16_t>(state->r4), delta = static_cast<int8_t>(state->r5);
  std::time_t t = static_cast<std::time_t>(seconds - kMacEpochToUnix);
  std::tm tm{};
  gmtime_r(&t, &tm);
  if (field == 1) tm.tm_year += delta;
  else if (field == 2) tm.tm_mon += delta;
  else if (field >= 3 && field <= 6) seconds += delta * kFieldSeconds[field];
  if (field == 1 || field == 2) seconds = static_cast<int64_t>(timegm(&tm)) + kMacEpochToUnix;
  w32(globals, address, static_cast<uint32_t>(static_cast<uint64_t>(seconds) >> 32));
  w32(globals, address + 4, static_cast<uint32_t>(seconds));
  state->r3 = 0;  // toggleOK
}

// ---- Script Manager: one Roman script --------------------------------------------------

static uint32_t char_type(uint8_t c) {
  if (std::isalpha(c)) return 1u | (std::isupper(c) ? 0x4000u : 0u);
  if (c >= 0x80 && roman().plain[c] != c) return 7u | (roman().lower[c] != c ? 0x4000u : 0u);
  if (std::isdigit(c)) return 0x0100;
  if (c == ' ' || c == '\t' || c == '\r' || c == '\n') return 0x0300;
  return 0x0200;
}
CLASSIX_TOOLBOX(CharType) {
  state->r3 = valid(globals, state->r3 + static_cast<int16_t>(state->r4))
                  ? char_type(r8(globals, state->r3 + static_cast<int16_t>(state->r4))) : 0;
}
CLASSIX_TOOLBOX(CharacterType) {
  state->r3 = valid(globals, state->r3 + state->r4) ? char_type(r8(globals, state->r3 + state->r4)) : 0;
}
CLASSIX_TOOLBOX(CharByte) { state->r3 = 0; }
CLASSIX_TOOLBOX(CharacterByteType) { state->r3 = 0; }
CLASSIX_TOOLBOX(FontScript) { state->r3 = 0; }
CLASSIX_TOOLBOX(IntlScript) { state->r3 = 0; }
CLASSIX_TOOLBOX(FontToScript) { state->r3 = 0; }
CLASSIX_TOOLBOX(GetSysDirection) { state->r3 = 0; }
CLASSIX_TOOLBOX(SetSysDirection) {}
CLASSIX_TOOLBOX(ClearIntlResourceCache) {}
CLASSIX_TOOLBOX(SetIntlResource) {}

CLASSIX_TOOLBOX(GetScriptManagerVariable) {
  const int selector = static_cast<int16_t>(state->r3);
  const auto saved = script_manager_variables.find(selector);
  if (saved != script_manager_variables.end()) { state->r3 = static_cast<uint32_t>(saved->second); return; }
  switch (selector) {
    case 0: state->r3 = 0x0710; break;  // smVersion
    case 4: state->r3 = 1; break;       // smEnabled
    default: state->r3 = 0; break;
  }
}
CLASSIX_TOOLBOX(SetScriptManagerVariable) {
  script_manager_variables[static_cast<int16_t>(state->r3)] = static_cast<int32_t>(state->r4);
  state->r3 = 0;
}

CLASSIX_TOOLBOX(GetScriptVariable) {
  const int script = static_cast<int16_t>(state->r3), selector = static_cast<int16_t>(state->r4);
  const auto saved = script_variables.find({script, selector});
  if (saved != script_variables.end()) { state->r3 = static_cast<uint32_t>(saved->second); return; }
  if (script != 0) { state->r3 = 0; return; }
  switch (selector) {
    case 4: state->r3 = 0xff; break;           // smScriptEnabled
    case 12: state->r3 = 0; break;             // smScriptSysFond: Chicago
    case 14: state->r3 = 1; break;             // smScriptAppFond: Geneva
    case 78: case 80: case 84: case 86: case 88:
      state->r3 = 12; break;                   // font sizes
    case 82: state->r3 = 9; break;             // smScriptSmallFondSize
    default: state->r3 = 0; break;
  }
}
CLASSIX_TOOLBOX(SetScriptVariable) {
  script_variables[{static_cast<int16_t>(state->r3), static_cast<int16_t>(state->r4)}] = static_cast<int32_t>(state->r5);
  state->r3 = 0;
}
CLASSIX_TOOLBOX(GetScript) {
  State inner = *state;
  classix_toolbox_handler("GetScriptVariable")(globals, &inner);
  state->r3 = inner.r3;
}
CLASSIX_TOOLBOX(SetScript) {
  State inner = *state;
  classix_toolbox_handler("SetScriptVariable")(globals, &inner);
  state->r3 = inner.r3;
}

CLASSIX_TOOLBOX(GetIntlResource) {
  state->r3 = call(InterfaceLib_GetResource, globals, state, {0x69746C30u + (state->r3 & 0xffff), 0});
}
CLASSIX_TOOLBOX(GetIntlResourceTable) {
  out32(globals, state->r5, 0);
  out32(globals, state->r6, 0);
  out32(globals, state->r7, 0);
}

static bool fill_parse_table(Globals* g, uint32_t table) {
  if (!valid(g, table, 256)) return false;
  std::memset(ptr(g, table), 0, 256);
  return true;
}
CLASSIX_TOOLBOX(FillParseTable) { state->r3 = fill_parse_table(globals, state->r3); }
CLASSIX_TOOLBOX(ParseTable) { state->r3 = fill_parse_table(globals, state->r3); }

CLASSIX_TOOLBOX(GetScriptQDPatchAddress) { state->r3 = 0; }
CLASSIX_TOOLBOX(SetScriptQDPatchAddress) {}
CLASSIX_TOOLBOX(GetScriptUtilityAddress) { state->r3 = 0; }
CLASSIX_TOOLBOX(SetScriptUtilityAddress) {}

// Transliterate(srcHandle, dstHandle, target, srcMask): Roman case changes.
static void transliterate(Globals* g, State* state, uint32_t source, uint32_t dest, uint32_t target) {
  const uint32_t size = handle_size(g, state, source);
  if (!dest || set_handle_size(g, state, dest, size) != 0) { state->r3 = err(kParamErr); return; }
  if (size) std::memmove(ptr(g, deref(g, dest)), ptr(g, deref(g, source)), size);
  const uint32_t modifiers = target & 0xC000;
  transform(g, deref(g, dest), static_cast<int>(size), modifiers == 0x8000, modifiers == 0x4000, false);
  state->r3 = 0;
}
CLASSIX_TOOLBOX(Transliterate) { transliterate(globals, state, state->r3, state->r4, state->r5); }
CLASSIX_TOOLBOX(TransliterateText) { transliterate(globals, state, state->r3, state->r4, state->r5); }

// IntlTokenize(TokenBlock*): splits the source into alphabetic, numeric,
// whitespace and single-character tokens.
CLASSIX_TOOLBOX(IntlTokenize) {
  const uint32_t block = state->r3;
  if (!valid(globals, block, 36)) { state->r3 = 5; return; }
  const uint32_t source = r32(globals, block), length = r32(globals, block + 4);
  const uint32_t tokens = r32(globals, block + 8);
  const int32_t limit = static_cast<int32_t>(r32(globals, block + 12));
  int32_t count = 0;
  const std::string s = bytes(globals, source, static_cast<int32_t>(length));
  for (size_t i = 0; i < s.size();) {
    if (count >= limit) { w32(globals, block + 16, static_cast<uint32_t>(count)); state->r3 = 1; return; }
    const auto c = static_cast<unsigned char>(s[i]);
    size_t j = i + 1;
    int16_t code = 33;  // tokenUnknown-ish: a single character
    if (std::isalpha(c) || c >= 0x80) { code = 0; while (j < s.size() && (std::isalnum(static_cast<unsigned char>(s[j])) || static_cast<unsigned char>(s[j]) >= 0x80)) ++j; }
    else if (std::isdigit(c)) { code = 2; while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j; }
    else if (c == ' ' || c == '\t') { code = 1; while (j < s.size() && (s[j] == ' ' || s[j] == '\t')) ++j; }
    else if (c == '\r' || c == '\n') code = 4;
    const uint32_t record = tokens + static_cast<uint32_t>(count) * 16;
    if (valid(globals, record, 16)) {
      w32(globals, record, static_cast<uint32_t>(code));
      w32(globals, record + 4, source + static_cast<uint32_t>(i));
      w32(globals, record + 8, static_cast<uint32_t>(j - i));
      w32(globals, record + 12, 0);
    }
    ++count;
    i = j;
  }
  w32(globals, block + 16, static_cast<uint32_t>(count));
  state->r3 = 0;
}

// ---- number formatting ----------------------------------------------------------------

static double read_extended80(Globals* g, uint32_t address) {
  if (!valid(g, address, 10)) return 0;
  const uint16_t exponent_word = r16(g, address);
  const uint64_t mantissa = uint64_t{r32(g, address + 2)} << 32 | r32(g, address + 6);
  if (!mantissa) return 0;
  const int exponent = (exponent_word & 0x7fff) - 16383;
  const double value = std::ldexp(static_cast<double>(mantissa), exponent - 63);
  return exponent_word & 0x8000 ? -value : value;
}
static void write_extended80(Globals* g, uint32_t address, double value) {
  if (!valid(g, address, 10)) return;
  uint16_t sign = value < 0 ? 0x8000 : 0;
  value = std::fabs(value);
  if (value == 0) { std::memset(ptr(g, address), 0, 10); w16(g, address, sign); return; }
  int exponent = 0;
  const double fraction = std::frexp(value, &exponent);  // [0.5, 1)
  const uint64_t mantissa = static_cast<uint64_t>(std::ldexp(fraction, 64));
  w16(g, address, static_cast<uint16_t>(sign | ((exponent - 1 + 16383) & 0x7fff)));
  w32(g, address + 2, static_cast<uint32_t>(mantissa >> 32));
  w32(g, address + 6, static_cast<uint32_t>(mantissa));
}

// StringToExtended(source, &format, &parts, &x)
CLASSIX_TOOLBOX(StringToExtended) {
  const std::string s = pstring(globals, state->r3);
  char* end = nullptr;
  const double value = std::strtod(s.c_str(), &end);
  write_extended80(globals, state->r6, value);
  state->r3 = end == s.c_str() ? 0xFFFFFFF6 /* fFormStrIsNAN-ish */ : 0;
}
// ExtendedToString(&x, &format, &parts, out)
CLASSIX_TOOLBOX(ExtendedToString) {
  char buffer[64];
  std::snprintf(buffer, sizeof buffer, "%.10g", read_extended80(globals, state->r3));
  write_pascal(globals, state->r6, buffer);
  state->r3 = 0;
}
// StringToFormatRec(inString, &parts, &outString): kept as the raw string.
CLASSIX_TOOLBOX(StringToFormatRec) {
  const std::string s = pstring(globals, state->r3);
  if (valid(globals, state->r5, 256)) {
    w8(globals, state->r5, static_cast<uint8_t>(std::min<size_t>(s.size(), 254)));
    w8(globals, state->r5 + 1, 1);
    std::memcpy(ptr(globals, state->r5 + 2), s.data(), std::min<size_t>(s.size(), 254));
  }
  state->r3 = 0;
}
// FormatRecToString(&canonical, &parts, outString, positions)
CLASSIX_TOOLBOX(FormatRecToString) {
  if (valid(globals, state->r3, 2)) {
    const size_t length = r8(globals, state->r3);
    write_pascal(globals, state->r5, bytes(globals, state->r3 + 2, static_cast<int>(length)));
  }
  state->r3 = 0;
}

CLASSIX_TOOLBOX(InitAllPacks) {}
CLASSIX_TOOLBOX(InitPack) {}

// ---- Text Services Manager: an application with no input methods -----------------------

CLASSIX_TOOLBOX(InitTSMAwareApplication) { state->r3 = 0; }
CLASSIX_TOOLBOX(CloseTSMAwareApplication) { state->r3 = 0; }
CLASSIX_TOOLBOX(NewTSMDocument) {
  static uint32_t next = 0x54534D00;  // 'TSM\0'
  out32(globals, state->r5, ++next);
  state->r3 = 0;
}
CLASSIX_TOOLBOX(DeleteTSMDocument) { state->r3 = 0; }
CLASSIX_TOOLBOX(ActivateTSMDocument) { state->r3 = 0; }
CLASSIX_TOOLBOX(DeactivateTSMDocument) { state->r3 = 0; }
CLASSIX_TOOLBOX(FixTSMDocument) { state->r3 = 0; }
CLASSIX_TOOLBOX(TSMEvent) { state->r3 = 0; }
CLASSIX_TOOLBOX(TSMMenuSelect) { state->r3 = 0; }
CLASSIX_TOOLBOX(SetTSMCursor) { state->r3 = 0; }
CLASSIX_TOOLBOX(UseInputWindow) { state->r3 = 0; }
CLASSIX_TOOLBOX(HidePaletteWindows) { state->r3 = 0; }
CLASSIX_TOOLBOX(TextServiceEvent) { state->r3 = 0; }
CLASSIX_TOOLBOX(UCTextServiceEvent) { state->r3 = 0; }
CLASSIX_TOOLBOX(TextServiceMenuSelect) { state->r3 = 0; }
CLASSIX_TOOLBOX(SetTextServiceCursor) { state->r3 = 0; }
CLASSIX_TOOLBOX(GetFrontServiceWindow) { out32(globals, state->r3, 0); state->r3 = 0; }
CLASSIX_TOOLBOX(FindServiceWindow) { out32(globals, state->r5, 0); state->r3 = 0; }
