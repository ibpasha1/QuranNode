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

        // Would appending this word (plus a joining space) overflow the width?
        char probe[48];
        int plen = 0;
        if (llen) { memcpy(probe, line, llen); plen = llen; probe[plen++] = ' '; }
        memcpy(probe + plen, w, wlen); plen += wlen; probe[plen] = '\0';
        if (llen && ui_text_width(f, probe) > max_w) {
            memcpy(out[nlines], line, llen); out[nlines][llen] = '\0'; nlines++;
            llen = 0;
            if (nlines >= max_lines) break;
            memcpy(line, w, wlen); llen = wlen;    // start fresh with this word
        } else {
            memcpy(line, probe, plen); llen = plen;
        }
    }
    if (llen && nlines < max_lines) {
        memcpy(out[nlines], line, llen); out[nlines][llen] = '\0'; nlines++;
    }
    return nlines;
}
