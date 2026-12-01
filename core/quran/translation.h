// translation.h — per-ayah English translation prose (drives the reader's
// translation view, Settings > "Translation").
//
// Loads a per-surah ".qtr" file (built by tools/build_translation.py). Like the
// glyph packs and the word-gloss (.qwm) packs, the file is kept OPEN and
// streamed: only the header + a small index live in RAM, and one ayah's text is
// read on demand into a single cache slot. Al-Baqarah's translation is ~90 KB —
// too large to hold resident.
//
// A translation is ONE prose string per ayah: no per-word split and no basmala
// prefix (a translation does not repeat the basmala at the head of every surah
// the way the Uthmani glyph text bakes it into ayah 1). So translation_ayah()
// is keyed by plain (surah, ayah) — the mushaf ayah number.
//
// File format (little-endian) — see tools/build_translation.py:
//   header { "QNTR", u16 version, u16 surah, u16 n_ayat, u16 reserved }
//   index[n_ayat] { u16 ayah, u16 reserved, u32 blob_off, u32 blob_len }
//   blob (per ayah) { utf8 bytes, NOT NUL-terminated (len is exact) }
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

struct HalFile;

typedef struct {
    struct HalFile *file;
    uint16_t version, surah, n_ayat;
    uint8_t *index;         // owned: n_ayat * 12 bytes

    int      cache_ayah;    // -1 = empty
    char    *rec;           // owned: one ayah's text, NUL-terminated
    size_t   rec_cap;
} Translation;

// Open quran/trans/<surah>.qtr via the HAL. False if absent/malformed — the
// caller then shows a "no translation on card" notice and degrades gracefully.
bool translation_open(Translation *tr, int surah);
void translation_close(Translation *tr);

// English prose for an ayah. Returns "" if out of range or absent; the pointer
// stays valid until another ayah is fetched (single cache slot).
const char *translation_ayah(Translation *tr, int ayah);
