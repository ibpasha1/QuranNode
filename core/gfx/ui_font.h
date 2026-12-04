// ui_font.h — anti-aliased proportional UI type for QuranNode.
//
// The original UI font (font.h / font.c) is a 5x7 pixel bitmap integer-scaled
// 1..4x — sharp, but blocky and "technical". This is the smooth, modern face:
// DejaVu Sans baked (offline, by tools/fonts/gen_ui_font.py) into a 4bpp
// coverage atlas that we alpha-blend onto the framebuffer. Proportional widths,
// real anti-aliasing, no runtime rasteriser — just a table lookup + blend.
//
// Coordinates: like the pixel font, the `y` you pass is the TOP of the text
// line (the ascender line). Glyphs carry their own vertical offset, so a string
// occupies roughly [y, y + line_height).
#pragma once

#include <stdint.h>
#include "canvas.h"

typedef struct {
    uint8_t  w, h;     // ink bitmap size (px)
    int8_t   bx, by;   // bearing: x from pen, y from line top (ascender)
    uint8_t  adv;      // pen advance
    uint32_t off;      // byte offset into the face's 4bpp coverage blob
} UiGlyph;

typedef struct {
    uint8_t         first, last;   // ASCII range covered
    uint8_t         line_h;        // recommended line advance
    uint8_t         ascent;        // baseline distance from line top
    const UiGlyph  *glyphs;        // [last-first+1]
    const uint8_t  *cov;           // 4bpp coverage (two px/byte, hi nibble first)
} UiFont;

// The baked faces (defined in ui_font_data.h).
extern const UiFont ui_font_display;  // ~25px bold — big screen titles
extern const UiFont ui_font_title;    // ~17px bold — card / row titles
extern const UiFont ui_font_body;     // ~14px regular — labels, values
extern const UiFont ui_font_cap;      // ~11px regular — subtitles, captions

// Pixel width the string will occupy (sum of advances).
int  ui_text_width(const UiFont *f, const char *s);
int  ui_font_height(const UiFont *f);   // line_h

// Draw `s` with its top-left line origin at (x, y), alpha-blended in `color`
// over whatever is already on the canvas (so it anti-aliases against any bg).
void ui_text(Canvas *c, int x, int y, const UiFont *f, const char *s, color_t color);
void ui_text_centered(Canvas *c, int y, const UiFont *f, const char *s, color_t color);
void ui_text_right(Canvas *c, int x, int y, const UiFont *f, const char *s, color_t color);

// Word-wrap `text` to at most `max_w` px per line (proportional-aware). Copies
// each NUL-terminated line into out[i]; returns the line count (<= max_lines).
// Row stride is 48 to match the pixel font's FONT_WRAP_LINE_CAP, so existing
// callers' line buffers are layout-compatible.
int ui_wrap_lines(const UiFont *f, const char *text, int max_w,
                  char out[][48], int max_lines);
