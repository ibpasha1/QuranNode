// content_esp32.c — device side of the data OTA (see core/quran/content.c and
// hal/hal.h). Downloads SD-card content — glyph/timing/tajweed packs, and
// (Phase 2) reciter audio — from the GitHub release over HTTPS, verifies each
// file (length + crc), and installs it atomically. Touches no flash partition:
// this is a filesystem update, not a firmware one.
//
// Each file is small (a pack is a few KB; a per-ayah MP3 is ~80–300KB), so we
// pull it whole into a PSRAM buffer, verify it, and hand it to
// hal_fs_write_atomic — which keeps the temp-file + chunked-write + atomic
// rename all in one place. A dropped or corrupt download frees the buffer and
// returns false; the live file is never touched, so content_sync just retries.
#include "hal.h"
#include "content.h"
#include "crc32.h"

#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

// Shared Wi-Fi bring-up from ota_esp32.c (same home-network join as firmware OTA).
bool        qn_net_up(int timeout_ms);
void        qn_net_down(void);

static const char *TAG = "CONTENT";

// Same repo the firmware OTA pulls from. Content files + content.manifest are
// published as assets on the "latest" release. GitHub asset names can't contain
// '/', so the SD-relative path is flattened '/'->'_' for the asset name (and
// tools/gen_manifest.py uploads them under those flattened names).
#ifndef OTA_REPO
#define OTA_REPO "OWNER/REPO"
#endif
#define CONTENT_BASE_URL     "https://github.com/" OTA_REPO "/releases/latest/download"
#define CONTENT_MANIFEST_URL CONTENT_BASE_URL "/content.manifest"

// Largest single file we'll buffer (safety cap; real packs/ayat are far smaller).
#define CONTENT_FILE_MAX (4u * 1024 * 1024)

static void asset_name(const char *rel, char *out, size_t cap)
{
    size_t i = 0;
    for (; rel[i] && i < cap - 1; i++) out[i] = (rel[i] == '/') ? '_' : rel[i];
    out[i] = '\0';
}

static uint8_t *psram_alloc(size_t n)
{
    uint8_t *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
    return p ? p : malloc(n);   // fall back to internal heap for small files
}

// --- status / progress reporters (mirror the OTA ones) --------------------
static char s_status[64];
static volatile int s_prog = -1;          // -1 idle, 0..100 running, -2 failed
static volatile bool s_avail = false;
static char s_prefix[CONTENT_PATH_MAX];
static bool s_task_running = false;

const char *hal_content_status(void)   { return s_status[0] ? s_status : NULL; }
int         hal_content_progress(void) { return s_prog; }
bool        hal_content_update_available(void) { return s_avail; }
static void set_status(const char *s)  { snprintf(s_status, sizeof s_status, "%s", s); }

// -------------------------------------------------------------------------
// Fetch the manifest text (small) via a single perform + accumulate callback.
// -------------------------------------------------------------------------
typedef struct { char *buf; int len, cap; } TextBuf;
static esp_err_t text_evt(esp_http_client_event_t *e)
{
    if (e->event_id == HTTP_EVENT_ON_DATA && e->user_data) {
        TextBuf *t = (TextBuf *)e->user_data;
        int n = e->data_len;
        if (n > t->cap - 1 - t->len) n = t->cap - 1 - t->len;
        if (n > 0) { memcpy(t->buf + t->len, e->data, n); t->len += n; t->buf[t->len] = '\0'; }
    }
    return ESP_OK;
}

bool hal_content_fetch_manifest(char *out, int cap)
{
    TextBuf t = { out, 0, cap };
    out[0] = '\0';
    esp_http_client_config_t c = {
        .url = CONTENT_MANIFEST_URL,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
        .event_handler = text_evt,
        .user_data = &t,
        .buffer_size = 4096, .buffer_size_tx = 2048,   // GitHub CDN: big headers
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return false;
    esp_err_t e = esp_http_client_perform(h);          // follows the redirect
    int sc = esp_http_client_get_status_code(h);
    esp_http_client_cleanup(h);
    if (e != ESP_OK || sc != 200 || t.len <= 0) {
        ESP_LOGW(TAG, "manifest fetch failed (err=%s status=%d len=%d)",
                 esp_err_to_name(e), sc, t.len);
        return false;
    }
    return true;
}

// -------------------------------------------------------------------------
// Fetch one content file, verify, install atomically.
//
// Uses esp_http_client_perform() (not open/read) because a GitHub release URL
// 302-redirects to the objects.githubusercontent.com CDN, and only perform()
// follows redirects. The body streams into a pre-sized PSRAM buffer via the
// ON_DATA callback; we verify it whole before anything touches the live file.
// -------------------------------------------------------------------------
typedef struct { uint8_t *buf; size_t cap, len; bool overflow; } BlobBuf;

static esp_err_t blob_evt(esp_http_client_event_t *e)
{
    if (e->event_id == HTTP_EVENT_ON_DATA && e->user_data) {
        BlobBuf *b = (BlobBuf *)e->user_data;
        if (b->len + (size_t)e->data_len > b->cap) { b->overflow = true; return ESP_OK; }
        memcpy(b->buf + b->len, e->data, e->data_len);
        b->len += (size_t)e->data_len;
    }
    return ESP_OK;
}

bool hal_content_fetch(const char *rel, uint32_t expect_crc, uint32_t expect_len)
{
    char asset[CONTENT_PATH_MAX];
    asset_name(rel, asset, sizeof asset);
    char url[256];
    snprintf(url, sizeof url, "%s/%s", CONTENT_BASE_URL, asset);

    // The manifest always gives the length; without it we can't safely pre-size,
    // so cap at the ceiling (covers Phase-2 per-ayah audio comfortably).
    size_t cap = expect_len ? expect_len : CONTENT_FILE_MAX;
    if (cap == 0 || cap > CONTENT_FILE_MAX) return false;
    BlobBuf b = { psram_alloc(cap), cap, 0, false };
    if (!b.buf) { ESP_LOGW(TAG, "no RAM for %s (%u bytes)", rel, (unsigned)cap); return false; }

    esp_http_client_config_t c = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 30000,
        .keep_alive_enable = true,
        .event_handler = blob_evt,
        .user_data = &b,
        .buffer_size = 4096, .buffer_size_tx = 2048,   // GitHub CDN: big headers
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) { free(b.buf); return false; }
    esp_err_t e = esp_http_client_perform(h);          // follows the 302 to the CDN
    int status = esp_http_client_get_status_code(h);
    esp_http_client_cleanup(h);

    bool ok = false;
    if (e == ESP_OK && status == 200 && !b.overflow &&
        (expect_len == 0 || b.len == expect_len) &&
        (expect_crc == 0 || qn_crc32(b.buf, b.len) == expect_crc)) {
        ok = hal_fs_write_atomic(rel, b.buf, b.len);    // verified → atomic install
    } else {
        ESP_LOGW(TAG, "fetch %s failed (err=%s status=%d got=%u want=%u ovf=%d)",
                 rel, esp_err_to_name(e), status, (unsigned)b.len,
                 (unsigned)expect_len, (int)b.overflow);
    }
    free(b.buf);
    if (ok) ESP_LOGI(TAG, "installed %s (%u bytes)", rel, (unsigned)b.len);
    return ok;
}

// -------------------------------------------------------------------------
// Background sync + availability check (off the render thread, like the OTA
// boot check so the UI keeps animating while Wi-Fi comes up).
// -------------------------------------------------------------------------
static void progress_cb(int done, int total)
{
    s_prog = total > 0 ? (done * 100) / total : 100;
}

#define MANIFEST_BUF (64 * 1024)

static void sync_task(void *arg)
{
    (void)arg;
    set_status("Connecting to Wi-Fi...");
    s_prog = 0;
    if (!qn_net_up(15000)) { set_status("Wi-Fi failed"); s_prog = -2; goto done; }

    char *m = malloc(MANIFEST_BUF);
    if (!m) { set_status("Out of memory"); s_prog = -2; qn_net_down(); goto done; }

    set_status("Checking content...");
    if (!hal_content_fetch_manifest(m, MANIFEST_BUF)) {
        set_status("Update check failed"); s_prog = -2; free(m); qn_net_down(); goto done;
    }

    set_status("Downloading content...");
    ContentSyncResult r = content_sync(m, s_prefix[0] ? s_prefix : NULL, progress_cb);
    free(m);
    qn_net_down();

    if (r.failed) { snprintf(s_status, sizeof s_status, "%d updated, %d failed",
                             r.fetched, r.failed); s_prog = -2; }
    else          { snprintf(s_status, sizeof s_status,
                             r.fetched ? "Updated %d file(s)" : "Already up to date",
                             r.fetched); s_prog = 100; s_avail = false; }
    ESP_LOGW(TAG, "sync done: checked=%d uptodate=%d fetched=%d failed=%d",
             r.checked, r.uptodate, r.fetched, r.failed);
done:
    s_task_running = false;
    vTaskDelete(NULL);
}

void hal_content_sync_start(const char *prefix)
{
    if (s_task_running) return;
    s_task_running = true;
    snprintf(s_prefix, sizeof s_prefix, "%s", prefix ? prefix : "");
    xTaskCreate(sync_task, "content_sync", 8192, NULL, 4, NULL);
}

static void check_task(void *arg)
{
    (void)arg;
    if (qn_net_up(6000)) {
        char *m = malloc(MANIFEST_BUF);
        if (m) {
            if (hal_content_fetch_manifest(m, MANIFEST_BUF))
                s_avail = content_update_available(m, NULL);   // data packs only
            free(m);
        }
        qn_net_down();
    }
    vTaskDelete(NULL);
}

void hal_content_check_start(void)
{
    static bool started = false;
    if (started) return;           // one probe per boot
    started = true;
    xTaskCreate(check_task, "content_chk", 8192, NULL, 3, NULL);
}
