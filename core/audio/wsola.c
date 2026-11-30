// wsola.c — see wsola.h. Compact streaming WSOLA time-stretch.
#include "wsola.h"
#include <math.h>
#include <string.h>

static void build_window(WsolaState *w)
{
    for (int i = 0; i < WS_N; i++)
        w->win[i] = 0.5f - 0.5f * cosf(2.0f * 3.14159265358979f * (float)i / (float)(WS_N - 1));
    w->win_ready = true;
}

void wsola_init(WsolaState *w, int channels)
{
    int ch = w->ch;
    if (channels < 1) channels = 1;
    if (channels > WS_MAXCH) channels = WS_MAXCH;
    // Preserve tempo/window across a re-channel; only wipe buffers.
    float tempo = w->tempo > 0 ? w->tempo : 1.0f;
    bool win = w->win_ready;
    (void)ch;
    memset(w->in, 0, sizeof(int16_t) * WS_INCAP * WS_MAXCH);
    memset(w->ola, 0, sizeof(float) * WS_N * WS_MAXCH);
    w->ch = channels;
    w->tempo = tempo;
    w->in_len = 0;
    w->in_base = 0;
    w->prev_ia = 0;
    w->ana_pos = 0;
    w->started = false;
    if (!win) build_window(w);
}

void wsola_reset(WsolaState *w)
{
    w->in_len = 0;
    w->in_base = 0;
    w->prev_ia = 0;
    w->ana_pos = 0;
    w->started = false;
    memset(w->ola, 0, sizeof(float) * WS_N * w->ch);
}

void wsola_set_rate(WsolaState *w, float rate)
{
    if (rate < 0.25f) rate = 0.25f;
    if (rate > 4.0f) rate = 4.0f;
    w->tempo = rate;
}

bool wsola_is_bypass(const WsolaState *w)
{
    return w->tempo > 0.999f && w->tempo < 1.001f;
}

int wsola_feed(WsolaState *w, const int16_t *in, int frames)
{
    int ch = w->ch;
    // Reclaim the front the producer has already moved past, so the FIFO is a
    // sliding window over the source. Keep 2*SEEK of history: when the hop is
    // smaller than SEEK (slow tempo) the search grid can sit behind prev_ia, so
    // the lowest sample a future search may touch is ~prev_ia - 2*SEEK.
    long keep_from = w->prev_ia - 2 * WS_SEEK - 16;
    if (keep_from > w->in_base) {
        int drop = (int)(keep_from - w->in_base);
        if (drop > w->in_len) drop = w->in_len;
        if (drop > 0) {
            memmove(w->in, w->in + (size_t)drop * ch,
                    (size_t)(w->in_len - drop) * ch * sizeof(int16_t));
            w->in_len -= drop;
            w->in_base += drop;
        }
    }
    int room = WS_INCAP - w->in_len;
    if (frames > room) frames = room;
    if (frames > 0) {
        memcpy(w->in + (size_t)w->in_len * ch, in,
               (size_t)frames * ch * sizeof(int16_t));
        w->in_len += frames;
    }
    return frames;
}

// Pointer to absolute source frame `a` inside the FIFO (caller guarantees range).
static inline const int16_t *at(const WsolaState *w, long a)
{
    return w->in + (size_t)(a - w->in_base) * w->ch;
}

// Is the whole absolute range [a, a+len) currently in the FIFO?
static inline bool have(const WsolaState *w, long a, int len)
{
    return a >= w->in_base && (a + len) <= (w->in_base + w->in_len);
}

// Best-similarity offset in [-SEEK,SEEK] for a candidate grain start `nominal`,
// matching its leading WS_OV frames against `tmpl` (the natural continuation of
// the previous grain). Uses integer cross-AMDF (sum of absolute differences),
// decimated 2x, on channel 0 — no float, no sqrt, so it's cheap enough to run
// ~172x/second inside the real-time audio task (a float normalised
// cross-correlation here overran the task and tripped the watchdog).
static int best_offset(const WsolaState *w, long nominal, const int16_t *tmpl)
{
    int ch = w->ch, best = 0;
    int64_t best_amdf = INT64_MAX;
    for (int d = -WS_SEEK; d <= WS_SEEK; d++) {
        long ia = nominal + d;
        if (!have(w, ia, WS_N)) continue;   // full grain must be in the FIFO
        const int16_t *cand = at(w, ia);
        int64_t amdf = 0;
        for (int i = 0; i < WS_OV; i += WS_DECIM) {
            int diff = (int)cand[(size_t)i * ch] - (int)tmpl[(size_t)i * ch];
            amdf += diff < 0 ? -diff : diff;
        }
        if (amdf < best_amdf) { best_amdf = amdf; best = d; }
    }
    return best;
}

// Overlap-add one windowed grain (source start `ia`) into the accumulator,
// then emit the finalised WS_HS frames into `out`.
static void lay_grain(WsolaState *w, long ia, int16_t *out)
{
    int ch = w->ch;
    const int16_t *g = at(w, ia);
    for (int i = 0; i < WS_N; i++) {
        float win = w->win[i];
        for (int k = 0; k < ch; k++)
            w->ola[(size_t)i * ch + k] += win * (float)g[(size_t)i * ch + k];
    }
    // Emit the head hop (now final), then slide the accumulator left by WS_HS.
    for (int i = 0; i < WS_HS; i++)
        for (int k = 0; k < ch; k++) {
            float v = w->ola[(size_t)i * ch + k];
            v += v < 0 ? -0.5f : 0.5f;   // round, no lrintf libcall
            out[(size_t)i * ch + k] = v > 32767.f ? 32767 : (v < -32768.f ? -32768 : (int16_t)v);
        }
    memmove(w->ola, w->ola + (size_t)WS_HS * ch,
            (size_t)WS_OV * ch * sizeof(float));
    memset(w->ola + (size_t)WS_OV * ch, 0, (size_t)WS_HS * ch * sizeof(float));
}

int wsola_pull(WsolaState *w, int16_t *out, int max_frames)
{
    int ch = w->ch, produced = 0;

    // First grain: anchor at the FIFO front, no similarity search (no history).
    if (!w->started) {
        if (w->in_len < WS_N) return 0;
        lay_grain(w, w->in_base, out);
        w->prev_ia = w->in_base;
        w->ana_pos = (double)w->in_base;
        w->started = true;
        produced += WS_HS;
    }

    while (produced + WS_HS <= max_frames) {
        double ha = (double)WS_HS * (w->tempo > 0 ? w->tempo : 1.0);
        if (ha < 1.0) ha = 1.0;
        // Advance the analysis GRID (not the chosen position) so the similarity
        // offset stays a local correction and can't accumulate into drift.
        w->ana_pos += ha;
        long nominal = (long)lround(w->ana_pos);

        // Need enough input to (a) place the nominal grain, (b) have the full
        // FORWARD search span so alignment isn't starved, and (c) read the
        // previous grain's continuation template. The low end of the search may
        // legitimately fall before the buffer at stream start — best_offset just
        // skips those candidates — so we don't require it here.
        if (!have(w, nominal, WS_N)) { w->ana_pos -= ha; break; }
        if (nominal + WS_SEEK + WS_N > w->in_base + w->in_len) { w->ana_pos -= ha; break; }
        if (!have(w, w->prev_ia + WS_HS, WS_OV)) { w->ana_pos -= ha; break; }

        const int16_t *tmpl = at(w, w->prev_ia + WS_HS);
        int d = best_offset(w, nominal, tmpl);
        long ia = nominal + d;

        lay_grain(w, ia, out + (size_t)produced * ch);
        w->prev_ia = ia;
        produced += WS_HS;
    }
    return produced;
}
