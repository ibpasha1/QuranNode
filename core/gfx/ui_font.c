// ui_font.c — renderer for the baked anti-aliased UI faces (see ui_font.h).
#include "ui_font.h"
#include "ui_font_data.h"   // GENERATED — the face tables + coverage blobs
#include <string.h>

static const UiGlyph *glyph_of(const UiFont *f, unsigned char ch)
{
    if (ch < f->first || ch > f->last) return NULL;
    return &f->glyphs[ch - f->first];
}

int ui_text_width(const UiFont *f, const char *s)
{
    int w = 0;
    for (; *s; s++) {
        const UiGlyph *g = glyph_of(f, (unsigned char)*s);
        if (g) w += g->adv;
    }
    return w;
}

int ui_font_height(const UiFont *f) { return f->line_h; }

void ui_text(Canvas *c, int x, int y, const UiFont *f, const char *s, color_t color)
{
    int pen = x;
    for (; *s; s++) {
        const UiGlyph *g = glyph_of(f, (unsigned char)*s);
        if (!g) continue;
        int gx = pen + g->bx;
        int gy = y + g->by;
        const uint8_t *cov = f->cov + g->off;
        int i = 0;                      // linear pixel index into the glyph
        for (int row = 0; row < g->h; row++) {
            for (int col = 0; col < g->w; col++, i++) {
                uint8_t byte = cov[i >> 1];
                uint8_t nib = (i & 1) ? (byte & 0x0F) : (byte >> 4);
                if (nib) {
                    // 0..15 -> 0..255 alpha (17 * nib).
                    canvas_pixel_blend(c, gx + col, gy + row, color,
                                       (uint8_t)(nib * 17));
                }
            }
        }
        pen += g->adv;
    }
}

void ui_text_centered(Canvas *c, int y, const UiFont *f, const char *s, color_t color)
{
    ui_text(c, (c->width - ui_text_width(f, s)) / 2, y, f, s, color);
}

void ui_text_right(Canvas *c, int x, int y, const UiFont *f, const char *s, color_t color)
{
    ui_text(c, x - ui_text_width(f, s), y, f, s, color);
}

// Greedy word wrap on spaces, measuring real proportional widths. A single word
// wider than max_w is hard-clamped by character so a line can never overflow.
int ui_wrap_lines(const UiFont *f, const char *text, int max_w,
                  char out[][48], int max_lines)
{
    if (!text || max_lines <= 0) return 0;
    const int CAP = 48;
    int nlines = 0;
    char line[48];
    int llen = 0;
    const char *p = text;
    while (*p && nlines < max_lines) {
        while (*p == ' ') p++;                     // skip a run of spaces
        const char *w = p;
        while (*p && *p != ' ') p++;
        int wlen = (int)(p - w);
        if (wlen == 0) break;
        if (wlen > CAP - 1) wlen = CAP - 1;

        // Chars the line would hold if we appended this word (plus a joining
        // space). A line can break two ways: it would overflow the pixel width,
        // OR it would overflow the 48-byte buffer — the latter matters at wide
        // max_w (e.g. a full-width translation line runs past 47 chars well
        // before it runs past the width). Check the width only when it still
        // fits the buffer, so the probe copy can never overrun.
        int need = llen ? llen + 1 + wlen : wlen;
        bool over_w = false;
        if (llen && need <= CAP - 1) {
            char probe[48];
            memcpy(probe, line, llen); probe[llen] = ' ';
            memcpy(probe + llen + 1, w, wlen); probe[need] = '\0';
            over_w = ui_text_width(f, probe) > max_w;
        }
        if (llen && (need > CAP - 1 || over_w)) {
            memcpy(out[nlines], line, llen); out[nlines][llen] = '\0'; nlines++;
            llen = 0;
            if (nlines >= max_lines) break;
            memcpy(line, w, wlen); llen = wlen;    // start fresh with this word
        } else if (!llen) {
            memcpy(line, w, wlen); llen = wlen;
        } else {
            line[llen] = ' '; memcpy(line + llen + 1, w, wlen); llen = need;
        }
    }
    if (llen && nlines < max_lines) {
        memcpy(out[nlines], line, llen); out[nlines][llen] = '\0'; nlines++;
    }
    return nlines;
}
