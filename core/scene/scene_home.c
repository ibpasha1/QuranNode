// scene_home.c — the launcher home.
//
// Boot lands here: a hero "continue reading" widget (the real resume point,
// framed like an illuminated mushaf margin), a live next-prayer strip, and the
// app list — Quran, Lessons, Quran Teacher, Practice, Library, Settings.
// Lessons/Teacher are visible but marked SOON until those modes exist. The
// bottom keybar mirrors the physical buttons in real time.
#include "scene.h"
#include "player.h"
#include "progress.h"
#include "khatm.h"
#include "quran_db.h"
#include "prayer.h"
#include "prefs.h"
#include "theme.h"
#include "font.h"
#include "canvas.h"
#include "hal.h"
#include <stdio.h>

typedef struct {
    const char *label;
    UiIcon      icon;
    SceneID     target;   // SCENE_COUNT = not built yet
} HomeItem;

static const HomeItem ITEMS[] = {
    { "Quran",         ICON_BOOK,   SCENE_NAV },
    { "Progress",      ICON_INFO,   SCENE_PROGRESS },
    { "Learn",         ICON_NOTE,   SCENE_LEARN },
    { "Library",       ICON_FOLDER, SCENE_LIBRARY },
    { "Classroom",     ICON_WAVE,   SCENE_CIRCLE },
    { "Settings",      ICON_GEAR,   SCENE_SETTINGS },
};
#define N_ITEMS ((int)(sizeof(ITEMS) / sizeof(ITEMS[0])))

static int s_sel = 0;     // 0 = hero card, 1..N_ITEMS = ITEMS[s_sel-1]
static int s_toast = 0;   // frames left on the "Coming soon" toast
static bool s_update_seen = false;   // one-shot: have we announced the update yet
static int s_update_toast = 0;       // frames left on the "update available" popup

static void resume_into_reader(void)
{
    ResumePoint r = progress_has_resume() ? progress_resume()
                                          : (ResumePoint){ 1, 1, 1.0f };
    // Speed follows the current Settings preference, not the rate captured in
    // the resume point (which is stale once the user edits it in Settings).
    player_set_rate(&g_player, g_prefs.rate);
    player_load(&g_player, r.surah, r.ayah);
    scene_set_return(SCENE_HOME);   // reader's BACK returns here (clears any stale origin)
    scene_switch(SCENE_READER);
}

// "7:43 PM" from minutes-after-midnight.
static void fmt12(int min, char *b, int n)
{
    int h = (min / 60) % 24, m = min % 60;
    const char *ap = h >= 12 ? "PM" : "AM";
    h %= 12;
    if (h == 0) h = 12;
    snprintf(b, n, "%d:%02d %s", h, m, ap);
}

// Double-rule frame with corner ticks — the illuminated-margin nod.
static void hero_frame(Canvas *c, int x, int y, int w, int h, bool sel)
{
    color_t outer = sel ? THEME_ACCENT : THEME_GRID;
    color_t inner = sel ? THEME_BAR : THEME_GRID;
    canvas_rect(c, x, y, w, h, outer);
    canvas_rect(c, x + 3, y + 3, w - 6, h - 6, inner);
    // Corner ticks bridging the two rules.
    canvas_rect_fill(c, x + 1, y + 1, 2, 2, outer);
    canvas_rect_fill(c, x + w - 3, y + 1, 2, 2, outer);
    canvas_rect_fill(c, x + 1, y + h - 3, 2, 2, outer);
    canvas_rect_fill(c, x + w - 3, y + h - 3, 2, 2, outer);
}

static void on_render(Canvas *c)
{
    theme_clear(c);

    // Wall clock (may be unknown on-device before NTP).
    int64_t epoch = hal_wall_clock();
    int tz = prefs_tz_offset_min();
    int now_min = -1;
    char clock[12] = "--:--";
    if (epoch > 0) {
        now_min = (int)(((epoch + (int64_t)tz * 60) % 86400) / 60);
        fmt12(now_min, clock, sizeof(clock));
    }
    theme_header(c, "QURANNODE", THEME_TITLE, clock,
                 epoch > 0 ? THEME_TEXT : THEME_DIM);

    // --- Hero: continue reading -------------------------------------------
    const int hx = 10, hy = 22, hw = CANVAS_WIDTH - 20, hh = 100;
    bool hero_sel = (s_sel == 0);
    canvas_rect_fill(c, hx, hy, hw, hh, hero_sel ? THEME_ROW : THEME_PANEL);
    hero_frame(c, hx, hy, hw, hh, hero_sel);

    ResumePoint r = progress_has_resume() ? progress_resume()
                                          : (ResumePoint){ 1, 1, 1.0f };
    int ayat = qdb_ayah_count(r.surah);
    int juz = qdb_juz_of(r.surah, r.ayah);

    ui_text(c, hx + 12, hy + 10, &ui_font_cap, "CONTINUE READING",
                     THEME_LABEL);
    // The badge is this surah's completion — the same figure the surah list
    // shows — so the number next to the surah name means what you'd expect.
    // Whole-mushaf progress is carried by the "of 604 pages" foot below.
    const KhatmStats *k = khatm_stats();
    float sfrac = khatm_surah_frac(r.surah);
    char badge[12];
    snprintf(badge, sizeof(badge), "%d%%", (int)(sfrac * 100.f + 0.5f));
    ui_text_right(c, hx + hw - 12, hy + 10, &ui_font_cap, badge,
                           THEME_TITLE);

    ui_text_centered(c, hy + 26, &ui_font_title, qdb_surah_name(r.surah),
                              THEME_TEXT);
    char sub[44];
    snprintf(sub, sizeof(sub), "Ayah %d of %d   ·   Juz %d   ·   p%d",
             r.ayah, ayat, juz, qdb_page_of(r.surah, r.ayah));
    ui_text_centered(c, hy + 52, &ui_font_cap, sub, THEME_DIM);

    // Bar tracks this surah, matching the badge above it; the foot below gives
    // the whole-mushaf figure ("of 604 pages") so both views are still present.
    canvas_progress_bar(c, hx + 14, hy + 66, hw - 28, 5, sfrac,
                        THEME_ACCENT, THEME_GRID);

    // Foot: today's goal — the "what do I do now to stay on track" cue. Mirrors
    // the pace maths the Progress scene shows (quota vs. read-today, ± vs. the
    // straight-line plan). Falls back to whole-mushaf progress / a goal nudge
    // when there's no daily target to speak of.
    char foot[48];
    color_t fc = THEME_LABEL;
    if (!k->have_day) {
        snprintf(foot, sizeof(foot), "%.0f of 604 pages", (double)k->pages);
    } else if (k->complete) {
        snprintf(foot, sizeof(foot), "Khatm complete");
        fc = THEME_ACTIVE;
    } else if (!k->have_goal) {
        snprintf(foot, sizeof(foot), "Set a daily goal in Progress");
        fc = THEME_ACCENT;
    } else if (k->overdue) {
        snprintf(foot, sizeof(foot), "Behind schedule - extend goal");
        fc = THEME_BADGE;
    } else {
        // Name the scope for a narrowed goal ("Juz 30", "Al-Baqarah") so the
        // cue reads as this goal, not the whole mushaf. Whole-Quran goals keep
        // the plain "Today:" wording.
        char scope[20] = "";
        if (k->scope_from_page > 1 || k->scope_to_page < QDB_PAGE_COUNT)
            khatm_scope_name(k->scope_from_page, k->scope_to_page, scope,
                             sizeof(scope));
        uint32_t owed = k->quota_mpages > k->today_mpages
                      ? k->quota_mpages - k->today_mpages : 0;
        if (owed == 0) {
            if (scope[0])
                snprintf(foot, sizeof(foot), "%s  ·  today's goal met", scope);
            else if (k->streak > 0)
                snprintf(foot, sizeof(foot), "Today's goal met  ·  %d %s streak",
                         k->streak, k->streak == 1 ? "day" : "days");
            else
                snprintf(foot, sizeof(foot), "Today's goal met");
            fc = THEME_ACTIVE;
        } else {
            bool behind = k->delta_mpages <= -1000;
            char lead[24];
            if (scope[0]) snprintf(lead, sizeof(lead), "%s: ", scope);
            else          snprintf(lead, sizeof(lead), "Today: ");
            snprintf(foot, sizeof(foot), "%s%.1f pg left  ·  %s",
                     lead, (double)owed / 1000.0, behind ? "behind" : "on track");
            fc = behind ? THEME_BADGE : THEME_ACTIVE;
        }
    }
    ui_text_centered(c, hy + 78, &ui_font_cap, foot, fc);

    // --- Next prayer strip ---------------------------------------------------
    const int py = 132, ph = 22;
    canvas_rect_fill(c, 0, py, CANVAS_WIDTH, ph, THEME_PANEL);
    canvas_hline(c, 0, py, CANVAS_WIDTH, THEME_GRID);
    canvas_hline(c, 0, py + ph - 1, CANVAS_WIDTH, THEME_GRID);
    PrayerTimes pt;
    if (now_min >= 0 &&
        prayer_compute(epoch, tz, g_prefs.lat, g_prefs.lng, &pt)) {
        PrayerId next;
        int until = prayer_next(&pt, now_min, &next);
        char at[12], in[20];
        fmt12(pt.minutes[next], at, sizeof(at));
        if (until >= 60)
            snprintf(in, sizeof(in), "in %dh %02dm", until / 60, until % 60);
        else
            snprintf(in, sizeof(in), "in %dm", until);
        char name[12];
        snprintf(name, sizeof(name), "%s", prayer_name(next));
        for (char *p = name; *p; p++)
            if (*p >= 'a' && *p <= 'z') *p += 'A' - 'a';
        ui_text(c, 12, py + 7, &ui_font_cap, name, THEME_TITLE);
        char rest[16];
        snprintf(rest, sizeof(rest), "  %s", at);
        ui_text(c, 12 + ui_text_width(&ui_font_cap, name), py + 7,
                         &ui_font_cap, rest, THEME_TEXT);
        ui_text_right(c, CANVAS_WIDTH - 12, py + 7, &ui_font_cap, in,
                               THEME_DIM);
    } else {
        ui_text(c, 12, py + 7, &ui_font_cap, "PRAYER TIMES", THEME_LABEL);
        ui_text_right(c, CANVAS_WIDTH - 12, py + 7, &ui_font_cap,
                               "clock not set", THEME_DIM);
    }

    // --- App list ------------------------------------------------------------
    // 7 rows at the old 38+5 pitch ran to y=464, exactly under the keybar (and
    // the toast at 442 landed inside the last row). 34+4 fits them in 168..430.
    bool upd = hal_ota_update_available();   // badge the Settings row if pending
    const int ly = 168, row_h = 34, gap = 4;
    for (int i = 0; i < N_ITEMS; i++) {
        int y = ly + i * (row_h + gap);
        bool sel = (s_sel == i + 1);
        bool soon = (ITEMS[i].target == SCENE_COUNT);
        if (sel) {
            theme_sel_block(c, 10, y, CANVAS_WIDTH - 20, row_h);
        } else {
            canvas_rect_fill(c, 10, y, CANVAS_WIDTH - 20, row_h, THEME_PANEL);
            canvas_rect(c, 10, y, CANVAS_WIDTH - 20, row_h, THEME_GRID);
        }
        color_t fg = sel ? THEME_SEL_TEXT : (soon ? THEME_DIM : THEME_TEXT);
        theme_icon(c, 24, y + (row_h - 9) / 2, ITEMS[i].icon,
                   sel ? THEME_SEL_TEXT : THEME_LABEL,
                   sel ? THEME_SEL_BG : THEME_PANEL);
        ui_text(c, 44, y + (row_h - 14) / 2, &ui_font_body,
                         ITEMS[i].label, fg);
        const char *tag = ">";
        color_t tagc = sel ? THEME_SEL_TEXT : THEME_DIM;
        if (soon) {
            tag = "SOON";
            tagc = sel ? THEME_SEL_TEXT : THEME_BADGE;
        } else if (upd && ITEMS[i].target == SCENE_SETTINGS) {
            tag = "UPDATE";
            tagc = sel ? THEME_SEL_TEXT : THEME_BADGE;
        }
        ui_text_right(c, CANVAS_WIDTH - 22, y + (row_h - 7) / 2,
                               &ui_font_cap, tag, tagc);
    }

    // Notification above the keybar. A pending firmware update takes precedence
    // over the "coming soon" nudge — it points the user at Settings > Update.
    if (s_update_toast > 0) {
        const char *msg = "Update available - open Settings";
        int tw = ui_text_width(&ui_font_cap, msg) + 16;
        int tx = (CANVAS_WIDTH - tw) / 2, ty = CANVAS_HEIGHT - THEME_KEYBAR_H - 22;
        canvas_rect_fill(c, tx, ty, tw, 14, THEME_PANEL);
        canvas_rect(c, tx, ty, tw, 14, THEME_ACCENT);
        ui_text_centered(c, ty + 4, &ui_font_cap, msg, THEME_ACCENT);
    } else if (s_toast > 0) {
        const char *msg = "Coming soon, insha'Allah";
        int tw = ui_text_width(&ui_font_cap, msg) + 16;
        int tx = (CANVAS_WIDTH - tw) / 2, ty = CANVAS_HEIGHT - THEME_KEYBAR_H - 22;
        canvas_rect_fill(c, tx, ty, tw, 14, THEME_PANEL);
        canvas_rect(c, tx, ty, tw, 14, THEME_BADGE);
        ui_text_centered(c, ty + 4, &ui_font_cap, msg, THEME_BADGE);
    }

    // --- Live keybar ---------------------------------------------------------
    bool on_soon = s_sel > 0 && ITEMS[s_sel - 1].target == SCENE_COUNT;
    KeyChip chips[3] = {
        { "^v", "CHOOSE", 4, { INPUT_NAV_UP, INPUT_NAV_DOWN,
                               INPUT_ENC_CW, INPUT_ENC_CCW } },
        { "OK", s_sel == 0 ? "RESUME" : (on_soon ? "PEEK" : "OPEN"), 2,
          { INPUT_NAV_SELECT, INPUT_ENC_PUSH } },
        { "PL", "RESUME", 1, { INPUT_BTN_PLAY } },
    };
    theme_keybar(c, chips, 3);
}

static void move(int dir)
{
    int next = s_sel + dir;
    if (next < 0 || next > N_ITEMS) return;
    s_sel = next;
    hal_audio_click(false);
}

static void activate(void)
{
    hal_audio_click(true);
    if (s_sel == 0) { resume_into_reader(); return; }
    const HomeItem *it = &ITEMS[s_sel - 1];
    if (it->target == SCENE_COUNT) { s_toast = 60; return; }
    scene_switch(it->target);
}

static void on_tick(uint32_t dt_ms)
{
    (void)dt_ms;
    if (s_toast > 0) s_toast--;
    if (s_update_toast > 0) s_update_toast--;
    // The moment the background check reports a newer release, pop the notice
    // once (~5s at 30fps); the Settings-row "UPDATE" badge then persists.
    if (!s_update_seen && hal_ota_update_available()) {
        s_update_seen = true;
        s_update_toast = 150;
    }
}

static void on_input(InputEvent e)
{
    switch (e.type) {
    case INPUT_NAV_UP:
    case INPUT_ENC_CCW:   move(-1); break;
    case INPUT_NAV_DOWN:
    case INPUT_ENC_CW:    move(+1); break;
    case INPUT_NAV_SELECT:
    case INPUT_ENC_PUSH:  activate(); break;
    // Long-press the hero for the khatm screen — one press from boot.
    case INPUT_NAV_SELECT_LONG:
    case INPUT_ENC_PUSH_LONG:
        if (s_sel == 0) scene_switch(SCENE_PROGRESS);
        break;
    case INPUT_BTN_PLAY:  resume_into_reader(); break;
    case INPUT_NAV_RIGHT:
    case INPUT_BTN_MENU:  scene_switch(SCENE_NAV); break;
    case INPUT_NAV_LEFT:  scene_switch(SCENE_LIBRARY); break;
    default: break;
    }
}

static const SceneCallbacks CB = {
    .on_render = on_render,
    .on_input = on_input,
    .on_tick = on_tick,
};

void scene_home_register(void) { scene_register(SCENE_HOME, &CB); }
