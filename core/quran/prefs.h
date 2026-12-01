// prefs.h — user preferences (persisted via the HAL state store).
//
// Small, durable settings that shape the reading experience: recitation speed,
// Arabic font size, screen brightness, and whether tajweed rule colors are shown.
// prefs_apply() pushes the live ones (brightness -> panel, rate -> player).
#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    FONT_SMALL = 0, FONT_MEDIUM, FONT_LARGE, FONT_XLARGE, FONT_XXLARGE,
    FONT_SIZE_COUNT
} FontSize;

// Sentinel for tz_std_min: derive the offset from the platform (sim: host TZ
// with DST; device: the QN_TZ build rule) instead of a fixed manual value.
#define TZ_AUTO ((int16_t)0x7FFF)

typedef struct {
    float   rate;        // recitation speed, 0.5 .. 2.0
    uint8_t font_size;   // FontSize
    uint8_t brightness;  // 10 .. 100 (%)
    uint8_t tajweed;     // 0/1 — color the text by tajweed rule
    uint8_t volume;      // 0 .. 100 (%) — software gain
    uint8_t output;      // 0 = headphone, 1 = speaker (amp enable)
    float   lat, lng;    // prayer-time location (degrees, +N/+E)
    // Appended (v3): manual time zone. tz_std_min is the STANDARD-time UTC
    // offset in minutes (or TZ_AUTO to derive from the platform); dst adds an
    // hour. Effective offset = prefs_tz_offset_min(). Kept at the end of the
    // struct so an older saved blob still loads (see prefs_init).
    int16_t tz_std_min;  // standard-time UTC offset, minutes, or TZ_AUTO
    uint8_t dst;         // 0/1 — apply daylight saving (+60 min)
    // Appended (v4): Adhan Clock mode. When on, a docked (plugged-in) + idle
    // device becomes a prayer-time clock that sounds the adhan. Defaults off, so
    // an older blob that lacks this byte reads back 0 = off (see prefs_init).
    uint8_t adhan_clock; // 0/1 — enable Adhan Clock dock mode
    // Appended (v5): English translation view. When on, the reader swaps the
    // Arabic mushaf page for the English translation of the same ayah. Defaults
    // off, so an older blob that lacks this byte reads back 0 = off.
    uint8_t translation; // 0/1 — show the English translation instead of Arabic
} Prefs;

extern Prefs g_prefs;

void prefs_init(void);    // load persisted prefs (or defaults) and apply them
void prefs_save(void);    // persist current prefs
void prefs_apply(void);   // push brightness -> HAL, rate -> shared player

// Effective local UTC offset in minutes for the clock + prayer times: the
// manual tz_std_min (+ DST) if set, else the platform's auto offset.
int prefs_tz_offset_min(void);

// The HAL gain for the current volume preference — a perceptual (cubic)
// curve, not linear: linear amplitude halving is only -6dB, so most of a
// linear slider does nothing audible (and at high gain everything clips to
// the same loudness anyway). 0 = true mute.
float prefs_volume_gain(void);

// The reader glyph pack path for the current font size, e.g. "packs/reader_md.qgp".
const char *prefs_font_pack(int surah);   // per-surah pack, e.g. "packs/reader_lg/78.qgp"
const char *prefs_font_name(void);       // "Small" ... "Huge"
bool prefs_font_is_large(void);          // XL/XXL: reader drops prev/next context
