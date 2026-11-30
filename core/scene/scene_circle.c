// scene_circle.c — classroom sync ("Follow the Sheikh") over ESP-NOW.
//
// One device leads, the rest follow. The leader reads/recites normally; its
// position (surah:ayah + the highlighted word + play state) is broadcast on every
// change and as a ~1s heartbeat. Followers converge on it — the page turns and the
// same word lights up on every screen — and their own controls are locked so the
// circle stays together. Because the leader asserts an idempotent position (not
// deltas), a follower who joins late or misses a packet self-syncs on the next
// beacon (see hal_mesh_*). Reached from Home > Classroom; BACK leaves the circle.
//
// V1 scope: the leader is the one that plays audio aloud; followers show the page
// silently. The circle PIN rides along the protocol and is shown on both roles so
// a room can confirm it's one circle — PIN-entry filtering and follower audio are
// the obvious next steps.
#include "scene.h"
#include "arabic_text.h"
#include "player.h"
#include "prefs.h"
#include "quran_db.h"
#include "timing.h"
#include "theme.h"
#include "font.h"
#include "canvas.h"
#include "hal.h"
#include "plat.h"
#include <stdio.h>
#include <string.h>

#define s_player g_player   // the leader drives the shared transport

typedef enum { ROLE_PICK = 0, ROLE_LEAD, ROLE_FOLLOW } Role;

static Role s_role;
static int  s_pick;          // 0 = Lead, 1 = Follow, on the role screen
static uint16_t s_pin;       // this circle's PIN (leader-chosen / follower-heard)

// Broadcast bookkeeping (leader).
static QnSyncMsg s_last_tx;  // last message we sent, to detect a real change
static uint32_t  s_next_beat;// plat_millis() deadline for the heartbeat

// Follower state: the position we're mirroring + when we last heard the leader.
static int      s_f_surah = 1, s_f_ayah = 1, s_f_word = -1;
static bool     s_f_playing = false;
static uint32_t s_f_last_rx = 0;
static bool     s_f_joined  = false;

// One glyph pack, keyed on the surah on screen (leader's or leader-followed).
static GlyphPack s_pack;
static bool s_pack_ok = false;
static int  s_pack_surah = -1;
static int  s_pack_size = -1, s_pack_tj = -1;

#define BASMALA_WORDS 4
#define HEARTBEAT_MS  900
#define STALE_MS      3000   // no beacon for this long => "waiting for the sheikh"

static void ensure_pack(int surah)
{
    if (s_pack_ok && s_pack_surah == surah &&
        s_pack_size == g_prefs.font_size && s_pack_tj == g_prefs.tajweed)
        return;
    if (s_pack_ok) { glyphpack_close(&s_pack); s_pack_ok = false; }
    s_pack_ok = glyphpack_open(&s_pack, prefs_font_pack(surah));
    s_pack_surah = surah;
    s_pack_size = g_prefs.font_size;
    s_pack_tj = g_prefs.tajweed;
}

static const char *surah_name(int s)
{
    const char *n = qdb_surah_name(s);
    return (n && n[0]) ? n : "Surah";
}

// Map the reciter's timing-space word onto the DRAWN glyph words, so the index we
// broadcast is the one a follower highlights directly. Mirrors scene_reader's
// hl_word (the basmala prefix on ayah 1, the ~12% of ayat whose splits disagree).
static int hl_word(int surah, int ayah, int active_word)
{
    if (active_word < 0) return -1;
    int tw = timing_word_count(&s_player.timing, ayah);
    if (tw <= 0) return -1;
    int w = timing_segment_word(&s_player.timing, ayah, active_word);
    if (w >= 0) {   // the table says which word this segment recites
        int n = qdb_word_count(surah, ayah);
        if (ayah == 1 && surah != 1 && surah != 9) w += BASMALA_WORDS;
        if (n > 0 && w < n) return w;
    }
    if (qdb_words_agree(surah, ayah, tw)) return active_word;
    int dw = qdb_word_count(surah, ayah);
    if (dw <= 0) return -1;
    if (ayah == 1 && surah != 1 && surah != 9 && dw == tw + BASMALA_WORDS)
        return active_word + BASMALA_WORDS;
    int mapped = (int)(((float)active_word + 0.5f) * (float)dw / (float)tw);
    if (mapped < 0) mapped = 0;
    if (mapped >= dw) mapped = dw - 1;
    return mapped;
}

// Draw the current ayah centered in the reading band, with `hlw` washed gold.
static void draw_ayah_band(Canvas *c, int surah, int ayah, int hlw)
{
    ensure_pack(surah);
    int top = 40, bot = CANVAS_HEIGHT - THEME_KEYBAR_H - 24;
    if (!s_pack_ok) {
        ui_text_centered(c, (top + bot) / 2 - 4, &ui_font_body,
                                  "No glyph pack on the SD card", THEME_DIM);
        return;
    }
    AyahGlyphs g;
    if (!glyphpack_get(&s_pack, surah, ayah, &g)) {
        ui_text_centered(c, (top + bot) / 2 - 4, &ui_font_body,
                                  "This ayah isn't on the SD card", THEME_DIM);
        return;
    }
    int x = (CANVAS_WIDTH - g.w) / 2;
    int y = top;
    if (g.h < bot - top) y = top + (bot - top - g.h) / 2;
    if (hlw >= g.n_words) hlw = g.n_words - 1;
    arabic_draw_ayah_clipped(c, x, y, &g, THEME_TEXT, hlw, THEME_PLAYHEAD, top, bot);
}

// ---- Role picker --------------------------------------------------------
static void render_pick(Canvas *c)
{
    theme_header(c, "CLASSROOM", THEME_TITLE, "sync", THEME_LABEL);
    ui_text_centered(c, 44, &ui_font_body, "Read together", THEME_TEXT);
    ui_text_centered(c, 62, &ui_font_cap,
                              "One leads, everyone follows along", THEME_DIM);

    const char *labels[2] = { "Lead the circle", "Follow along" };
    const char *subs[2]   = { "Broadcast your page", "Mirror the sheikh's page" };
    int y0 = 100, rh = 46, gap = 10;
    for (int i = 0; i < 2; i++) {
        int y = y0 + i * (rh + gap);
        bool sel = (s_pick == i);
        if (sel) theme_sel_block(c, 16, y, CANVAS_WIDTH - 32, rh);
        else {
            canvas_rect_fill(c, 16, y, CANVAS_WIDTH - 32, rh, THEME_PANEL);
            canvas_rect(c, 16, y, CANVAS_WIDTH - 32, rh, THEME_GRID);
        }
        color_t fg = sel ? THEME_SEL_TEXT : THEME_TEXT;
        color_t dg = sel ? THEME_SEL_TEXT : THEME_DIM;
        ui_text(c, 30, y + 8, &ui_font_body, labels[i], fg);
        ui_text(c, 30, y + 26, &ui_font_cap, subs[i], dg);
    }

    KeyChip chips[3] = {
        { "^v", "CHOOSE", 4, { INPUT_NAV_UP, INPUT_NAV_DOWN,
                               INPUT_ENC_CW, INPUT_ENC_CCW } },
        { "OK", "START", 2, { INPUT_NAV_SELECT, INPUT_ENC_PUSH } },
        { "BK", "HOME", 2, { INPUT_BTN_BACK, INPUT_BTN_MENU } },
    };
    theme_keybar(c, chips, 3);
}

// ---- Leader -------------------------------------------------------------
// Broadcast the current position when it changes, and at least every heartbeat.
static void leader_broadcast(void)
{
    int hlw = s_player.playing ? hl_word(s_player.surah, s_player.ayah,
                                         s_player.active_word) : -1;
    QnSyncMsg m = {
        .magic = QN_SYNC_MAGIC, .version = QN_SYNC_VERSION,
        .surah = (uint8_t)s_player.surah, .ayah = (uint16_t)s_player.ayah,
        .word = (uint8_t)(hlw < 0 ? 0xFF : hlw),
        .flags = (uint8_t)(s_player.playing ? QN_SYNC_PLAYING : 0),
        .pin = s_pin, .seq = plat_millis(),   // plat_millis == monotonic seq
    };
    uint32_t now = plat_millis();
    bool changed = m.surah != s_last_tx.surah || m.ayah != s_last_tx.ayah ||
                   m.word  != s_last_tx.word  || m.flags != s_last_tx.flags;
    if (changed || now >= s_next_beat) {
        hal_mesh_broadcast(&m);
        s_last_tx = m;
        s_next_beat = now + HEARTBEAT_MS;
    }
}

static void render_lead(Canvas *c)
{
    char ref[28];
    snprintf(ref, sizeof(ref), "LEAD  PIN %04u", s_pin);
    theme_header(c, surah_name(s_player.surah), THEME_TITLE, ref, THEME_ACCENT);

    char sub[24];
    snprintf(sub, sizeof(sub), "%d:%d", s_player.surah, s_player.ayah);
    ui_text_centered(c, 26, &ui_font_cap, sub, THEME_DIM);

    int hlw = s_player.playing ? hl_word(s_player.surah, s_player.ayah,
                                         s_player.active_word) : -1;
    draw_ayah_band(c, s_player.surah, s_player.ayah, hlw);

    KeyChip chips[4] = {
        { "OK", s_player.playing ? "PAUSE" : "PLAY", 3,
          { INPUT_NAV_SELECT, INPUT_ENC_PUSH, INPUT_BTN_PLAY } },
        { "<>", "AYAH", 2, { INPUT_NAV_LEFT, INPUT_NAV_RIGHT } },
        { "^v", "AYAH", 4, { INPUT_NAV_UP, INPUT_NAV_DOWN,
                             INPUT_ENC_CW, INPUT_ENC_CCW } },
        { "BK", "LEAVE", 2, { INPUT_BTN_BACK, INPUT_BTN_MENU } },
    };
    theme_keybar(c, chips, 4);
}

// ---- Follower -----------------------------------------------------------
static void follower_pump(void)
{
    QnSyncMsg m;
    while (hal_mesh_poll(&m)) {
        s_pin = m.pin;
        s_f_surah = m.surah;
        s_f_ayah = m.ayah;
        s_f_word = (m.word == 0xFF) ? -1 : m.word;
        s_f_playing = (m.flags & QN_SYNC_PLAYING) != 0;
        s_f_last_rx = plat_millis();
        s_f_joined = true;
    }
}

static void render_follow(Canvas *c)
{
    bool stale = !s_f_joined || (plat_millis() - s_f_last_rx > STALE_MS);
    char ref[28];
    if (s_f_joined) snprintf(ref, sizeof(ref), "FOLLOW  PIN %04u", s_pin);
    else            snprintf(ref, sizeof(ref), "FOLLOW");
    theme_header(c, s_f_joined ? surah_name(s_f_surah) : "CLASSROOM",
                 THEME_TITLE, ref, stale ? THEME_DIM : THEME_ACTIVE);

    if (!s_f_joined) {
        ui_text_centered(c, CANVAS_HEIGHT / 2 - 12, &ui_font_body,
                                  "Waiting for the sheikh...", THEME_DIM);
        ui_text_centered(c, CANVAS_HEIGHT / 2 + 6, &ui_font_cap,
                                  "Have someone Lead the circle", THEME_DIM);
    } else {
        char sub[24];
        snprintf(sub, sizeof(sub), "%d:%d", s_f_surah, s_f_ayah);
        ui_text_centered(c, 26, &ui_font_cap, sub, THEME_DIM);
        draw_ayah_band(c, s_f_surah, s_f_ayah, s_f_word);
        if (stale)
            ui_text_centered(c, CANVAS_HEIGHT - THEME_KEYBAR_H - 18,
                                      &ui_font_cap, "reconnecting...", THEME_BADGE);
    }

    KeyChip chips[1] = {
        { "BK", "LEAVE", 2, { INPUT_BTN_BACK, INPUT_BTN_MENU } },
    };
    theme_keybar(c, chips, 1);
}

// ---- Scene plumbing -----------------------------------------------------
static void on_enter(void)
{
    hal_mesh_start();
    s_role = ROLE_PICK;
    s_pick = 0;
    s_pin = 0;
    s_f_joined = false;
    s_f_word = -1;
    memset(&s_last_tx, 0, sizeof s_last_tx);
    s_next_beat = 0;
}

static void on_leave(void)
{
    if (s_role == ROLE_LEAD) player_pause(&s_player);
    hal_mesh_stop();
    if (s_pack_ok) { glyphpack_close(&s_pack); s_pack_ok = false; s_pack_surah = -1; }
}

static void on_tick(uint32_t dt_ms)
{
    (void)dt_ms;
    if (s_role == ROLE_LEAD) {
        player_update(&s_player);
        leader_broadcast();
    } else if (s_role == ROLE_FOLLOW) {
        follower_pump();
    }
}

static void on_render(Canvas *c)
{
    theme_clear(c);
    switch (s_role) {
    case ROLE_LEAD:   render_lead(c);   break;
    case ROLE_FOLLOW: render_follow(c); break;
    default:          render_pick(c);   break;
    }
}

static void start_role(void)
{
    hal_audio_click(true);
    if (s_pick == 0) {
        s_role = ROLE_LEAD;
        // A 4-digit PIN for the room to confirm they're one circle. No RNG in
        // core; the boot-time millis is arbitrary enough to distinguish circles.
        s_pin = (uint16_t)(1000 + (plat_millis() % 9000));
        if (!s_player.clip) player_load(&s_player, s_player.surah, s_player.ayah);
        memset(&s_last_tx, 0, sizeof s_last_tx);
        s_next_beat = 0;
    } else {
        s_role = ROLE_FOLLOW;
        s_f_joined = false;
    }
}

static void on_input(InputEvent e)
{
    // Leaving the circle is always available.
    if (e.type == INPUT_BTN_BACK || e.type == INPUT_BTN_MENU) {
        scene_switch(SCENE_HOME);
        return;
    }

    if (s_role == ROLE_PICK) {
        switch (e.type) {
        case INPUT_NAV_UP:
        case INPUT_ENC_CCW:  if (s_pick > 0) { s_pick--; hal_audio_click(false); } break;
        case INPUT_NAV_DOWN:
        case INPUT_ENC_CW:   if (s_pick < 1) { s_pick++; hal_audio_click(false); } break;
        case INPUT_NAV_SELECT:
        case INPUT_ENC_PUSH: start_role(); break;
        default: break;
        }
        return;
    }

    if (s_role == ROLE_LEAD) {
        switch (e.type) {
        case INPUT_NAV_SELECT:
        case INPUT_ENC_PUSH:
        case INPUT_BTN_PLAY:  player_toggle(&s_player); break;
        case INPUT_NAV_RIGHT:
        case INPUT_NAV_DOWN:
        case INPUT_ENC_CW:    player_next_ayah(&s_player); break;
        case INPUT_NAV_LEFT:
        case INPUT_NAV_UP:
        case INPUT_ENC_CCW:   player_prev_ayah(&s_player); break;
        default: break;
        }
        return;
    }
    // ROLE_FOLLOW: input is locked so the circle stays together (BACK handled above).
}

static const SceneCallbacks CB = {
    .on_enter = on_enter,
    .on_exit = on_leave,
    .on_render = on_render,
    .on_input = on_input,
    .on_tick = on_tick,
};

void scene_circle_register(void) { scene_register(SCENE_CIRCLE, &CB); }
