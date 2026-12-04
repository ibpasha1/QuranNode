#include "display_mgr.h"
#if defined(DISPLAY_ST7796S)
#include "st7796s.h"
#elif defined(DISPLAY_ST7789)
#include "st7789.h"
#else
#include "ili9341.h"
#endif
#include "canvas.h"
#include "pin_config.h"
#include "psram_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "DISPLAY";

#if defined(DISPLAY_ST7796S)
static ST7796S display;
#elif defined(DISPLAY_ST7789)
static ST7789 display;
#else
static ILI9341 display;
#endif

// Double buffer in PSRAM (or single buffer fallback)
static uint8_t *frame_buf_a;
static uint8_t *frame_buf_b;
static uint8_t *back_buffer;
static uint8_t *front_buffer;
static bool s_double_buffered;

esp_err_t display_mgr_init(void)
{
    s_double_buffered = false;

    if (dspmini_has_psram()) {
        frame_buf_a = heap_caps_malloc(CANVAS_BUF_SIZE, MALLOC_CAP_SPIRAM);
        frame_buf_b = heap_caps_malloc(CANVAS_BUF_SIZE, MALLOC_CAP_SPIRAM);

        if (frame_buf_a && frame_buf_b) {
            s_double_buffered = true;
        } else {
            if (frame_buf_a) { free(frame_buf_a); frame_buf_a = NULL; }
            if (frame_buf_b) { free(frame_buf_b); frame_buf_b = NULL; }
        }
    }

    if (!s_double_buffered) {
        // Single-buffer fallback: one buffer from default heap (~150KB)
        frame_buf_a = heap_caps_malloc(CANVAS_BUF_SIZE, MALLOC_CAP_DEFAULT);
        if (!frame_buf_a) {
            ESP_LOGE(TAG, "Failed to allocate display buffer");
            return ESP_ERR_NO_MEM;
        }
        frame_buf_b = NULL;
    }

    memset(frame_buf_a, 0, CANVAS_BUF_SIZE);
    if (s_double_buffered) {
        memset(frame_buf_b, 0, CANVAS_BUF_SIZE);
        back_buffer = frame_buf_a;
        front_buffer = frame_buf_b;
        ESP_LOGI(TAG, "Display: double-buffered (2x %d bytes PSRAM)", CANVAS_BUF_SIZE);
    } else {
        back_buffer = frame_buf_a;
        front_buffer = frame_buf_a;
        ESP_LOGI(TAG, "Display: single-buffered (%d bytes internal)", CANVAS_BUF_SIZE);
    }

#if defined(DISPLAY_ST7796S)
    esp_err_t ret = st7796s_init(&display, DISP_SPI_HOST, DISP_SPI_FREQ_HZ,
                                 PIN_DISP_MOSI, PIN_DISP_CLK, PIN_DISP_CS,
                                 PIN_DISP_DC, PIN_DISP_RST, PIN_DISP_BL);
#elif defined(DISPLAY_ST7789)
    esp_err_t ret = st7789_init(&display, DISP_SPI_HOST, DISP_SPI_FREQ_HZ,
                                 PIN_DISP_MOSI, PIN_DISP_CLK, PIN_DISP_CS,
                                 PIN_DISP_DC, PIN_DISP_RST, PIN_DISP_BL);
#else
    esp_err_t ret = ili9341_init(&display, DISP_SPI_HOST, DISP_SPI_FREQ_HZ,
                                 PIN_DISP_MOSI, PIN_DISP_CLK, PIN_DISP_CS,
                                 PIN_DISP_DC, PIN_DISP_RST, PIN_DISP_BL);
#endif
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Display init failed");
        return ret;
    }

#if defined(DISPLAY_ST7796S)
    ESP_LOGI(TAG, "Display manager initialized (ST7796S 320x240 window on 480x320)");
#elif defined(DISPLAY_ST7789)
    ESP_LOGI(TAG, "Display manager initialized (ST7789 280x240 landscape)");
#else
    ESP_LOGI(TAG, "Display manager initialized (ILI9341 320x240 landscape)");
#endif
    return ESP_OK;
}

#if defined(DISPLAY_ST7796S) && (CANVAS_WIDTH == 320) && (CANVAS_HEIGHT == 480)
// Dirty-band push. A full 320x480 frame is ~61ms of SPI plus two PSRAM copies,
// which pinned the whole UI near 11fps — the reader's word highlight could
// only move every ~90ms, so it visibly trailed the recitation. Most frames
// change a few rows at most (one highlighted word), so diff the new frame
// against the last one sent (front_buffer) and push just the changed rows.
#define ROW_BYTES   (CANVAS_WIDTH * 2)
#define HEAL_ROWS   32
#define MERGE_ROWS  12
static bool s_force_full = true;   // first frame, and after the panel wakes
static int  s_heal_y;

static void push_frame_dirty(const uint8_t *fb)
{
    uint8_t *shadow = front_buffer;
    if (s_force_full) {
        s_force_full = false;
        memcpy(shadow, fb, CANVAS_BUF_SIZE);
        st7796s_send_framebuffer(&display, shadow, CANVAS_BUF_SIZE);
        return;
    }

    // There's no MISO to read the panel back, so a glitched write would
    // otherwise sit on screen until that region next changed. Treat one small
    // rotating band as dirty every frame (~4ms): the whole panel is rewritten
    // about every half second without ever paying for a full push.
    int h0 = s_heal_y, h1 = h0 + HEAL_ROWS - 1;
    if (h1 > CANVAS_HEIGHT - 1) h1 = CANVAS_HEIGHT - 1;
    s_heal_y = (h1 + 1) % CANVAS_HEIGHT;

    // Send each run of changed rows separately. The reader moves a word
    // highlight mid-screen and a position bar at the bottom on the same
    // frame; one first-to-last span would drag every row in between along.
    // Runs closer than MERGE_ROWS are joined — a new address window isn't free.
    int run0 = -1, run1 = -1;
    for (int y = 0; y < CANVAS_HEIGHT; y++) {
        bool dirty = (y >= h0 && y <= h1) ||
                     memcmp(fb + (size_t)y * ROW_BYTES,
                            shadow + (size_t)y * ROW_BYTES, ROW_BYTES) != 0;
        if (!dirty) continue;
        if (run0 >= 0 && y - run1 > MERGE_ROWS) {
            st7796s_send_rows(&display, shadow, run0, run1);
            run0 = -1;
        }
        if (run0 < 0) run0 = y;
        run1 = y;
        memcpy(shadow + (size_t)y * ROW_BYTES, fb + (size_t)y * ROW_BYTES, ROW_BYTES);
    }
    if (run0 >= 0) st7796s_send_rows(&display, shadow, run0, run1);
}
#define DISPLAY_DIRTY_PUSH 1
#endif

void display_mgr_push_frame(const uint8_t *framebuffer)
{
#ifdef DISPLAY_DIRTY_PUSH
    push_frame_dirty(framebuffer);
    return;
#endif
    if (s_double_buffered) {
        memcpy(back_buffer, framebuffer, CANVAS_BUF_SIZE);

        uint8_t *tmp = front_buffer;
        front_buffer = back_buffer;
        back_buffer = tmp;

#if defined(DISPLAY_ST7796S)
        st7796s_send_framebuffer(&display, front_buffer, CANVAS_BUF_SIZE);
#elif defined(DISPLAY_ST7789)
        st7789_send_framebuffer(&display, front_buffer, CANVAS_BUF_SIZE);
#else
        ili9341_send_framebuffer(&display, front_buffer, CANVAS_BUF_SIZE);
#endif
    } else {
        // Single-buffer path: copy directly and send (mild tearing possible)
        memcpy(front_buffer, framebuffer, CANVAS_BUF_SIZE);
#if defined(DISPLAY_ST7796S)
        st7796s_send_framebuffer(&display, front_buffer, CANVAS_BUF_SIZE);
#elif defined(DISPLAY_ST7789)
        st7789_send_framebuffer(&display, front_buffer, CANVAS_BUF_SIZE);
#else
        ili9341_send_framebuffer(&display, front_buffer, CANVAS_BUF_SIZE);
#endif
    }
}

void display_mgr_set_brightness(uint8_t brightness)
{
#if defined(DISPLAY_ST7796S)
    st7796s_set_brightness(&display, brightness);
#elif defined(DISPLAY_ST7789)
    st7789_set_brightness(&display, brightness);
#else
    ili9341_set_brightness(&display, brightness);
#endif
}

void display_mgr_on(void)
{
#if defined(DISPLAY_ST7796S)
#ifdef DISPLAY_DIRTY_PUSH
    s_force_full = true;
#endif
    st7796s_display_on(&display);
#elif defined(DISPLAY_ST7789)
    st7789_display_on(&display);
#else
    ili9341_display_on(&display);
#endif
}

void display_mgr_off(void)
{
#if defined(DISPLAY_ST7796S)
    st7796s_display_off(&display);
#elif defined(DISPLAY_ST7789)
    st7789_display_off(&display);
#else
    ili9341_display_off(&display);
#endif
}
