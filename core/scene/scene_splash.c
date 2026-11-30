// scene_splash.c — the boot splash.
//
// Replaces the old blocking "Checking for updates..." boot screen. On enter we
// kick off a background version probe (hal_ota_check_start — also grabs NTP time
// on-device) and play the Basmalah while a calm "PalmQuran" plate fades in.
// The splash holds until the recitation finishes (floor + ceiling guards); any
// key skips straight through. If a newer release turns up, Home surfaces a badge
// pointing at Settings > Update firmware — we never interrupt the boot to flash.
#include "scene.h"
#include "hal.h"
#include "theme.h"
#include "font.h"
#include "canvas.h"
#include "plat.h"
#include <stddef.h>

#define SPLASH_MIN_MS   1400u    // hold at least this long (even with no audio)
#define SPLASH_MAX_MS  12000u    // ...but never sit here forever
#define FADE_MS          600u    // plate fade-in

static HalAudioClip *s_clip;
static uint32_t s_t0;
static bool s_done;

static void go_home(void)
{
    if (s_done) return;
    s_done = true;
    // First run: no Wi-Fi credentials yet → send the user through onboarding
    // (SoftAP + QR) before Home. Once creds are stored this is skipped.
    scene_switch(hal_wifi_have_creds() ? SCENE_HOME : SCENE_WIFI_SETUP);
}

static void on_enter(void)
{
    s_t0 = plat_millis();
    s_done = false;

    // Background: compare the installed build against the latest release, and
    // sync the clock while the radio is up. Non-blocking; instant no-op offline.
    // Verified safe to run concurrently with rendering — the display corruption
    // was the SPI clock (see pin_config.h), not Wi-Fi/PSRAM bus contention.
    hal_ota_check_start();

    // The Basmalah — Al-Fatihah 1:1, the same recitation the reader uses. Volume
    // and output routing were already applied by prefs_init() before we got here.
    s_clip = hal_audio_open("audio/abdulbasit/1/1.mp3");
    if (s_clip) hal_audio_play(s_clip);
}

static void on_leave(void)
{
    if (s_clip) { hal_audio_close(s_clip); s_clip = NULL; }
}

static void on_tick(uint32_t dt_ms)
{
    (void)dt_ms;
    if (s_done) return;
    uint32_t el = plat_millis() - s_t0;
    // The 400ms grace lets decode spin up before we trust "not playing".
    bool audio_done = !s_clip || (el > 400 && !hal_audio_is_playing(s_clip));
    if ((el >= SPLASH_MIN_MS && audio_done) || el >= SPLASH_MAX_MS)
        go_home();
}

static void on_input(InputEvent e)
{
    (void)e;
    go_home();
}

static void on_render(Canvas *c)
{
    theme_clear(c);

    uint32_t el = plat_millis() - s_t0;
    uint8_t a = el >= FADE_MS ? 255 : (uint8_t)(el * 255u / FADE_MS);

    int cx = c->width / 2, cy = c->height / 2;

    // Illuminated-margin nod: a double-rule plate around the wordmark.
    color_t frame = color_blend(THEME_BG, THEME_GRID, a);
    const int fw = 240, fh = 158;
    canvas_rect(c, cx - fw / 2, cy - fh / 2, fw, fh, frame);
    canvas_rect(c, cx - fw / 2 + 4, cy - fh / 2 + 4, fw - 8, fh - 8, frame);

    ui_text_centered(c, cy - 54, &ui_font_body, "PALM",
                              color_blend(THEME_BG, THEME_LABEL, a));
    ui_text_centered(c, cy - 32, &ui_font_display, "QURAN",
                              color_blend(THEME_BG, THEME_TITLE, a));

    // Slim gold rule under the wordmark.
    canvas_hline(c, cx - 64, cy + 6, 128, color_blend(THEME_BG, THEME_BAR, a));

    // Basmalah in transliteration (no glyph pack needed at boot).
    ui_text_centered(c, cy + 22, &ui_font_cap,
                              "Bismillah ir-Rahman ir-Rahim",
                              color_blend(THEME_BG, THEME_LABEL, a));

    // A slow breathing dot under the plate while the recitation plays — a quiet
    // "working" cue that never claims a specific progress.
    if (s_clip && hal_audio_is_playing(s_clip)) {
        float ph = (float)((plat_millis() / 12u) % 256u) / 255.0f;   // 0..1 saw
        uint8_t g = (uint8_t)(60 + (ph < 0.5f ? ph : 1.0f - ph) * 2.0f * 160);
        canvas_circle_fill(c, cx, cy + fh / 2 + 22, 3,
                           color_blend(THEME_BG, THEME_ACCENT, g));
    }
}

static const SceneCallbacks CB = {
    .on_enter = on_enter,
    .on_exit = on_leave,
    .on_render = on_render,
    .on_input = on_input,
    .on_tick = on_tick,
};

void scene_splash_register(void) { scene_register(SCENE_SPLASH, &CB); }
