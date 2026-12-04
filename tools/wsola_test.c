// wsola_test.c — validate the pitch-preserving time-stretch on the host.
//
// The device can't be ear-tested from here, so we assert the two properties
// that matter: (1) output DURATION scales by 1/tempo, and (2) PITCH is
// preserved (a pure tone in stays the same tone out — the whole reason we use
// WSOLA instead of a naive resample, which would shift the frequency).
#include "wsola.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define SR 22050

static int fails = 0;
static void check(const char *name, int cond)
{
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", name);
    if (!cond) fails++;
}

// Discontinuity metric: the largest sample-to-sample jump in the output, as a
// multiple of the largest jump a CLEAN sine of this freq/amp would have. A
// well-aligned overlap-add stays ~1; clicks from phase misalignment push it up.
static double click_ratio(const int16_t *x, int n, int ch, double freq, double amp)
{
    double ideal = amp * 2.0 * M_PI * freq / SR;   // max |Δ| of a clean sine
    int maxd = 0;
    for (int i = 1; i < n; i++) {
        int d = x[(size_t)i * ch] - x[(size_t)(i - 1) * ch];
        if (d < 0) d = -d;
        if (d > maxd) maxd = d;
    }
    return maxd / (ideal + 1.0);
}

// Positive-going zero crossings per second -> fundamental frequency estimate.
static double zcr_hz(const int16_t *x, int n, int ch)
{
    int crossings = 0;
    for (int i = 1; i < n; i++) {
        float a = x[(size_t)(i - 1) * ch], b = x[(size_t)i * ch];
        if (a <= 0.f && b > 0.f) crossings++;
    }
    return (double)crossings * SR / (double)n;
}

static int16_t *g_src;
static int16_t *g_out;
#define WS_PULL 1024   // must match the device driver's pull size

// Run a full stretch of a `secs`-long `freq`Hz sine at `tempo`, driving the
// stretcher with the EXACT loop the ESP32 audio task uses (feed one MP3-frame
// worth, then pull in WS_PULL batches until dry). Guards against runaway.
static int run(double freq, double tempo, int secs, int *in_frames_o)
{
    int in_frames = SR * secs;
    for (int i = 0; i < in_frames; i++)
        g_src[i] = (int16_t)lrint(sin(2.0 * M_PI * freq * i / SR) * 12000.0);

    static WsolaState w;   // 40KB — keep off the stack
    wsola_init(&w, 1);
    wsola_set_rate(&w, (float)tempo);

    int fed = 0, got = 0;
    long spins = 0, cap = (long)in_frames * 8;   // generous runaway guard
    const int CHUNK = 1152;               // ~ one MP3 frame
    while (fed < in_frames) {
        int n = in_frames - fed; if (n > CHUNK) n = CHUNK;
        int off = 0;
        while (off < n) {
            int acc = wsola_feed(&w, g_src + fed + off, n - off);
            off += acc;
            int p;
            while ((p = wsola_pull(&w, g_out + got, WS_PULL)) > 0) {
                got += p;
                if (++spins > cap) { fprintf(stderr, "RUNAWAY\n"); *in_frames_o = in_frames; return got; }
            }
            if (acc == 0) break;
        }
        fed += n;
    }
    *in_frames_o = in_frames;
    return got;
}

int main(void)
{
    g_src = malloc(sizeof(int16_t) * SR * 4);
    g_out = malloc(sizeof(int16_t) * SR * 12);

    struct { double tempo; } cases[] = { {0.5}, {0.75}, {1.5}, {2.0} };
    double freq = 100.0;   // ~male recitation fundamental; ~220-sample period,
                           // long enough that the search radius must span it

    for (unsigned t = 0; t < sizeof(cases) / sizeof(cases[0]); t++) {
        double tempo = cases[t].tempo;
        int in_frames = 0;
        int out_frames = run(freq, tempo, 3, &in_frames);

        double want = in_frames / tempo;
        double ratio = out_frames / want;
        double pitch_in = zcr_hz(g_src, in_frames, 1);
        double pitch_out = zcr_hz(g_out, out_frames, 1);
        double pitch_err = fabs(pitch_out - pitch_in) / pitch_in;

        double click = click_ratio(g_out, out_frames, 1, freq, 12000.0);
        char nm[64];
        printf("tempo %.2f: in=%d out=%d (want~%.0f) pitch %.1f->%.1fHz click=%.2fx\n",
               tempo, in_frames, out_frames, want, pitch_in, pitch_out, click);
        snprintf(nm, sizeof nm, "duration scales by 1/tempo @%.2f", tempo);
        check(nm, ratio > 0.9 && ratio < 1.1);
        snprintf(nm, sizeof nm, "pitch preserved (<3%%) @%.2f", tempo);
        check(nm, pitch_err < 0.03);
        snprintf(nm, sizeof nm, "smooth: no click artifacts @%.2f", tempo);
        check(nm, click < 1.6);   // clean overlap-add ~1x; clicks push it up
    }

    // Bypass at 1.0x must be exactly transparent.
    {
        int in_frames = 0;
        int out_frames;
        static WsolaState w; wsola_init(&w, 1); wsola_set_rate(&w, 1.0f);
        check("1.0x reports bypass", wsola_is_bypass(&w));
        // Under bypass the audio path skips WSOLA, but the module must still be
        // well-behaved if driven: produce roughly 1:1.
        wsola_set_rate(&w, 1.0001f);   // just off bypass so pull engages
        in_frames = SR;
        for (int i = 0; i < in_frames; i++) g_src[i] = (int16_t)lrint(sin(2*M_PI*220*i/SR)*12000);
        int fed = 0, got = 0;
        while (fed < in_frames) { int n = in_frames-fed; if(n>1152)n=1152; fed += wsola_feed(&w,g_src+fed,n); got += wsola_pull(&w,g_out+got,SR*3-got);}
        got += wsola_pull(&w,g_out+got,SR*3-got);
        out_frames = got;
        check("~1.0x is ~1:1 length", out_frames > in_frames*0.9 && out_frames < in_frames*1.1);
    }

    printf(fails ? "\nFAILED (%d)\n" : "\nOK\n", fails);
    free(g_src); free(g_out);
    return fails ? 1 : 0;
}
