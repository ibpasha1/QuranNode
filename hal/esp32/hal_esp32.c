// hal_esp32.c — ESP32-S3 implementation of the platform seam (Phase 1).
//
// Binds the portable core to the DSP-Mini hardware: the ST7796S panel (native
// 480x320 — the reused driver's upscale collapses to an identity copy at our
// canvas size), the 5-way navigation switch, and the microSD card (FAT at
// /sdcard) for glyph packs / audio / timings / saved state. Audio is stubbed here
// and implemented in audio_esp32.c at M2-3.
//
// Note: DSP-Mini's input_5way.h/encoder_i2c.h define their OWN InputEvent enum
// that clashes with core/input.h, so input is read fresh here rather than reusing
// those TUs.
#include "hal.h"
#include "canvas.h"
#include "display_mgr.h"
#include "sd_card.h"
#include "ota.h"
#include "pin_config.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>

static const char *TAG = "HAL";

// Implemented in audio_esp32.c (I2S + MP3 decode).
void audio_esp32_init(void);
// Implemented in power_esp32.c (soft-latch power, battery gauge).
void power_esp32_init(void);
void power_esp32_tick(void);
void power_esp32_off(void);

uint32_t plat_millis(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

// -------------------------------------------------------------------------
// Wall clock. There is no RTC on this board, so system time starts at 1970 on
// every boot. Two things fix that: SNTP during the OTA Wi-Fi window (see
// ota_esp32.c), and a last-known epoch persisted to the SD card so an offline
// boot still lands in roughly the right day. Anything before ~Sept 2020 is
// reported as 0 = "unknown" so the UI can say so rather than lie.
// -------------------------------------------------------------------------
#define CLOCK_VALID_AFTER 1600000000   // ~2020-09-13; below this the clock is unset
#define CLOCK_MAGIC       0x314B4C43u  // "CLK1"

typedef struct { uint32_t magic; int64_t epoch; uint32_t check; } ClockBlob;

static QnClockSource s_clock_src = QN_CLOCK_UNKNOWN;

int64_t hal_wall_clock(void)
{
    time_t t = time(NULL);
    return t > CLOCK_VALID_AFTER ? (int64_t)t : 0;
}

QnClockSource hal_clock_source(void) { return s_clock_src; }

void hal_clock_persist(void)
{
    time_t t = time(NULL);
    if (t <= CLOCK_VALID_AFTER) return;          // nothing worth saving yet
    if (s_clock_src == QN_CLOCK_UNKNOWN) s_clock_src = QN_CLOCK_SYNCED;
    ClockBlob b = { CLOCK_MAGIC, (int64_t)t, 0 };
    b.check = (uint32_t)(b.epoch ^ CLOCK_MAGIC);
    hal_state_save("clock", &b, sizeof b);
}

// Restore the last known epoch at boot. Only ever steps the clock FORWARD, so
// a stale save can't drag a fresh SNTP sync backwards. Call after the SD mount.
void hal_clock_restore(void)
{
    ClockBlob b;
    size_t got = 0;
    if (!hal_state_load("clock", &b, sizeof b, &got) || got != sizeof b) return;
    if (b.magic != CLOCK_MAGIC) return;
    if (b.check != (uint32_t)(b.epoch ^ CLOCK_MAGIC)) return;
    if (b.epoch <= CLOCK_VALID_AFTER) return;
    if (time(NULL) >= (time_t)b.epoch) return;   // already at or ahead of it
    struct timeval tv = { .tv_sec = (time_t)b.epoch, .tv_usec = 0 };
    settimeofday(&tv, NULL);
    s_clock_src = QN_CLOCK_RESTORED;
    ESP_LOGI(TAG, "clock restored to %lld (approximate; awaiting SNTP)",
             (long long)b.epoch);
}

// Marks the clock as authoritative — called by ota_esp32.c once SNTP lands.
void hal_clock_mark_synced(void) { s_clock_src = QN_CLOCK_SYNCED; }

// Manually set the clock (offline "set the time by hand" path). Steps the
// system clock, marks it authoritative, and persists it so it survives a reboot.
void hal_clock_set(int64_t epoch)
{
    if (epoch <= CLOCK_VALID_AFTER) return;
    struct timeval tv = { .tv_sec = (time_t)epoch, .tv_usec = 0 };
    settimeofday(&tv, NULL);
    s_clock_src = QN_CLOCK_SYNCED;
    hal_clock_persist();
    ESP_LOGI(TAG, "clock set by hand to %lld", (long long)epoch);
}

// Local offset from a POSIX TZ rule, so DST is handled instead of the old
// hardcoded -240 (which was silently an hour wrong for ~4 months a year).
// Override for another zone with -DQN_TZ="..." in platformio.ini build_flags.
#ifndef QN_TZ
#define QN_TZ "EST5EDT,M3.2.0,M11.1.0"   // US Eastern
#endif

// Offset by differencing local and UTC rather than reading tm_gmtoff, which
// IDF's newlib does not provide. Same method as hal_sim.c, so both HALs agree.
int hal_tz_offset_min(void)
{
    time_t t = time(NULL);
    if (t <= CLOCK_VALID_AFTER) return -300;   // clock unset: assume standard time
    struct tm lt, gt;
    localtime_r(&t, &lt);
    gmtime_r(&t, &gt);
    int d = (lt.tm_hour - gt.tm_hour) * 60 + (lt.tm_min - gt.tm_min);
    // Correct for the pair straddling midnight (yday differs by ±1 or wraps).
    int dd = lt.tm_yday - gt.tm_yday;
    if (dd == 1 || dd < -1) d += 1440;
    else if (dd == -1 || dd > 1) d -= 1440;
    return d;
}

// -------------------------------------------------------------------------
// 5-way navigation switch (active-low GPIOs, internal pull-ups, COM->GND). This
// board has a real DOWN. Center short = SELECT, center long-press = BACK.
// -------------------------------------------------------------------------
typedef struct { int pin; InputEventType ev; } NavKey;

static const NavKey NAV_KEYS[] = {
    { PIN_SW_UP,    INPUT_NAV_UP },
    { PIN_SW_DOWN,  INPUT_NAV_DOWN },
    { PIN_SW_LEFT,  INPUT_NAV_LEFT },
    { PIN_SW_RIGHT, INPUT_NAV_RIGHT },
};
#define NAV_N ((int)(sizeof(NAV_KEYS) / sizeof(NAV_KEYS[0])))
#define LONG_PRESS_MS 500
// Keep holding the centre past BACK and the device switches off.
#define POWER_OFF_MS 2000
// Centre held this long from boot = recovery (see hal_recovery_requested).
#define RECOVERY_HOLD_MS 4000
// Hold-to-scroll: after holding a direction REPEAT_DELAY_MS, auto-repeat starting
// at REPEAT_START_MS and accelerating to REPEAT_MIN_MS (fast-scroll long lists).
#define REPEAT_DELAY_MS 350
#define REPEAT_START_MS 180
#define REPEAT_MIN_MS    40

static bool s_nav_down[NAV_N];       // debounced pressed state
static uint32_t s_nav_t0[NAV_N];     // press time (auto-repeat delay)
static uint32_t s_nav_last[NAV_N];   // last repeat emitted
static int      s_nav_reps[NAV_N];   // repeats this hold (acceleration)
static bool s_center_down;
static uint32_t s_center_t0;
static bool s_center_long_sent;
// On the mainboard the centre button is also the power button, so it is still
// down when we boot. Ignore it until it has been released once, or that power-on
// press would read as BACK and then as power-off.
static bool s_center_armed;

static void input_init(void)
{
    uint64_t mask = 1ULL << PIN_SW_MID;
    for (int i = 0; i < NAV_N; i++)
        if (NAV_KEYS[i].pin >= 0) mask |= 1ULL << NAV_KEYS[i].pin;
    gpio_config_t cfg = {
        .pin_bit_mask = mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
}

// Poll the switch; emit at most one event per call (queued in *out).
static bool poll_nav(InputEvent *out)
{
    // Directional keys: emit on press edge, then auto-repeat while held.
    for (int i = 0; i < NAV_N; i++) {
        if (NAV_KEYS[i].pin < 0) continue;
        bool down = gpio_get_level(NAV_KEYS[i].pin) == 0;
        uint32_t now = plat_millis();
        if (down && !s_nav_down[i]) {                 // press edge
            s_nav_down[i] = true; s_nav_t0[i] = now; s_nav_last[i] = now; s_nav_reps[i] = 0;
            out->type = NAV_KEYS[i].ev; out->encoder_id = ENC_NAV; out->pressed = true;
            return true;
        }
        if (down && s_nav_down[i] && now - s_nav_t0[i] >= REPEAT_DELAY_MS) {   // auto-repeat
            uint32_t iv = REPEAT_START_MS - (uint32_t)s_nav_reps[i] * 12;
            if (iv < REPEAT_MIN_MS) iv = REPEAT_MIN_MS;
            if (now - s_nav_last[i] >= iv) {
                s_nav_last[i] = now; s_nav_reps[i]++;
                out->type = NAV_KEYS[i].ev; out->encoder_id = ENC_NAV; out->pressed = true;
                return true;
            }
        }
        if (!down) s_nav_down[i] = false;
    }

    power_esp32_tick();

    // Center: short press = SELECT (on release), long hold = BACK (while held),
    // keep holding = power off.
    bool cdown = gpio_get_level(PIN_SW_MID) == 0;
    if (!s_center_armed) {
        if (!cdown) s_center_armed = true;
        return false;
    }
    if (cdown && s_center_down && plat_millis() - s_center_t0 >= POWER_OFF_MS)
        power_esp32_off();                            // does not return
    if (cdown && !s_center_down) {
        s_center_down = true; s_center_t0 = plat_millis(); s_center_long_sent = false;
    } else if (cdown && s_center_down && !s_center_long_sent &&
               plat_millis() - s_center_t0 >= LONG_PRESS_MS) {
        s_center_long_sent = true;
        out->type = INPUT_BTN_BACK; out->encoder_id = ENC_NAV; out->pressed = true;
        return true;
    } else if (!cdown && s_center_down) {
        s_center_down = false;
        if (!s_center_long_sent) {
            out->type = INPUT_NAV_SELECT; out->encoder_id = ENC_NAV; out->pressed = true;
            return true;
        }
    }
    return false;
}

// -------------------------------------------------------------------------
// Serial keyboard input — drive the device from `pio device monitor` when the
// physical buttons/encoder aren't wired. Reads the console UART (UART0, the port
// the monitor connects to) and maps keystrokes to the SAME keys as the simulator.
//
//   arrows / WASD : navigate        Enter : select        Space : play/pause
//   , or q : encoder CCW            . or e : encoder CW    r : encoder press
//   Backspace / b : back            Tab : mode(loop)       k : bookmark   m : menu
// -------------------------------------------------------------------------
#define SER_UART UART_NUM_0

static InputEvent s_evq[32];
static int s_evh, s_evt;

static void evq_push(InputEventType t)
{
    int nx = (s_evt + 1) % 32;
    if (nx == s_evh) return;
    s_evq[s_evt].type = t; s_evq[s_evt].encoder_id = ENC_NAV; s_evq[s_evt].pressed = true;
    s_evt = nx;
}

static void serial_init(void)
{
    // Read BOTH serial paths so control works regardless of which USB port the
    // monitor is on: UART0 (the CP2102 "UART" port) and USB-Serial-JTAG (the
    // native "USB" port — what most S3 devkits enumerate for monitoring).
    // Idempotent installs; INVALID_STATE (console already owns it) is fine.
    uart_driver_install(SER_UART, 512, 0, 0, NULL, 0);
    usb_serial_jtag_driver_config_t jc = {
        .tx_buffer_size = 256,
        .rx_buffer_size = 256,
    };
    usb_serial_jtag_driver_install(&jc);
}

static void parse_bytes(const uint8_t *b, int n)
{
    for (int i = 0; i < n; i++) {
        uint8_t c = b[i];
        // Arrow keys: ESC [ A/B/C/D
        if (c == 0x1B && i + 2 < n && b[i + 1] == '[') {
            switch (b[i + 2]) {
            case 'A': evq_push(INPUT_NAV_UP); break;
            case 'B': evq_push(INPUT_NAV_DOWN); break;
            case 'C': evq_push(INPUT_NAV_RIGHT); break;
            case 'D': evq_push(INPUT_NAV_LEFT); break;
            }
            i += 2; continue;
        }
        switch (c) {
        case 'w': case 'W': evq_push(INPUT_NAV_UP); break;
        case 's': case 'S': evq_push(INPUT_NAV_DOWN); break;
        case 'a': case 'A': evq_push(INPUT_NAV_LEFT); break;
        case 'd': case 'D': evq_push(INPUT_NAV_RIGHT); break;
        case '\r': case '\n': evq_push(INPUT_NAV_SELECT); break;
        case ' ': evq_push(INPUT_BTN_PLAY); break;
        case ',': case 'q': case 'Q': evq_push(INPUT_ENC_CCW); break;
        case '.': case 'e': case 'E': evq_push(INPUT_ENC_CW); break;
        case 'r': case 'R': evq_push(INPUT_ENC_PUSH); break;
        case 0x7F: case 0x08: case 'b': case 'B': evq_push(INPUT_BTN_BACK); break;
        case '\t': evq_push(INPUT_BTN_MODE); break;
        case 'k': case 'K': evq_push(INPUT_BTN_BOOKMARK); break;
        case 'm': case 'M': evq_push(INPUT_BTN_MENU); break;
        case 'l': case 'L': evq_push(INPUT_NAV_LEFT); break;   // alias: Library from Home
        case 'u': case 'U': ota_start(); break;                // TEST: enter Wi-Fi OTA update mode
        default: break;
        }
    }
}

static void serial_pump(void)
{
    uint8_t b[48];
    int n = uart_read_bytes(SER_UART, b, sizeof(b), 0);
    if (n > 0) parse_bytes(b, n);
    n = usb_serial_jtag_read_bytes(b, sizeof(b), 0);
    if (n > 0) parse_bytes(b, n);
}

// Recovery trigger: 5-way center held at boot AND kept held for RECOVERY_HOLD_MS.
// A plain "held at boot" is not enough: on the mainboard the centre button is the
// power button, so it is always down when we start. input_init() has already set
// up PIN_SW_MID as input w/ pull-up (active-low), so held == level 0.
bool hal_recovery_requested(void)
{
    for (int ms = 0; ms < RECOVERY_HOLD_MS; ms += 20) {
        if (gpio_get_level(PIN_SW_MID) != 0) return false;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return true;
}

// -------------------------------------------------------------------------
// HAL API
// -------------------------------------------------------------------------
bool qn_hal_init(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    esp_err_t sdret = sd_card_mount();
    if (sdret != ESP_OK) {
        ESP_LOGE(TAG, "SD mount FAILED (%s) — check card inserted, FAT32, wiring "
                      "(SPI3 MOSI2/CLK42/MISO41/CS1)", esp_err_to_name(sdret));
    } else {
        ESP_LOGI(TAG, "SD mounted at /sdcard");
        ESP_LOGI(TAG, "  packs/reader_lg/1.qgp : %s",
                 hal_fs_exists("packs/reader_lg/1.qgp") ? "FOUND" : "MISSING (copy repo sdcard/ to card)");
        ESP_LOGI(TAG, "  packs/reader_lg/78.qgp (Juz Amma) : %s",
                 hal_fs_exists("packs/reader_lg/78.qgp") ? "FOUND" : "MISSING");
        ESP_LOGI(TAG, "  audio/abdulbasit/78/1.mp3 : %s",
                 hal_fs_exists("audio/abdulbasit/78/1.mp3") ? "FOUND" : "MISSING");
    }

    // Local time rules, then the last epoch we saw. Must follow the SD mount:
    // the saved clock lives under /sdcard/state. SNTP will step it forward
    // during the OTA Wi-Fi window if the network is reachable.
    setenv("TZ", QN_TZ, 1);
    tzset();
    hal_clock_restore();

    if (display_mgr_init() != ESP_OK) {
        ESP_LOGE(TAG, "display init failed");
        return false;
    }
    display_mgr_set_brightness(90);
    input_init();
    serial_init();
    power_esp32_init();
    audio_esp32_init();   // I2S + MP3 decode (defined in audio_esp32.c)
    ESP_LOGI(TAG, "Al-Fatihah bundled in flash — reader + audio work without SD");
    ESP_LOGI(TAG, "HAL ready (480x320 ST7796S; input: serial keys + 5-way; SD + I2S)");
    ESP_LOGI(TAG, "Serial controls: arrows/WASD nav, Enter select, Space play, "
                  ",/. encoder, r press, b back, Tab mode, k bookmark, m menu");
    return true;
}

void hal_shutdown(void) { power_esp32_off(); }
bool hal_running(void) { return true; }

void hal_display_push(const uint16_t *fb)
{
    display_mgr_push_frame((const uint8_t *)fb);

    // Piggyback the clock save on the frame loop: this runs on the main task,
    // which is allowed to block on FAT. (Doing it from an esp_timer callback
    // would blow that task's small stack.) Ten minutes is far below the cost
    // of losing the date, and far above anything that would wear the card.
    static uint32_t last_clock_save = 0;
    uint32_t now = plat_millis();
    if (now - last_clock_save > 600000) {
        last_clock_save = now;
        hal_clock_persist();
    }
}

void hal_set_brightness(uint8_t percent)
{
    display_mgr_set_brightness(percent);
}

bool hal_input_poll(InputEvent *out)
{
    // Serial keyboard first (dev control path), then the physical 5-way switch.
    if (s_evh == s_evt) serial_pump();
    if (s_evh != s_evt) {
        *out = s_evq[s_evh];
        s_evh = (s_evh + 1) % 32;
        return true;
    }
    return poll_nav(out);
}

// --- Filesystem (rooted at /sdcard) --------------------------------------
static void sd_path(char *dst, size_t n, const char *rel)
{
    snprintf(dst, n, "/sdcard/%s", rel);
}

// --- Al-Fatihah embedded in flash (generated by tools/gen_embedded.py) --------
#include "embedded_assets.h"

// No-SD safety net: just Al-Fatihah at the default Large size (plain + tajweed)
// plus its recitation. Everything else — all sizes, all surahs — comes from SD.
static const struct { const char *path; const uint8_t *s; const size_t *len; } EMBEDDED[] = {
    { "packs/reader_lg/1.qgp",    qn_pack_lg, &qn_pack_lg_len },
    { "packs/reader_lg_tj/1.qgp", qn_pack_lg_tj, &qn_pack_lg_tj_len },
    { "quran/timings/1.qtm",      qn_qtm1,  &qn_qtm1_len },
    { "quran/trans/1.qtr",        qn_trans1, &qn_trans1_len },
    { "audio/abdulbasit/1/1.mp3", qn_mp3_1, &qn_mp3_1_len },
    { "audio/abdulbasit/1/2.mp3", qn_mp3_2, &qn_mp3_2_len },
    { "audio/abdulbasit/1/3.mp3", qn_mp3_3, &qn_mp3_3_len },
    { "audio/abdulbasit/1/4.mp3", qn_mp3_4, &qn_mp3_4_len },
    { "audio/abdulbasit/1/5.mp3", qn_mp3_5, &qn_mp3_5_len },
    { "audio/abdulbasit/1/6.mp3", qn_mp3_6, &qn_mp3_6_len },
    { "audio/abdulbasit/1/7.mp3", qn_mp3_7, &qn_mp3_7_len },
};

bool hal_fs_slurp(const char *rel, uint8_t **out_buf, size_t *out_len)
{
    // SD card is the primary content store — try it first so the full library
    // (and any updated content) is authoritative.
    char path[300]; sd_path(path, sizeof(path), rel);
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz >= 0) {
            uint8_t *buf = malloc((size_t)sz);
            if (buf) {
                // Accumulate: the SD/FATFS layer returns short counts for big
                // reads, so a single fread of a whole file (a long ayah's audio,
                // a long surah's timing) can come back short even though it's all
                // there. Keep reading until satisfied; only a zero-length read
                // that isn't EOF is a real error.
                size_t total = 0; int stalls = 0;
                while (total < (size_t)sz) {
                    size_t want = (size_t)sz - total;
                    if (want > 16384) want = 16384;   // cap the burst (see pread)
                    size_t got = fread(buf + total, 1, want, f);
                    total += got;
                    if (got > 0) stalls = 0;   // progress resets the stall count
                    if (total == (size_t)sz || feof(f)) break;
                    if (got == 0) {
                        // Big clips (a long ayah's MP3 runs into the MBs) can
                        // stall several times before the read clears; bail only
                        // after many consecutive dead reads, backing off between.
                        if (++stalls > 10) break;
                        ESP_LOGW(TAG, "SD slurp stalled %u/%ld (%s), retry %d",
                                 (unsigned)total, sz, rel, stalls);
                        clearerr(f);
                        vTaskDelay(pdMS_TO_TICKS(2));
                    }
                }
                fclose(f);
                if (total == (size_t)sz) { *out_buf = buf; *out_len = total; return true; }
                free(buf);
                return false;
            }
        }
        fclose(f);
    }

    // Fallback: the small Al-Fatihah safety net bundled in flash, so the device
    // still reads + recites even if the SD card is missing or failed. Copied into
    // a heap buffer so the caller's free() matches the SD path's contract.
    for (size_t i = 0; i < sizeof(EMBEDDED) / sizeof(EMBEDDED[0]); i++) {
        if (strcmp(rel, EMBEDDED[i].path) == 0) {
            size_t len = *EMBEDDED[i].len;
            uint8_t *buf = malloc(len);
            if (!buf) return false;
            memcpy(buf, EMBEDDED[i].s, len);
            *out_buf = buf; *out_len = len;
            return true;
        }
    }
    return false;
}

bool hal_fs_exists(const char *rel)
{
    char path[300]; sd_path(path, sizeof(path), rel);
    struct stat st;
    return stat(path, &st) == 0;
}

// --- Device edition (product tier) ---------------------------------------
// Persisted in the state store (NVS-backed on device). Default when unset is
// STANDARD, overridable at build time with -DQN_EDITION_DEFAULT=1 for a factory
// image. Provisioning / an unlock flips it via hal_device_set_edition().
#ifndef QN_EDITION_DEFAULT
#define QN_EDITION_DEFAULT 0
#endif

QnEdition hal_device_edition(void)
{
    uint8_t e = QN_EDITION_DEFAULT; size_t got = 0;
    if (hal_state_load("edition", &e, sizeof(e), &got) && got == sizeof(e))
        return e == QN_EDITION_ADHAN ? QN_EDITION_ADHAN : QN_EDITION_STANDARD;
    return QN_EDITION_DEFAULT ? QN_EDITION_ADHAN : QN_EDITION_STANDARD;
}

void hal_device_set_edition(QnEdition e)
{
    uint8_t b = (e == QN_EDITION_ADHAN) ? QN_EDITION_ADHAN : QN_EDITION_STANDARD;
    hal_state_save("edition", &b, sizeof(b));
    ESP_LOGI(TAG, "device edition set: %s", b ? "ADHAN" : "STANDARD");
}

// --- Streaming random-access reads (SD file, else embedded flash array) ----
struct HalFile { FILE *fp; const uint8_t *mem; size_t mem_len; };

HalFile *hal_fs_open(const char *rel)
{
    char path[300]; sd_path(path, sizeof(path), rel);
    FILE *fp = fopen(path, "rb");
    HalFile *f = calloc(1, sizeof(*f));
    if (!f) { if (fp) fclose(fp); return NULL; }
    if (fp) { f->fp = fp; return f; }
    for (size_t i = 0; i < sizeof(EMBEDDED) / sizeof(EMBEDDED[0]); i++) {
        if (strcmp(rel, EMBEDDED[i].path) == 0) {
            f->mem = EMBEDDED[i].s; f->mem_len = *EMBEDDED[i].len;
            return f;
        }
    }
    free(f);
    return NULL;
}

int hal_fs_pread(HalFile *f, void *buf, size_t len, size_t offset)
{
    if (!f) return -1;
    if (f->fp) {
        // Read the FULL request even when the SD/FATFS layer hands back a short
        // count — which it does more often for big reads (a longer surah's index
        // or a longer ayah's glyph blob). A single short read used to surface as
        // "this ayah isn't on the SD card" for content that IS present, hence the
        // "longer ones fail more" symptom. Accumulate chunks until satisfied;
        // fread advances the position on a partial read, so we just keep going.
        // A zero-length read is either EOF (return the short count as legitimate)
        // or a transient I/O error (re-seek and retry a couple times).
        if (fseek(f->fp, (long)offset, SEEK_SET) != 0) return -1;
        uint8_t *p = (uint8_t *)buf;
        size_t total = 0;
        int stalls = 0;
        while (total < len) {
            // Cap each fread so a big read can't become one long multi-block SD
            // burst — the same 16KB ceiling the write path (hal_state_save) uses.
            size_t want = len - total;
            if (want > 16384) want = 16384;
            size_t got = fread(p + total, 1, want, f->fp);
            total += got;
            if (got > 0) stalls = 0;                   // progress resets the stall count
            if (total == len || feof(f->fp)) break;    // done, or genuine EOF
            if (got == 0) {                            // I/O error, not EOF
                // A big glyph blob under a struggling SD card can stall several
                // times running before it clears — giving up after a few tries
                // wrongly surfaced content that IS present as "not on the SD
                // card". Back off briefly (lets the FATFS/SD layer settle) and
                // keep retrying; only bail after many CONSECUTIVE dead reads.
                if (++stalls > 10) break;
                ESP_LOGW(TAG, "SD read stalled %u/%u at off=%u, retry %d",
                         (unsigned)total, (unsigned)len, (unsigned)offset, stalls);
                clearerr(f->fp);
                vTaskDelay(pdMS_TO_TICKS(2));
                if (fseek(f->fp, (long)(offset + total), SEEK_SET) != 0) break;
            }
        }
        return (int)total;
    }
    if (offset >= f->mem_len) return 0;
    size_t n = len;
    if (offset + n > f->mem_len) n = f->mem_len - offset;
    memcpy(buf, f->mem + offset, n);
    return (int)n;
}

void hal_fs_close(HalFile *f)
{
    if (!f) return;
    if (f->fp) fclose(f->fp);
    free(f);
}

int hal_fs_list(const char *rel, char names[][64], int max, bool dirs_only)
{
    char path[300]; sd_path(path, sizeof(path), rel);
    DIR *d = opendir(path);
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    while (n < max && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        if (dirs_only) {
            char full[380]; snprintf(full, sizeof(full), "%s/%s", path, e->d_name);
            struct stat st;
            if (stat(full, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        }
        snprintf(names[n++], 64, "%s", e->d_name);
    }
    closedir(d);
    return n;
}

// --- Persistent state (files under /sdcard/state) ------------------------
bool hal_state_save(const char *name, const void *data, size_t len)
{
    mkdir("/sdcard/state", 0755);
    char path[300]; snprintf(path, sizeof(path), "/sdcard/state/%s", name);
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    // Chunked writes: big single fwrites (training WAVs run 100-300KB)
    // become long multi-block SD DMA bursts that some cards abort with a
    // transient status error (field log: r2=0x2000 mid-session). 16KB
    // chunks with a breather keep bursts short; on failure remove the
    // partial file so the caller's retry starts clean.
    const uint8_t *p = data;
    size_t left = len;
    bool ok = true;
    while (left > 0) {
        size_t chunk = left > 16384 ? 16384 : left;
        if (fwrite(p, 1, chunk, f) != chunk) { ok = false; break; }
        p += chunk;
        left -= chunk;
        if (left > 0) vTaskDelay(1);
    }
    fclose(f);
    if (!ok) unlink(path);
    return ok;
}

bool hal_state_load(const char *name, void *buf, size_t cap, size_t *out_len)
{
    char path[300]; snprintf(path, sizeof(path), "/sdcard/state/%s", name);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    size_t n = fread(buf, 1, cap, f);
    fclose(f);
    if (out_len) *out_len = n;
    return true;
}

// Create every missing parent directory of an absolute /sdcard path (mkdir -p of
// the dirname). Best-effort; EEXIST is fine. So a first content update can land
// files under directories that aren't on the card yet.
static void mkparents(char *abs_path)
{
    for (char *p = abs_path + 1; *p; p++) {
        if (*p == '/') { *p = '\0'; mkdir(abs_path, 0755); *p = '/'; }
    }
}

bool hal_fs_write_atomic(const char *rel, const void *data, size_t len)
{
    char path[300]; sd_path(path, sizeof(path), rel);
    mkparents(path);
    char tmp[320]; snprintf(tmp, sizeof(tmp), "%s.part", path);

    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    // Same 16KB chunking + breather as hal_state_save, so a big atomic write
    // can't become one long SD burst (the r2=0x2000 abort).
    const uint8_t *p = data;
    size_t left = len;
    bool ok = true;
    while (left > 0) {
        size_t chunk = left > 16384 ? 16384 : left;
        if (fwrite(p, 1, chunk, f) != chunk) { ok = false; break; }
        p += chunk;
        left -= chunk;
        if (left > 0) vTaskDelay(1);
    }
    fclose(f);
    if (!ok) { unlink(tmp); return false; }

    // FatFs f_rename won't overwrite an existing file, so clear the live file
    // first. The brief window where neither exists is safe: a power cut there
    // just leaves the file absent, and content_sync re-fetches it next pass
    // (the ".part" was fully written before we touched the live file).
    unlink(path);
    if (rename(tmp, path) != 0) { unlink(tmp); return false; }
    return true;
}
