// wsola.h — streaming, pitch-preserving time-stretch (WSOLA).
//
// Changes playback SPEED without changing PITCH — the reciter slowed to 0.75x
// still sounds like the same voice, just slower (the point of a memorization
// device). The desktop sim gets this from SoundTouch; on the ESP32 there is no
// SoundTouch, so this compact fixed-buffer WSOLA runs in the decode->I2S path.
//
// WSOLA = Waveform-Similarity Overlap-Add: cut the source into overlapping
// grains, and when re-spacing them to change duration, slide each grain by a
// small amount to the position of best waveform similarity so the overlap-add
// stays phase-coherent (no buzz/warble).
//
// int16, 1 or 2 interleaved channels. All state is inline (no malloc) so an
// instance can be a static/global on the audio task.
#pragma once

#include <stdint.h>
#include <stdbool.h>

// Grain/overlap and search sizing. Bigger grain + 50% overlap = smoother
// crossfades; the search radius MUST span roughly a vocal pitch period or the
// overlap-add can't phase-align and clicks — audibly worse the more you speed
// up (larger analysis hop -> larger misalignment). Cost is kept flat by
// decimating the (integer) similarity metric, see WS_DECIM.
#define WS_N       768   // grain length (samples/ch); ~17ms @44.1k, ~35ms @22k
#define WS_HS      384   // synthesis hop = N/2 -> 50% overlap (Hann is COLA here)
#define WS_OV      (WS_N - WS_HS)   // overlap = similarity window = 384
#define WS_SEEK    220   // +/- similarity search radius (~5ms @44.1k, ~1 period)
#define WS_DECIM   4     // similarity metric samples every WS_DECIM-th frame
#define WS_MAXCH   2
#define WS_INCAP   6144  // source FIFO capacity (frames)

typedef struct {
    int     ch;                 // 1 or 2
    float   tempo;              // >1 faster/shorter, <1 slower/longer, 1 = bypass

    int16_t in[WS_INCAP * WS_MAXCH];  // source FIFO (interleaved)
    int     in_len;             // frames currently in the FIFO
    long    in_base;            // absolute source-frame index of in[0]

    long    prev_ia;            // absolute src index of the last grain's start
    double  ana_pos;            // analysis GRID position (advances by Hs*tempo);
                                // kept separate from prev_ia so the similarity
                                // offset never accumulates into drift
    bool    started;            // has the first grain been laid down?

    float   ola[WS_N * WS_MAXCH];     // overlap-add accumulator (float)
    float   win[WS_N];                // Hann window (built once)
    bool    win_ready;
} WsolaState;

// Prepare an instance for `channels` (1 or 2). Safe to call again to re-channel.
void wsola_init(WsolaState *w, int channels);

// Drop all buffered audio (call on seek / new clip).
void wsola_reset(WsolaState *w);

// Set the tempo factor (playback rate). Clamped to a sane range.
void wsola_set_rate(WsolaState *w, float rate);

// True when tempo is ~1.0 and the caller should bypass WSOLA entirely (so
// normal-speed playback is bit-identical to no processing at all).
bool wsola_is_bypass(const WsolaState *w);

// Push `frames` source frames (interleaved `ch`). Returns frames accepted;
// fewer than `frames` only if the FIFO is full (caller should pull first).
int wsola_feed(WsolaState *w, const int16_t *in, int frames);

// Produce up to `max_frames` stretched output frames into `out`. Returns the
// number produced (may be 0 if more input is needed).
int wsola_pull(WsolaState *w, int16_t *out, int max_frames);
