#include "translation.h"
#include "hal.h"
#include "plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "TRANS";

#define QTR_IDX_STRIDE 12   // u16 ayah, u16 reserved, u32 blob_off, u32 blob_len

static inline uint16_t rd_u16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t rd_u32(const uint8_t *p) {
    return (uint32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
}

bool translation_open(Translation *tr, int surah)
{
    memset(tr, 0, sizeof(*tr));
    tr->cache_ayah = -1;

    char rel[48];
    snprintf(rel, sizeof(rel), "quran/trans/%d.qtr", surah);
    tr->file = hal_fs_open(rel);
    if (!tr->file) return false;   // no translation for this surah — caller degrades

    uint8_t hdr[12];
    if (hal_fs_pread(tr->file, hdr, 12, 0) != 12 || memcmp(hdr, "QNTR", 4) != 0) {
        QN_LOGE(TAG, "bad qtr header: %s", rel);
        hal_fs_close(tr->file); tr->file = NULL; return false;
    }
    tr->version = rd_u16(hdr + 4);
    tr->surah   = rd_u16(hdr + 6);
    tr->n_ayat  = rd_u16(hdr + 8);

    size_t idx_bytes = (size_t)tr->n_ayat * QTR_IDX_STRIDE;
    tr->index = malloc(idx_bytes ? idx_bytes : 1);
    if (!tr->index ||
        (size_t)hal_fs_pread(tr->file, tr->index, idx_bytes, 12) != idx_bytes) {
        QN_LOGE(TAG, "qtr index read failed: %s", rel);
        free(tr->index); tr->index = NULL;
        hal_fs_close(tr->file); tr->file = NULL; return false;
    }
    QN_LOGI(TAG, "trans %s: %u ayat (streamed)", rel, (unsigned)tr->n_ayat);
    return true;
}

void translation_close(Translation *tr)
{
    if (tr->file) hal_fs_close(tr->file);
    free(tr->index);
    free(tr->rec);
    memset(tr, 0, sizeof(*tr));
    tr->cache_ayah = -1;
}

static const uint8_t *find_entry(const Translation *tr, int ayah)
{
    for (uint32_t i = 0; i < tr->n_ayat; i++) {
        const uint8_t *e = tr->index + (size_t)i * QTR_IDX_STRIDE;
        if (rd_u16(e) == ayah) return e;
    }
    return NULL;
}

const char *translation_ayah(Translation *tr, int ayah)
{
    if (!tr->file || !tr->index) return "";
    if (tr->cache_ayah == ayah) return tr->rec ? tr->rec : "";

    const uint8_t *e = find_entry(tr, ayah);
    if (!e) return "";
    uint32_t off = rd_u32(e + 4);
    uint32_t len = rd_u32(e + 8);

    // +1 for the terminator the pack omits (blob_len is the exact byte count).
    if (tr->rec_cap < len + 1) {
        char *nb = realloc(tr->rec, len + 1);
        if (!nb) return "";
        tr->rec = nb; tr->rec_cap = len + 1;
    }
    if (len && (size_t)hal_fs_pread(tr->file, tr->rec, len, off) != len) {
        QN_LOGE(TAG, "qtr blob read failed ayah %d", ayah);
        tr->cache_ayah = -1;
        return "";
    }
    tr->rec[len] = 0;
    tr->cache_ayah = ayah;
    return tr->rec;
}
