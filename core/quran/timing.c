#include "timing.h"
#include "plat.h"
#include "hal.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "TIMING";

static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t rd32(const uint8_t *p) {
    return (uint32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
}

bool timing_open(TimingTable *t, int surah)
{
    memset(t, 0, sizeof(*t));
    char path[64];
    snprintf(path, sizeof(path), "quran/timings/%d.qtm", surah);
    if (!hal_fs_slurp(path, &t->data, &t->len)) return false;
    if (t->len < 12 || memcmp(t->data, "QNTM", 4) != 0) {
        QN_LOGE(TAG, "bad timing header: %s", path);
        free(t->data); t->data = NULL; return false;
    }
    t->surah = rd16(t->data + 6);
    t->n_ayat = rd16(t->data + 8);
    t->idx = calloc(t->n_ayat, sizeof(*t->idx));

    size_t off = 12;
    for (int i = 0; i < t->n_ayat; i++) {
        if (off + 4 > t->len) { QN_LOGE(TAG, "truncated"); break; }
        uint16_t ayah = rd16(t->data + off);
        uint16_t nw = rd16(t->data + off + 2);
        off += 4;
        t->idx[i].ayah = ayah;
        t->idx[i].n_words = nw;
        t->idx[i].words_off = (uint32_t)off;
        off += (size_t)nw * 8;   // n_words x (u32,u32)
    }
    // Optional trailer: the word each segment recites. Dropped whole if it
    // doesn't cover every ayah, so a truncated file degrades to "unknown".
    if (off + 4 <= t->len && memcmp(t->data + off, "QNWI", 4) == 0) {
        off += 4;
        t->wno_off = calloc(t->n_ayat, sizeof(*t->wno_off));
        for (int i = 0; t->wno_off && i < t->n_ayat; i++) {
            t->wno_off[i] = (uint32_t)off;
            off += t->idx[i].n_words;
        }
        if (off > t->len) { free(t->wno_off); t->wno_off = NULL; }
    }
    QN_LOGI(TAG, "timings surah %d: %d ayat", t->surah, t->n_ayat);
    return true;
}

void timing_close(TimingTable *t)
{
    if (t->idx) free(t->idx);
    if (t->wno_off) free(t->wno_off);
    if (t->data) free(t->data);
    memset(t, 0, sizeof(*t));
}

static int find_ayah(const TimingTable *t, int ayah)
{
    for (int i = 0; i < t->n_ayat; i++)
        if (t->idx[i].ayah == ayah) return i;
    return -1;
}

int timing_word_count(const TimingTable *t, int ayah)
{
    if (!t->data) return 0;
    int i = find_ayah(t, ayah);
    return i < 0 ? 0 : t->idx[i].n_words;
}

bool timing_word(const TimingTable *t, int ayah, int word, WordTiming *out)
{
    if (!t->data) return false;
    int i = find_ayah(t, ayah);
    if (i < 0 || word < 0 || word >= t->idx[i].n_words) return false;
    const uint8_t *p = t->data + t->idx[i].words_off + (size_t)word * 8;
    out->start_ms = rd32(p);
    out->end_ms = rd32(p + 4);
    return true;
}

int timing_active_word(const TimingTable *t, int ayah, uint32_t pos_ms)
{
    if (!t->data) return -1;
    int i = find_ayah(t, ayah);
    if (i < 0 || t->idx[i].n_words == 0) return -1;
    int n = t->idx[i].n_words;
    const uint8_t *base = t->data + t->idx[i].words_off;

    // Before the first word starts.
    if (pos_ms < rd32(base)) return -1;
    // The word in progress is the last one that has STARTED. Matching only
    // inside [start,end) fell through to the final word whenever the playhead
    // sat in the silence between two segments (a 20ms gap after ~6% of words,
    // whole seconds at a mid-ayah breath), flashing the highlight to the end
    // of the ayah and back. Segments can be slightly out of order, so scan
    // them all rather than stopping at the first later start.
    int cur = 0;
    for (int w = 1; w < n; w++)
        if (pos_ms >= rd32(base + (size_t)w * 8)) cur = w;
    return cur;
}

int timing_segment_word(const TimingTable *t, int ayah, int seg)
{
    if (!t->data || !t->wno_off) return -1;
    int i = find_ayah(t, ayah);
    if (i < 0 || seg < 0 || seg >= t->idx[i].n_words) return -1;
    return (int)t->data[t->wno_off[i] + seg] - 1;   // stored 1-based, 0 = unknown
}
