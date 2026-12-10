#define CLASSIX_TEXT_SHIM_IMPLEMENTATION
#include "kernel/classix_text_shim.h"

// The header may already have been force-included with its macros.
#undef CGContextSelectFont
#undef CGContextSetFontSize
#undef CGContextSetTextDrawingMode
#undef CGContextSetAlpha
#undef CGContextSaveGState
#undef CGContextRestoreGState
#undef CGContextShowText

#include <CoreGraphics/CoreGraphics.h>

#include "kernel/classix_bitmap_font.h"

#include <cmath>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

// CoreGraphics has no getters for these, so they are mirrored per context.
struct TextState {
  std::string font;
  CGFloat size = 0;
  CGTextDrawingMode mode = kCGTextFill;
  CGFloat alpha = 1;
};

struct ContextText {
  TextState current;
  std::vector<TextState> saved;
};

std::mutex g_mutex;
std::unordered_map<CGContextRef, ContextText>& contexts() {
  static auto* map = new std::unordered_map<CGContextRef, ContextText>();
  return *map;
}

template <typename Change>
void update(CGContextRef context, Change&& change) {
  if (context == nullptr) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  change(contexts()[context]);
}

const ClassixBitmapStrike* strike_for(const TextState& state) {
  const double size = std::round(state.size);
  if (state.font.empty() || std::fabs(state.size - size) > 0.01) return nullptr;
  return classix_bitmap_strike(state.font, static_cast<int>(size));
}

}  // namespace

extern "C" {

void classix_text_select_font(CGContextRef context, const char* name, CGFloat size,
                              CGTextEncoding encoding) {
  CGContextSelectFont(context, name, size, encoding);
  update(context, [&](ContextText& text) {
    text.current.font = name ? name : "";
    text.current.size = size;
  });
}

void classix_text_set_font_size(CGContextRef context, CGFloat size) {
  CGContextSetFontSize(context, size);
  update(context, [&](ContextText& text) { text.current.size = size; });
}

void classix_text_set_drawing_mode(CGContextRef context, CGTextDrawingMode mode) {
  CGContextSetTextDrawingMode(context, mode);
  update(context, [&](ContextText& text) { text.current.mode = mode; });
}

void classix_text_set_alpha(CGContextRef context, CGFloat alpha) {
  CGContextSetAlpha(context, alpha);
  update(context, [&](ContextText& text) { text.current.alpha = alpha; });
}

void classix_text_save_gstate(CGContextRef context) {
  CGContextSaveGState(context);
  update(context, [](ContextText& text) { text.saved.push_back(text.current); });
}

void classix_text_restore_gstate(CGContextRef context) {
  CGContextRestoreGState(context);
  update(context, [](ContextText& text) {
    if (text.saved.empty()) return;
    text.current = std::move(text.saved.back());
    text.saved.pop_back();
  });
}

void classix_text_show(CGContextRef context, const char* text, size_t length) {
  TextState state;
  if (context != nullptr) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto found = contexts().find(context);
    if (found != contexts().end()) state = found->second.current;
  }
  const ClassixBitmapStrike* strike = text ? strike_for(state) : nullptr;
  const CGAffineTransform matrix = context ? CGContextGetTextMatrix(context)
                                           : CGAffineTransformIdentity;
  // Bitmap strikes are drawn only at their own size, upright and unscaled.
  if (strike == nullptr || matrix.b != 0 || matrix.c != 0 || matrix.a != 1 ||
      std::fabs(matrix.d) != 1) {
    CGContextShowText(context, text, length);
    return;
  }
  const CGPoint position = CGContextGetTextPosition(context);
  const auto* bytes = reinterpret_cast<const uint8_t*>(text);
  int advance = 0;
  if (state.mode != kCGTextInvisible && state.mode != kCGTextClip && state.alpha > 0) {
    const CGFloat x = std::round(position.x);
    const CGFloat baseline = std::round(position.y);
    const int ascent = strike->ascent;
    const bool up = matrix.d > 0;
    std::vector<CGRect> pixels;
    advance = strike->draw(bytes, length, [&](int column, int row) {
      const CGFloat y = up ? baseline + (ascent - 1 - row) : baseline - (ascent - row);
      pixels.push_back(CGRectMake(x + column, y, 1, 1));
    });
    if (!pixels.empty()) CGContextFillRects(context, pixels.data(), pixels.size());
  } else {
    advance = strike->width(bytes, length);
  }
  CGContextSetTextPosition(context, position.x + advance, position.y);
}

}  // extern "C"
