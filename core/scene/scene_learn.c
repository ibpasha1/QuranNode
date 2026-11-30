// scene_learn.c — the "Learn" hub.
//
// Groups the four study modes that used to sit loose on Home — Lessons (hifz),
// Meanings (tafsir game), Recite (teacher), and Practice (ayah loops) — behind a
// single Home tile so the launcher stays short.
//
// Presented as a modern 2x2 card grid: rounded, colour-tinted tiles with a
// smooth anti-aliased sans (ui_font), one accent hue per mode. The dark
// "mushaf" identity is kept — deep tinted cards on the near-black emerald bg —
// but the blocky pixel font and flat slabs are gone.
//
// Launching a mode records this hub as its BACK target (scene_set_return), so a
// mode entered from here returns here rather than skipping to Home.
#include "scene.h"
#include "theme.h"
#include "font.h"
#include "ui_font.h"
#include "canvas.h"
#include "hal.h"

typedef struct {
    const char *label;
    const char *desc;
    UiIcon      icon;
    color_t     accent;   // vivid hue: icon + selection
    color_t     fill;     // deep tinted card background
    color_t     fill_sel; // slightly lifted background when focused
    SceneID     target;
} LearnItem;

static const LearnItem ITEMS[] = {
    { "Lessons",  "Hifz plan",      ICON_NOTE,
      RGB565(120, 205, 145), RGB565(20, 36, 26), RGB565(28, 48, 34), SCENE_HIFZ },
    { "Meanings", "Word meanings",  ICON_FX,
      RGB565(240, 192, 92),  RGB565(40, 33, 15), RGB565(54, 44, 20), SCENE_TAFSIR },
    { "Recite",   "Get feedback",   ICON_WAVE,
      RGB565(112, 190, 224), RGB565(16, 31, 40), RGB565(22, 42, 54), SCENE_TEACHER },
    { "Practice", "Loop & drill",   ICON_REPEAT,
      RGB565(190, 150, 232), RGB565(30, 23, 42), RGB565(40, 31, 56), SCENE_LOOP },
};
#define N_ITEMS ((int)(sizeof(ITEMS) / sizeof(ITEMS[0])))
#define N_COLS  2

static int s_sel;

static void on_enter(void) { s_sel = 0; }

static void draw_card(Canvas *c, int x, int y, int w, int h, const LearnItem *it,
                      bool sel)
{
    const int r = 14;
    canvas_rect_rounded_fill(c, x, y, w, h, r, sel ? it->fill_sel : it->fill);
    if (sel) {
        // 2px accent frame — the focus ring.
        canvas_rect_rounded(c, x, y, w, h, r, it->accent);
        canvas_rect_rounded(c, x + 1, y + 1, w - 2, h - 2, r - 1, it->accent);
    }

    // Icon badge: a soft rounded chip in the accent hue, icon knocked out dark.
    const int chip = 34, cpx = x + 14, cpy = y + 14;
    canvas_rect_rounded_fill(c, cpx, cpy, chip, chip, 9, it->accent);
    theme_icon(c, cpx + (chip - 9) / 2, cpy + (chip - 9) / 2, it->icon,
               it->fill, it->accent);

    // Title + subtitle sit lower-left, mushaf-modern.
    ui_text(c, x + 14, y + h - 52, &ui_font_title, it->label, THEME_TEXT);
    ui_text(c, x + 14, y + h - 28, &ui_font_cap, it->desc, THEME_DIM);

    // Chevron, bottom-right, in the card's accent.
    ui_text_right(c, x + w - 12, y + h - 30, &ui_font_title, ">",
                  sel ? it->accent : THEME_DIM);
}

static void on_render(Canvas *c)
{
    theme_clear(c);

    // Big smooth screen title (no chrome bar) + a quiet one-liner beneath it.
    ui_text(c, 16, 18, &ui_font_display, "Learn", THEME_TITLE);
    ui_text(c, 18, 52, &ui_font_cap, "Choose a study mode", THEME_LABEL);

    const int margin = 14, gap = 12, top = 78;
    const int cw = (CANVAS_WIDTH - margin * 2 - gap) / N_COLS;
    const int ch = 150;
    for (int i = 0; i < N_ITEMS; i++) {
        int col = i % N_COLS, rowi = i / N_COLS;
        int x = margin + col * (cw + gap);
        int y = top + rowi * (ch + gap);
        draw_card(c, x, y, cw, ch, &ITEMS[i], i == s_sel);
    }

    KeyChip chips[3] = {
        { "^v", "CHOOSE", 4, { INPUT_NAV_UP, INPUT_NAV_DOWN,
                               INPUT_ENC_CW, INPUT_ENC_CCW } },
        { "OK", "OPEN", 2, { INPUT_NAV_SELECT, INPUT_ENC_PUSH } },
        { "BK", "HOME", 1, { INPUT_BTN_BACK } },
    };
    theme_keybar(c, chips, 3);
}

// Encoder walks the cards linearly; the D-pad moves within the 2-D grid.
static void move_to(int next)
{
    if (next < 0 || next >= N_ITEMS || next == s_sel) return;
    s_sel = next;
    hal_audio_click(false);
}

static void move_grid(int dcol, int drow)
{
    int col = s_sel % N_COLS + dcol;
    int rowi = s_sel / N_COLS + drow;
    int rows = (N_ITEMS + N_COLS - 1) / N_COLS;
    if (col < 0 || col >= N_COLS || rowi < 0 || rowi >= rows) return;
    move_to(rowi * N_COLS + col);
}

static void activate(void)
{
    hal_audio_click(true);
    scene_set_return(SCENE_LEARN);   // so the mode's BACK returns to this hub
    scene_switch(ITEMS[s_sel].target);
}

static void on_input(InputEvent e)
{
    switch (e.type) {
    case INPUT_ENC_CCW:  move_to(s_sel - 1); break;
    case INPUT_ENC_CW:   move_to(s_sel + 1); break;
    case INPUT_NAV_UP:    move_grid(0, -1); break;
    case INPUT_NAV_DOWN:  move_grid(0, +1); break;
    case INPUT_NAV_LEFT:  move_grid(-1, 0); break;
    case INPUT_NAV_RIGHT: move_grid(+1, 0); break;
    case INPUT_NAV_SELECT:
    case INPUT_ENC_PUSH: activate(); break;
    case INPUT_BTN_BACK:
    case INPUT_BTN_MENU: scene_switch(SCENE_HOME); break;
    default: break;
    }
}

static const SceneCallbacks CB = {
    .on_enter = on_enter,
    .on_render = on_render,
    .on_input = on_input,
};

void scene_learn_register(void) { scene_register(SCENE_LEARN, &CB); }
