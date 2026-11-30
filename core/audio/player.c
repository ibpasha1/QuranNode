#include "player.h"
#include "hal.h"
#include "plat.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "PLAYER";

#define RATE_MIN 0.5f
#define RATE_MAX 2.0f
#define RATE_STEP 0.05f

// The single shared transport instance.
Player g_player;

void player_init(Player *p, const char *reciter)
{
    memset(p, 0, sizeof(*p));
    p->reciter = reciter;
    p->surah = 1;
    p->ayah = 1;
    p->ayah_min = 1;
    p->ayah_max = 1;
    p->active_word = -1;
    p->rate = 1.0f;
    p->autoplay_next = true;
    p->prefetch_ayah = 0;
}

static void open_clip(Player *p)
{
    if (p->clip) { hal_audio_close(p->clip); p->clip = NULL; }
    char path[96];
    snprintf(path, sizeof(path), "audio/%s/%d/%d.mp3", p->reciter, p->surah, p->ayah);
    p->clip = hal_audio_open(path);
    if (!p->clip) QN_LOGE(TAG, "no audio: %s", path);
    hal_audio_set_rate(p->clip, p->rate);
    p->active_word = -1;
    p->played_max_ms = 0;
    p->prefetch_ayah = 0;   // recompute the prefetch target for this new clip
}

// The ayah that will play when the current clip ends — mirrors the transition
// logic in loop_on_ayah_end() / player_update()'s autoplay branch so we can
// warm the next clip's bytes into RAM ahead of time. 0 = nothing to prefetch
// (end of range, or a loop that's about to finish).
static int predicted_next_ayah(const Player *p)
{
    if (p->loop.active) {
        if (p->loop_each_i + 1 < p->loop.each_reps) return p->ayah;   // repeats
        int next = p->ayah + 1;
        if (next > p->loop.end_ayah) {                                // range wrap
            if (p->loop.section_reps == 0 ||
                p->loop_section_i + 1 < p->loop.section_reps)
                return p->loop.start_ayah;
            return 0;                                                 // loop ends
        }
        return next;
    }
    if (p->autoplay_next && p->ayah < p->ayah_max) return p->ayah + 1;
    return 0;
}

void player_load(Player *p, int surah, int ayah)
{
    if (surah != p->surah || !p->timing_ok) {
        if (p->timing_ok) { timing_close(&p->timing); p->timing_ok = false; }
        p->surah = surah;
        p->timing_ok = timing_open(&p->timing, surah);
        // Navigable range: from the timing table if present, else just this ayah.
        p->ayah_min = 1;
        p->ayah_max = p->timing_ok ? p->timing.n_ayat : ayah;
    }
    if (ayah < p->ayah_min) ayah = p->ayah_min;
    if (ayah > p->ayah_max) ayah = p->ayah_max;
    p->ayah = ayah;
    open_clip(p);
}

void player_play(Player *p)
{
    if (!p->clip) return;
    hal_audio_play(p->clip);   // (re)starts from the top, so the mark resets too
    p->played_max_ms = 0;
    p->playing = true;
}

void player_pause(Player *p)
{
    if (p->clip) hal_audio_pause(p->clip);
    p->playing = false;
    p->in_pause = false;   // a held/queued start must not fire after a pause
}

// Start the freshly opened clip on the NEXT player_update, not now. The scene
// renders in between, and the first frame of a new ayah is the expensive one:
// its glyph blobs come off the SD card and the whole screen is repushed. If
// the audio is already running through that, the highlight starts every ayah
// behind the reciter. Holding one update lets the ayah reach the screen first.
static void play_after_frame(Player *p)
{
    p->playing = true;
    p->in_pause = true;
    p->pause_until = plat_millis();
}

void player_toggle(Player *p)
{
    if (p->playing) player_pause(p);
    else player_play(p);
}

static void goto_ayah(Player *p, int ayah, bool keep_playing)
{
    if (ayah < p->ayah_min) ayah = p->ayah_min;
    if (ayah > p->ayah_max) ayah = p->ayah_max;
    if (ayah == p->ayah) return;
    p->ayah = ayah;
    open_clip(p);
    if (keep_playing) play_after_frame(p);
}

void player_next_ayah(Player *p) { player_stop_loop(p); goto_ayah(p, p->ayah + 1, p->playing); }
void player_prev_ayah(Player *p) { player_stop_loop(p); goto_ayah(p, p->ayah - 1, p->playing); }

void player_set_rate(Player *p, float rate)
{
    if (rate < RATE_MIN) rate = RATE_MIN;
    if (rate > RATE_MAX) rate = RATE_MAX;
    p->rate = rate;
    hal_audio_set_rate(p->clip, rate);
}

void player_nudge_rate(Player *p, int dir)
{
    player_set_rate(p, p->rate + dir * RATE_STEP);
}

void player_start_loop(Player *p, const LoopConfig *cfg)
{
    p->loop = *cfg;
    p->loop.active = true;
    p->loop_each_i = 0;
    p->loop_section_i = 0;
    p->in_pause = false;
    player_set_rate(p, cfg->rate);
    player_load(p, p->surah, cfg->start_ayah);
    player_play(p);
    QN_LOGI(TAG, "loop %d:%d-%d each x%d section x%d pause %ums",
            p->surah, cfg->start_ayah, cfg->end_ayah,
            cfg->each_reps, cfg->section_reps, cfg->pause_ms);
}

void player_stop_loop(Player *p)
{
    p->loop.active = false;
    p->in_pause = false;
}

// Queue `ayah` to play next: (re)load its clip, then either pause first or play.
static void queue_ayah(Player *p, int ayah)
{
    p->ayah = ayah;
    open_clip(p);   // loads + rewinds; leaves it paused
    if (p->loop.pause_ms > 0) {
        p->in_pause = true;
        p->pause_until = plat_millis() + p->loop.pause_ms;
    } else {
        play_after_frame(p);
    }
}

// One ayah of the loop just finished — decide what plays next.
static void loop_on_ayah_end(Player *p)
{
    p->loop_each_i++;
    if (p->loop_each_i < p->loop.each_reps) {
        queue_ayah(p, p->ayah);                 // repeat the same ayah
        return;
    }
    p->loop_each_i = 0;
    int next = p->ayah + 1;
    if (next > p->loop.end_ayah) {              // finished a pass over the range
        p->loop_section_i++;
        if (p->loop.section_reps == 0 || p->loop_section_i < p->loop.section_reps) {
            queue_ayah(p, p->loop.start_ayah);  // start the range again
        } else {
            p->loop.active = false;             // loop complete
            p->playing = false;
            p->loop_done_seq++;                 // observable, race-free
        }
    } else {
        queue_ayah(p, next);
    }
}

void player_update(Player *p)
{
    if (!p->clip) return;

    // Inter-clip pause: hold until the deadline, then start the queued clip.
    if (p->in_pause) {
        p->active_word = -1;
        p->hl_prev_ms = 0;   // resume with a fresh frame-interval baseline
        if (plat_millis() >= p->pause_until) {
            p->in_pause = false;
            player_play(p);
        }
        return;
    }

    uint32_t pos = hal_audio_pos_ms(p->clip);
    if (pos > p->played_max_ms) p->played_max_ms = pos;
    if (p->timing_ok) {
        uint32_t now = plat_millis();
        // The word we pick now isn't visible until this frame is rendered and
        // pushed to the panel — tens of ms over SPI on the device, and it grows
        // with how much is drawn as the ayah follow-scrolls. Left uncorrected
        // the highlight lags the reciter by that pipeline delay, and the lag
        // wanders across the ayah with render cost. The frame interval is a
        // self-calibrating proxy for that delay (large on a push-bound device,
        // ~nil in the fast sim loop). Predicting forward by a WHOLE frame made
        // the highlight lead the reciter, so aim for the middle of the interval
        // this word is on screen: half the measured frame.
        uint32_t frame_dt = (p->hl_prev_ms && now > p->hl_prev_ms)
                                ? now - p->hl_prev_ms : 0;
        if (frame_dt > 100) frame_dt = 100;   // guard a stall / post-pause first frame
        frame_dt /= 2;
        p->hl_prev_ms = now;

        // pos_ms also leads the sound actually leaving the speaker by the output
        // buffer depth (SDL device buffer / I2S DMA). Roll back by that latency
        // so the baseline tracks what's HEARD, not what's queued, then roll
        // forward by the display pipeline so the pixels land on the right word.
        uint32_t lat = hal_audio_latency_ms(p->clip);
        int64_t hpos = (int64_t)pos - (int64_t)lat + (int64_t)frame_dt;
        if (hpos < 0) hpos = 0;
        p->active_word = timing_active_word(&p->timing, p->ayah, (uint32_t)hpos);
    }

    // Warm the next clip's bytes into RAM while this one is still playing, so the
    // transition swaps in an already-loaded clip instead of stalling on a multi-MB
    // SD read (the audible gap between ayat, which also starved the reader's glyph
    // reads). Wait until we're a little into the clip so the prefetch doesn't
    // fight this ayah's own load, and ask the HAL only once per clip.
    if (p->playing && !p->in_pause && pos > 700) {
        int na = predicted_next_ayah(p);
        if (na > 0 && na != p->prefetch_ayah) {
            char path[96];
            snprintf(path, sizeof(path), "audio/%s/%d/%d.mp3", p->reciter, p->surah, na);
            hal_audio_prefetch(path);
            p->prefetch_ayah = na;
        }
    }

    // End-of-clip: we intended to play, but it stopped on its own.
    if (p->playing && !hal_audio_is_playing(p->clip)) {
        // Reaching the end after most of the clip actually played means the
        // ayah was heard. Guarded on the high-water mark so a failed open or
        // an instant stop can't mint reading credit for free.
        uint32_t len = hal_audio_len_ms(p->clip);
        if (len && (uint64_t)p->played_max_ms * 4 >= (uint64_t)len * 3) {
            p->done_surah = p->surah;
            p->done_ayah  = p->ayah;
            p->done_seq++;
        }
        if (p->loop.active) {
            loop_on_ayah_end(p);
        } else if (p->autoplay_next && p->ayah < p->ayah_max) {
            goto_ayah(p, p->ayah + 1, true);
        } else {
            p->playing = false;   // reached the end of the range
        }
    }
}

uint32_t player_pos_ms(const Player *p) { return p->clip ? hal_audio_pos_ms(p->clip) : 0; }
uint32_t player_len_ms(const Player *p) { return p->clip ? hal_audio_len_ms(p->clip) : 0; }
