// scene_adhan_clock.c — Adhan Clock (dock) mode.
//
// When the PalmQuran is plugged in and left idle (and the Settings toggle is on),
// app.c auto-switches here: the device becomes a bedside/desk prayer clock. A big
// time, today's six prayer times with the next one highlighted, and a countdown.
// At each prayer the screen raises a full-screen alert and sounds the adhan — the
// real muadhdhin MP3 if one is on the card (audio/adhan.mp3, dropped by the
// content-OTA later), otherwise a soft built-in chime for now.
//
// Staying here is tied to external power: a battery on its own only drifts down,
// so hal_power_is_plugged() infers the cable from the voltage trend. Unplug — or
// press any key — and we drop back to Home (app.c re-docks after it goes idle).
#include "scene.h"
#include "hal.h"
#include "theme.h"
#include "font.h"
#include "canvas.h"
#include "prefs.h"
#include "prayer.h"
#include "qday.h"
#include "plat.h"
#include <stdio.h>
#include <string.h>

// Adhan audio on the card (content-OTA territory); absent until then -> chime.
#define ADHAN_MP3       "audio/adhan.mp3"
#define ADHAN_FAJR_MP3  "audio/adhan_fajr.mp3"
#define ALERT_MAX_MS    120000u    // hard ceiling on how long the alert holds

static PrayerTimes s_pt;
static bool        s_pt_ok;
static int         s_pt_day = -1;      // qday the cached times were computed for

static int         s_fired_day = -1;   // reset the fired set on a new day
static uint8_t     s_fired_mask;       // 1 bit per PrayerId already sounded today

static bool          s_alert;          // a prayer is being announced right now
static PrayerId      s_alert_prayer;
static uint32_t      s_alert_since;
static HalAudioClip *s_adhan_clip;     // NULL => using the chime fallback
static int           s_chime_left;     // remaining chime ticks
static uint32_t      s_chime_next;

static int s_bl_applied = -1;          // last brightness we pushed (avoid spamming)

// --- time helpers ----------------------------------------------------------
static int local_sec_of_day(int64_t *epoch_out)
{
    int64_t e = hal_wall_clock();
    if (epoch_out) *epoch_out = e;
    if (e <= 0) return -1;
    int64_t local = e + (int64_t)prefs_tz_offset_min() * 60;
    return (int)(((local % 86400) + 86400) % 86400);
}

static void fmt_hm12(int min_of_day, char *buf, int n)
{
    int h = min_of_day / 60, m = min_of_day % 60;
    int h12 = h % 12; if (h12 == 0) h12 = 12;
    snprintf(buf, n, "%d:%02d %s", h12, m, h < 12 ? "AM" : "PM");
}

// --- audio -----------------------------------------------------------------
static void end_alert(void)
{
    s_alert = false;
    s_chime_left = 0;
    if (s_adhan_clip) { hal_audio_close(s_adhan_clip); s_adhan_clip = NULL; }
}

static void fire_adhan(PrayerId p)
{
    end_alert();
    s_alert = true;
    s_alert_prayer = p;
    s_alert_since = plat_millis();

    HalAudioClip *a = hal_audio_open(p == PRAYER_FAJR ? ADHAN_FAJR_MP3 : ADHAN_MP3);
    if (!a && p == PRAYER_FAJR) a = hal_audio_open(ADHAN_MP3);
    if (a) { s_adhan_clip = a; hal_audio_play(a); }
    else   { s_chime_left = 3; s_chime_next = plat_millis(); }   // gentle triple chime
}

// --- prayer-time cache + firing --------------------------------------------
static void refresh_times(int64_t epoch)
{
    int today = qday_today();
    if (today != s_pt_day) {
        s_pt_ok = epoch > 0 &&
                  prayer_compute(epoch, prefs_tz_offset_min(), g_prefs.lat, g_prefs.lng, &s_pt);
        s_pt_day = today;
    }
    if (today != s_fired_day) { s_fired_mask = 0; s_fired_day = today; }
}

static void check_fire(int now_min)
{
    if (!s_pt_ok || s_alert) return;
    static const PrayerId SOUNDED[] = {
        PRAYER_FAJR, PRAYER_DHUHR, PRAYER_ASR, PRAYER_MAGHRIB, PRAYER_ISHA,
    };
    for (unsigned i = 0; i < sizeof SOUNDED / sizeof SOUNDED[0]; i++) {
        PrayerId p = SOUNDED[i];
        if (now_min == s_pt.minutes[p] && !(s_fired_mask & (1u << p))) {
            s_fired_mask |= (1u << p);
            fire_adhan(p);
            return;
        }
    }
}

// --- lifecycle -------------------------------------------------------------
static void on_enter(void)
{
    end_alert();
    s_bl_applied = -1;      // force a brightness push on the first tick
    s_pt_day = -1;          // recompute on entry (location/clock may have changed)
}

static void on_leave(void)
{
    end_alert();
    hal_set_brightness(g_prefs.brightness);   // hand the panel back to the user setting
    s_bl_applied = -1;
}

static void apply_brightness(int sec_of_day)
{
    int want;
    if (s_alert)              want = g_prefs.brightness < 60 ? 60 : g_prefs.brightness;
    else if (sec_of_day < 0)  want = g_prefs.brightness;
    else {
        int h = sec_of_day / 3600;
        if (h >= 22 || h < 6) want = 12;                                   // night: very dim
        else                  want = g_prefs.brightness > 70 ? 70 : g_prefs.brightness;
    }
    if (want != s_bl_applied) { hal_set_brightness(want); s_bl_applied = want; }
}

static void on_tick(uint32_t dt_ms)
{
    (void)dt_ms;
    // Leave the moment external power goes away (the whole premise of the dock).
    if (!hal_power_is_plugged()) { scene_switch(SCENE_HOME); return; }

    int64_t epoch = 0;
    int sec = local_sec_of_day(&epoch);
    refresh_times(epoch);
    if (sec >= 0) check_fire(sec / 60);

    // Service the chime fallback (spaced so it reads as a bell, not a buzz).
    if (s_chime_left > 0 && plat_millis() >= s_chime_next) {
        hal_audio_click(true);
        s_chime_next = plat_millis() + 280;
        s_chime_left--;
    }

    // Auto-dismiss the alert once the sound is done (or after the ceiling).
    if (s_alert) {
        uint32_t el = plat_millis() - s_alert_since;
        bool done = s_adhan_clip ? (el > 2000 && !hal_audio_is_playing(s_adhan_clip))
                                 : (s_chime_left == 0 && el > 4000);
        if (done || el > ALERT_MAX_MS) end_alert();
    }

    apply_brightness(sec);
}

// --- drawing ---------------------------------------------------------------
static void draw_battery(Canvas *c, int x, int y, int pct, bool plugged)
{
    int w = 24, h = 12;
    canvas_rect(c, x, y, w, h, THEME_DIM);
    canvas_rect_fill(c, x + w, y + 3, 2, h - 6, THEME_DIM);   // nub
    if (pct >= 0) {
        int fill = (w - 4) * pct / 100; if (fill < 0) fill = 0; if (fill > w - 4) fill = w - 4;
        color_t col = pct <= 15 ? THEME_BADGE : plugged ? THEME_ACTIVE : THEME_LABEL;
        canvas_rect_fill(c, x + 2, y + 2, fill, h - 4, col);
    }
    if (plugged)   // a small charge bolt in the nub area
        ui_text(c, x + w + 5, y - 2, &ui_font_cap, "+", THEME_ACTIVE);
}

static void draw_clock_face(Canvas *c)
{
    int64_t epoch = 0;
    int sec = local_sec_of_day(&epoch);

    // Top rail: date (left) + battery (right).
    char date[24]; qday_format(qday_today(), date, sizeof date);
    ui_text(c, 14, 14, &ui_font_body, date, THEME_LABEL);
    draw_battery(c, CANVAS_WIDTH - 54, 16, hal_power_battery_pct(), hal_power_is_plugged());

    // Big time.
    Font big = font_large; big.scale = 6;                    // 5x7 @ 6x = 30x42 px
    char hm[8];
    if (sec < 0) snprintf(hm, sizeof hm, "--:--");
    else {
        int mm = (sec / 60) % 60, hh = sec / 3600;
        int h12 = hh % 12; if (h12 == 0) h12 = 12;
        bool colon = (plat_millis() / 500) & 1;
        snprintf(hm, sizeof hm, "%d%c%02d", h12, colon ? ':' : ' ', mm);
    }
    int tw = font_string_width(&big, hm);
    font_draw_string(c, (CANVAS_WIDTH - tw) / 2, 70, &big, hm, THEME_TEXT);
    if (sec >= 0) {
        int hh = sec / 3600;
        ui_text_centered(c, 120, &ui_font_body, hh < 12 ? "AM" : "PM", THEME_DIM);
    } else {
        ui_text_centered(c, 120, &ui_font_cap, "Set the clock in Settings", THEME_DIM);
    }

    // Next-prayer banner.
    if (s_pt_ok && sec >= 0) {
        PrayerId which;
        int until = prayer_next(&s_pt, sec / 60, &which);
        char cd[24];
        if (until >= 60) snprintf(cd, sizeof cd, "in %dh %02dm", until / 60, until % 60);
        else             snprintf(cd, sizeof cd, "in %dm", until);
        char line[48];
        snprintf(line, sizeof line, "%s  %s", prayer_name(which), cd);
        ui_text_centered(c, 150, &ui_font_title, line, THEME_ACCENT);

        // The six times.
        static const PrayerId ORDER[] = {
            PRAYER_FAJR, PRAYER_SUNRISE, PRAYER_DHUHR,
            PRAYER_ASR, PRAYER_MAGHRIB, PRAYER_ISHA,
        };
        int y = 196, rowh = 44;
        int now_min = sec / 60;
        for (unsigned i = 0; i < sizeof ORDER / sizeof ORDER[0]; i++) {
            PrayerId p = ORDER[i];
            bool is_next = (p == which);
            bool past = s_pt.minutes[p] <= now_min && !is_next;
            if (is_next) theme_sel_block(c, 10, y - 2, CANVAS_WIDTH - 20, rowh - 6);
            color_t fg = is_next ? THEME_SEL_TEXT : past ? THEME_DIM : THEME_TEXT;
            color_t lc = (p == PRAYER_SUNRISE) ? (is_next ? THEME_SEL_TEXT : THEME_DIM) : fg;
            ui_text(c, 24, y + 9, &ui_font_body, prayer_name(p), lc);
            char t[16]; fmt_hm12(s_pt.minutes[p], t, sizeof t);
            int wpx = ui_text_width(&ui_font_body, t);
            ui_text(c, CANVAS_WIDTH - 24 - wpx, y + 9, &ui_font_body, t, fg);
            y += rowh;
        }
    } else if (sec >= 0) {
        ui_text_centered(c, 220, &ui_font_cap, "Set your location for prayer times", THEME_DIM);
    }

    theme_hint(c, "Plugged in \xb7 press any key for menu");
}

static void draw_alert(Canvas *c)
{
    canvas_rect_fill(c, 0, 0, CANVAS_WIDTH, CANVAS_HEIGHT, THEME_PANEL);
    uint32_t t = plat_millis();
    canvas_rect(c, 16, 16, CANVAS_WIDTH - 32, CANVAS_HEIGHT - 32, THEME_GRID);

    ui_text_centered(c, 150, &ui_font_cap, "It is time for", THEME_LABEL);
    ui_text_centered(c, 178, &ui_font_display, prayer_name(s_alert_prayer), THEME_TITLE);
    ui_text_centered(c, 224, &ui_font_title, "Allahu Akbar", THEME_ACTIVE);

    char t12[16]; fmt_hm12(s_pt.minutes[s_alert_prayer], t12, sizeof t12);
    ui_text_centered(c, 262, &ui_font_body, t12, THEME_TEXT);

    // Soft pulse dot so a silent (chime-done) alert still reads as live.
    bool on = (t / 600) & 1;
    canvas_circle_fill(c, CANVAS_WIDTH / 2, 300, 4, on ? THEME_ACCENT : THEME_GRID);

    theme_hint(c, "press any key to dismiss");
}

static void on_render(Canvas *c)
{
    theme_clear(c);
    theme_header(c, "Adhan Clock", THEME_TITLE, NULL, THEME_DIM);
    if (s_alert) draw_alert(c);
    else         draw_clock_face(c);
}

static void on_input(InputEvent e)
{
    (void)e;
    if (s_alert) { end_alert(); return; }   // acknowledge, stay docked
    scene_switch(SCENE_HOME);                 // any key leaves the dock
}

static const SceneCallbacks CB = {
    .on_enter = on_enter,
    .on_exit = on_leave,   // on_leave, not on_exit: the latter collides with libc
    .on_render = on_render,
    .on_input = on_input,
    .on_tick = on_tick,
};

void scene_adhan_clock_register(void) { scene_register(SCENE_ADHAN_CLOCK, &CB); }
