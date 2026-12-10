#pragma once

// Force-included into Classix's InterfaceLib so every QuickDraw text path draws
// Classic bitmap strikes (when the system root has them) instead of outlines.
// It names no CoreGraphics headers: those bring MacTypes' Point and Rect, which
// clash with Classix's own.
#include <stddef.h>
#include <stdint.h>

struct CGContext;
#ifdef __cplusplus
// The same opaque declarations CF_ENUM makes, so CoreGraphics' own prototypes,
// renamed by the macros below, agree with these.
enum CGTextEncoding : int32_t;
enum CGTextDrawingMode : int32_t;
typedef enum CGTextEncoding ClassixTextEncoding;
typedef enum CGTextDrawingMode ClassixTextDrawingMode;
#else
typedef int32_t ClassixTextEncoding;
typedef int32_t ClassixTextDrawingMode;
#endif

#ifdef __cplusplus
extern "C" {
#endif

void classix_text_select_font(struct CGContext*, const char*, double, ClassixTextEncoding);
void classix_text_set_font_size(struct CGContext*, double);
void classix_text_set_drawing_mode(struct CGContext*, ClassixTextDrawingMode);
void classix_text_set_alpha(struct CGContext*, double);
void classix_text_save_gstate(struct CGContext*);
void classix_text_restore_gstate(struct CGContext*);
void classix_text_show(struct CGContext*, const char*, size_t);

#ifdef __cplusplus
}
#endif

#ifndef CLASSIX_TEXT_SHIM_IMPLEMENTATION
#define CGContextSelectFont classix_text_select_font
#define CGContextSetFontSize classix_text_set_font_size
#define CGContextSetTextDrawingMode classix_text_set_drawing_mode
#define CGContextSetAlpha classix_text_set_alpha
#define CGContextSaveGState classix_text_save_gstate
#define CGContextRestoreGState classix_text_restore_gstate
#define CGContextShowText classix_text_show
#endif
