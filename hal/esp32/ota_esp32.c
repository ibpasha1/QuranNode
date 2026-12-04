// ota_esp32.c — over-the-air firmware update: join Wi-Fi (STA), serve a tiny
// upload page, and flash the posted .bin into the inactive OTA slot.
//
// Flow: ota_start() brings up Wi-Fi and an HTTP server, then returns immediately
// (the render loop keeps running and can show the IP via ota_ip()). Point a phone
// browser at http://<ip>/, pick a firmware.bin, and it streams straight into the
// staging partition via esp_ota_write; on success it sets the boot slot and
// reboots. If the new image fails to boot/verify, the bootloader rolls back.
//
// Wi-Fi credentials come from -DWIFI_SSID / -DWIFI_PASS (platformio.ini).
#include "ota.h"
#include "hal.h"

#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_crt_bundle.h"
#include "esp_sntp.h"
#include "esp_mac.h"
#include "nvs.h"
#include "lwip/sockets.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

// Implemented in hal_esp32.c — promotes the clock to "synced" once SNTP lands.
void hal_clock_mark_synced(void);

// GitHub repo to pull firmware from (set via -DOTA_REPO="owner/repo").
#ifndef OTA_REPO
#define OTA_REPO "OWNER/REPO"
#endif
#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif
#define OTA_FW_URL  "https://github.com/" OTA_REPO "/releases/latest/download/firmware.bin"
#define OTA_VER_URL "https://github.com/" OTA_REPO "/releases/latest/download/version.txt"

static const char *TAG = "OTA";

#ifndef WIFI_SSID
#define WIFI_SSID "set-WIFI_SSID"
#endif
#ifndef WIFI_PASS
#define WIFI_PASS "set-WIFI_PASS"
#endif

static httpd_handle_t s_server = NULL;
static char s_ip[16] = "";
static bool s_started = false;

static const char *PAGE =
    "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<body style='font-family:system-ui;max-width:460px;margin:2em auto;padding:0 1em'>"
    "<h2>QuranNode firmware update</h2>"
    "<input type=file id=f accept='.bin'>"
    "<button onclick='up()' style='padding:.5em 1em'>Flash</button>"
    "<pre id=o></pre>"
    "<script>async function up(){let f=document.getElementById('f').files[0];"
    "if(!f){o.textContent='pick a .bin first';return;}"
    "o.textContent='uploading '+f.size+' bytes…';"
    "try{let r=await fetch('/update',{method:'POST',body:f});"
    "o.textContent=await r.text();}catch(e){o.textContent='upload failed: '+e;}}"
    "</script></body>";

static esp_err_t root_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t update_post(httpd_req_t *req)
{
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) { httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no OTA partition"); return ESP_FAIL; }
    ESP_LOGW(TAG, "OTA -> %s, %d bytes incoming", part->label, req->content_len);

    esp_ota_handle_t h = 0;
    if (esp_ota_begin(part, OTA_SIZE_UNKNOWN, &h) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "esp_ota_begin failed");
        return ESP_FAIL;
    }

    char buf[1460];
    int remaining = req->content_len, written = 0;
    while (remaining > 0) {
        int want = remaining < (int)sizeof(buf) ? remaining : (int)sizeof(buf);
        int r = httpd_req_recv(req, buf, want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) { esp_ota_abort(h); httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "recv error"); return ESP_FAIL; }
        if (esp_ota_write(h, buf, r) != ESP_OK) { esp_ota_abort(h); httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "flash write failed"); return ESP_FAIL; }
        written += r; remaining -= r;
    }

    if (esp_ota_end(h) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "image invalid (bad/truncated .bin)");
        return ESP_FAIL;
    }
    if (esp_ota_set_boot_partition(part) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "set boot partition failed");
        return ESP_FAIL;
    }

    ESP_LOGW(TAG, "OTA ok: %d bytes -> %s. Rebooting.", written, part->label);
    httpd_resp_sendstr(req, "OK — flashed, rebooting. Reconnect the reader in ~10s.");
    vTaskDelay(pdMS_TO_TICKS(800));
    esp_restart();
    return ESP_OK;
}

// --- Remote recitation scoring (Quran Teacher V2) ---------------------------
// POSTs the take to TEACHER_URL (secrets.ini) and parses the CSV verdicts.
// No TEACHER_URL configured -> permanent 0 (pure-offline device).
static bool wifi_up(int timeout_ms);   // defined below with the OTA machinery
static const char *verdict_names[] = { "GOOD", "UNSURE", "MISMATCH", "MISSING", "UNCLEAR" };

int hal_score_remote(const uint8_t *wav, uint32_t wav_len, int surah, int ayah,
                     RemoteWord *out, int max_words)
{
#ifndef TEACHER_URL
    (void)wav; (void)wav_len; (void)surah; (void)ayah; (void)out; (void)max_words;
    return 0;
#else
    if (!wifi_up(8000)) return 0;

    char url[160];
    snprintf(url, sizeof(url), "%s/score?surah=%d&ayah=%d", TEACHER_URL, surah, ayah);
    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 12000,
    };
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) return 0;
    esp_http_client_set_header(h, "Content-Type", "audio/wav");

    static char resp[2048];
    int n = 0;
    if (esp_http_client_open(h, (int)wav_len) == ESP_OK) {
        if (esp_http_client_write(h, (const char *)wav, (int)wav_len) == (int)wav_len &&
            esp_http_client_fetch_headers(h) >= 0 &&
            esp_http_client_get_status_code(h) == 200) {
            int got = esp_http_client_read_response(h, resp, sizeof(resp) - 1);
            if (got > 0) {
                resp[got] = 0;
                // Parse "word,VERDICT,score,start,end" rows.
                for (char *line = strtok(resp, "\n"); line && n < max_words;
                     line = strtok(NULL, "\n")) {
                    if (line[0] == '#' || line[0] == 'w') continue;   // comment/header
                    int wi; char vs[12]; float sc; unsigned a, b;
                    if (sscanf(line, "%d,%11[^,],%f,%u,%u", &wi, vs, &sc, &a, &b) == 5) {
                        uint8_t v = 4;
                        for (uint8_t k = 0; k < 5; k++)
                            if (!strcmp(vs, verdict_names[k])) { v = k; break; }
                        out[n++] = (RemoteWord){ v, sc, a, b };
                    }
                }
                ESP_LOGI(TAG, "remote score %d:%d -> %d words", surah, ayah, n);
            }
        } else {
            ESP_LOGW(TAG, "remote score failed (status %d)",
                     esp_http_client_get_status_code(h));
        }
    }
    esp_http_client_cleanup(h);
    return n;
#endif
}

// --- In-RAM blob downloads (/takes) ---------------------------------------
// Training takes live in PSRAM and download over Wi-Fi — the SD-card write
// path proved unreliable on some cards (persistent r2=0x2000 on fresh
// clusters), and the takes only need to reach the host once.
#define BLOB_MAX 24
static struct { const void *data; size_t len; char name[40]; } s_blobs[BLOB_MAX];

void hal_serve_blob(int idx, const char *name, const void *data, size_t len)
{
    if (idx < 0 || idx >= BLOB_MAX) return;
    s_blobs[idx].data = data;
    s_blobs[idx].len = data ? len : 0;
    snprintf(s_blobs[idx].name, sizeof(s_blobs[idx].name), "%s",
             (data && name) ? name : "");
}

static esp_err_t takes_get(httpd_req_t *req)
{
    const char *p = strrchr(req->uri, '/');
    if (p && p[1] >= '0' && p[1] <= '9') {          // /takes/<idx>
        int i = atoi(p + 1);
        if (i < 0 || i >= BLOB_MAX || !s_blobs[i].data) {
            httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "no such take");
            return ESP_FAIL;
        }
        char cd[64];
        snprintf(cd, sizeof(cd), "attachment; filename=\"%s\"", s_blobs[i].name);
        httpd_resp_set_type(req, "audio/wav");
        httpd_resp_set_hdr(req, "Content-Disposition", cd);
        return httpd_resp_send(req, s_blobs[i].data, s_blobs[i].len);
    }
    httpd_resp_set_type(req, "text/html");
    httpd_resp_sendstr_chunk(req, "<h2>Training takes</h2><ul>");
    char line[128];
    int n = 0;
    for (int i = 0; i < BLOB_MAX; i++) {
        if (!s_blobs[i].data) continue;
        snprintf(line, sizeof(line),
                 "<li><a href=\"/takes/%d\" download>%s</a> (%u KB)</li>",
                 i, s_blobs[i].name, (unsigned)(s_blobs[i].len / 1024));
        httpd_resp_sendstr_chunk(req, line);
        n++;
    }
    if (!n) httpd_resp_sendstr_chunk(req, "<li>none yet</li>");
    httpd_resp_sendstr_chunk(req,
        "</ul><p>curl -OJ http://this-ip/takes/N &nbsp;(per file)</p>");
    httpd_resp_sendstr_chunk(req, NULL);
    return ESP_OK;
}

// --- Stored Wi-Fi credentials (NVS) --------------------------------------
// Home-network creds captured by the setup portal live in NVS so they survive
// reboots and reflashes. The build-flag WIFI_SSID/PASS remain a dev fallback.
#define WIFI_NVS_NS "wifi"
static QnProvState s_prov = QN_PROV_IDLE;   // provisioning state (see below)
static int s_conn_tries = 0;                // STA join attempts in the CONNECTING phase

static bool creds_load(char *ssid, size_t sl, char *pass, size_t pl)
{
    nvs_handle_t h;
    if (nvs_open(WIFI_NVS_NS, NVS_READONLY, &h) != ESP_OK) return false;
    esp_err_t e1 = nvs_get_str(h, "ssid", ssid, &sl);
    esp_err_t e2 = nvs_get_str(h, "pass", pass, &pl);
    nvs_close(h);
    return e1 == ESP_OK && e2 == ESP_OK && ssid[0];
}
static void creds_save(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    if (nvs_open(WIFI_NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "pass", pass);
    nvs_commit(h);
    nvs_close(h);
    ESP_LOGW(TAG, "Wi-Fi creds saved for \"%s\"", ssid);
}
static bool build_default_creds(void) { return strcmp(WIFI_SSID, "set-WIFI_SSID") != 0; }

bool hal_wifi_have_creds(void)
{
    char s[33], p[65];
    return creds_load(s, sizeof s, p, sizeof p) || build_default_creds();
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        // In the AP-waiting phase there are no creds yet — connecting to nothing
        // hops the radio's channel and destabilises the SoftAP (phones then fail
        // to join). Only drive STA once we actually have a network to join.
        if (s_prov == QN_PROV_AP || s_prov == QN_PROV_FAILED) return;
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_ip[0] = '\0';
        if (s_prov == QN_PROV_AP || s_prov == QN_PROV_FAILED) return;  // keep the portal AP stable
        if (s_prov == QN_PROV_CONNECTING) {
            if (++s_conn_tries >= 5) { s_prov = QN_PROV_FAILED; return; }  // let the user re-enter
            esp_wifi_connect();
            return;
        }
        esp_wifi_connect();   // normal STA: keep reconnecting
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&e->ip_info.ip));
        if (s_prov != QN_PROV_IDLE) s_prov = QN_PROV_CONNECTED;
        ESP_LOGW(TAG, "*** Wi-Fi up (%s). ***", s_ip);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGW(TAG, "portal: a phone JOINED the setup AP");
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED) {
        ESP_LOGW(TAG, "portal: a phone LEFT the setup AP");
    } else if (base == IP_EVENT && id == IP_EVENT_AP_STAIPASSIGNED) {
        ESP_LOGW(TAG, "portal: DHCP gave the phone an IP — open http://192.168.4.1/");
    }
}

// -------------------------------------------------------------------------
// Time sync. The board has no RTC, so every boot starts at 1970 and the whole
// reading tracker (plus prayer times) has no date to work from. Wi-Fi is only
// ever up during the OTA window, so that is where we grab the time.
// -------------------------------------------------------------------------
#define CLOCK_VALID_AFTER 1600000000   // ~2020-09-13; below this the clock is unset

static void time_sync_start(void)
{
    static bool inited = false;
    if (inited) return;
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_setservername(1, "time.google.com");
    // Step, don't slew: jumping from 1970 to now is exactly what we want, and
    // there is no RTC to keep smooth in the first place.
    sntp_set_sync_mode(SNTP_SYNC_MODE_IMMED);
    esp_sntp_init();
    inited = true;
    ESP_LOGI(TAG, "SNTP started");
}

// Block briefly for the first sync, then save it. Called before the radio goes
// down — this boot window is the device's only scheduled chance at the date.
static void time_sync_wait(int timeout_ms)
{
    if (time(NULL) > CLOCK_VALID_AFTER) { hal_clock_persist(); return; }
    for (int i = 0; i < timeout_ms / 100 && time(NULL) <= CLOCK_VALID_AFTER; i++)
        vTaskDelay(pdMS_TO_TICKS(100));
    if (time(NULL) > CLOCK_VALID_AFTER) {
        hal_clock_mark_synced();
        hal_clock_persist();
        time_t t = time(NULL);
        ESP_LOGI(TAG, "clock synced: %s", ctime(&t));
    } else {
        ESP_LOGW(TAG, "SNTP did not land in %dms — clock stays approximate",
                 timeout_ms);
    }
}

// Bring up Wi-Fi STA (once) and wait up to timeout_ms for an IP. Idempotent —
// safe to call from both the boot update-check and the manual update path.
static bool s_wifi_inited = false;

// One-time netif/event/Wi-Fi bring-up shared by every radio path (STA connect,
// the setup portal, the on-device scan). Does NOT pick a mode or start the radio
// — each caller does that for itself.
static void wifi_ensure_inited(void)
{
    if (s_wifi_inited) return;
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&wc);
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL, NULL);
    esp_event_handler_instance_register(IP_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL, NULL);
    s_wifi_inited = true;
}

static bool wifi_up(int timeout_ms)
{
    wifi_ensure_inited();
    // Assert STA mode + current creds on EVERY call, not just the first: Wi-Fi
    // setup may have left the radio in SoftAP mode, and creds may have just been
    // saved to NVS — otherwise a subsequent push/pull never gets an IP.
    wifi_config_t cfg = {0};
    char ssid[33] = {0}, pass[65] = {0};
    if (creds_load(ssid, sizeof ssid, pass, sizeof pass)) {   // portal-saved creds win
        strncpy((char *)cfg.sta.ssid, ssid, sizeof(cfg.sta.ssid) - 1);
        strncpy((char *)cfg.sta.password, pass, sizeof(cfg.sta.password) - 1);
    } else {                                                  // dev fallback (secrets.ini)
        strncpy((char *)cfg.sta.ssid, WIFI_SSID, sizeof(cfg.sta.ssid) - 1);
        strncpy((char *)cfg.sta.password, WIFI_PASS, sizeof(cfg.sta.password) - 1);
    }
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    esp_wifi_start();
    esp_wifi_set_ps(WIFI_PS_NONE);   // radio always-on (modem-sleep drops HTTP under load)
    ESP_LOGW(TAG, "connecting to Wi-Fi…");
    for (int i = 0; i < timeout_ms / 100 && !s_ip[0]; i++) vTaskDelay(pdMS_TO_TICKS(100));
    // Every path that gets an IP also gets a clock — SNTP runs in the
    // background from here and costs nothing if the time is already good.
    if (s_ip[0]) time_sync_start();
    return s_ip[0] != 0;
}

static void wifi_down(void) { esp_wifi_stop(); s_ip[0] = '\0'; }

// Shared with content_esp32.c (data OTA): same Wi-Fi bring-up/tear-down the
// firmware OTA path uses, so content downloads join the home network exactly
// as a firmware pull does. Returns the device IP string (NULL if not up).
bool qn_net_up(int timeout_ms) { return wifi_up(timeout_ms); }
void qn_net_down(void) { wifi_down(); }
const char *qn_net_ip(void) { return s_ip[0] ? s_ip : NULL; }

// -------------------------------------------------------------------------
// Wi-Fi provisioning: a SoftAP + captive portal so a user joins the device's
// own network (via the on-screen QR), picks their home Wi-Fi and types the
// password — no build-time creds. On submit the creds go to NVS and the device
// joins in STA mode; every later boot uses them (see wifi_up / creds_load).
// -------------------------------------------------------------------------
static char s_ap_ssid[24] = "";
static char s_join_ssid[33] = "";
// Setup-AP password (WPA2). Phones increasingly refuse OPEN networks (no join
// attempt at all), so the AP is secured; the password rides in the on-screen QR
// so it's still a single scan-to-join.
static const char AP_PASS[] = "palmquran";
static esp_netif_t *s_ap_netif = NULL;
static httpd_handle_t s_prov_srv = NULL;
static volatile int s_dns_sock = -1;

QnProvState hal_wifi_prov_state(void) { return s_prov; }
const char *hal_wifi_ap_ssid(void)  { return s_ap_ssid[0] ? s_ap_ssid : NULL; }
const char *hal_wifi_ap_pass(void)  { return AP_PASS; }   // NULL/"" would mean open
const char *hal_wifi_sta_ssid(void) { return s_join_ssid[0] ? s_join_ssid : NULL; }

static const char PROV_PAGE[] =
  "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
  "<title>PalmQuran</title><style>body{font-family:sans-serif;margin:22px;max-width:420px}"
  "h2{color:#0a7}select,input,button{font-size:1.1em;width:100%;padding:9px;margin:6px 0;box-sizing:border-box}"
  "button{background:#0a7;color:#fff;border:0;border-radius:6px}</style>"
  "<h2>Connect your Quran reader</h2><form method=POST action=/wifi>"
  "<label>Network</label>"
  "<input name=ssid list=nets placeholder='Type or pick your Wi-Fi' autocomplete=off autocapitalize=off>"
  "<datalist id=nets></datalist>"
  "<label>Password</label><input name=pass type=password autocomplete=off>"
  "<button>Connect</button></form><p id=m></p><script>"
  "fetch('/scan').then(r=>r.json()).then(a=>{let d=document.getElementById('nets');"
  "a.forEach(n=>{let o=document.createElement('option');o.value=n;d.appendChild(o)})});"
  "document.forms[0].onsubmit=async e=>{e.preventDefault();m.textContent='Connecting…';"
  "let r=await fetch('/wifi',{method:'POST',body:new URLSearchParams(new FormData(e.target))});"
  "m.textContent=await r.text();};</script>";

static esp_err_t prov_root(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PROV_PAGE, HTTPD_RESP_USE_STRLEN);
}

// Nearby SSIDs, captured ONCE at provisioning start (while STA is briefly up),
// then served from this cache — so the portal never triggers a live STA scan
// that would hop the SoftAP off its channel and drop the phone.
static char s_scan[16][33];
static int  s_scan_n = 0;

static void prov_do_scan(void)
{
    s_scan_n = 0;
    // Longer per-channel dwell than the default so weak APs (a distant home
    // router at ~-85dBm) still turn up, not just the strong neighbours.
    wifi_scan_config_t sc = {
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        .scan_time.active = { .min = 120, .max = 400 },
    };
    if (esp_wifi_scan_start(&sc, true) != ESP_OK) return;   // blocking
    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    if (n > 30) n = 30;
    wifi_ap_record_t *recs = n ? calloc(n, sizeof(*recs)) : NULL;
    if (recs) esp_wifi_scan_get_ap_records(&n, recs);
    for (int i = 0; recs && i < n && s_scan_n < 16; i++) {
        if (!recs[i].ssid[0]) continue;
        bool dup = false;
        for (int j = 0; j < s_scan_n; j++)
            if (!strcmp(s_scan[j], (char *)recs[i].ssid)) { dup = true; break; }
        if (!dup) snprintf(s_scan[s_scan_n++], 33, "%s", (char *)recs[i].ssid);
    }
    free(recs);
    ESP_LOGW(TAG, "provisioning scan: %d networks", s_scan_n);
}

static esp_err_t prov_scan(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr_chunk(req, "[");
    for (int i = 0; i < s_scan_n; i++) {
        char item[48];
        snprintf(item, sizeof item, "%s\"%s\"", i ? "," : "", s_scan[i]);
        httpd_resp_sendstr_chunk(req, item);
    }
    httpd_resp_sendstr_chunk(req, "]");
    httpd_resp_sendstr_chunk(req, NULL);
    return ESP_OK;
}

static int hexv(char c){ if(c>='0'&&c<='9')return c-'0'; c|=32; return (c>='a'&&c<='f')?c-'a'+10:0; }
static void urldecode(char *s)
{
    char *o = s;
    while (*s) {
        if (*s == '%' && s[1] && s[2]) { *o++ = (char)(hexv(s[1]) * 16 + hexv(s[2])); s += 3; }
        else if (*s == '+') { *o++ = ' '; s++; }
        else *o++ = *s++;
    }
    *o = 0;
}
// Pull one field from an application/x-www-form-urlencoded body.
static void form_get(const char *body, const char *key, char *out, size_t cap)
{
    out[0] = 0;
    size_t kl = strlen(key);
    for (const char *p = body; (p = strstr(p, key)); p += kl) {
        if ((p == body || p[-1] == '&') && p[kl] == '=') {
            p += kl + 1; size_t i = 0;
            while (*p && *p != '&' && i < cap - 1) out[i++] = *p++;
            out[i] = 0; urldecode(out); return;
        }
    }
}

static esp_err_t prov_wifi(httpd_req_t *req)
{
    char body[256];
    int len = req->content_len < (int)sizeof body - 1 ? req->content_len : (int)sizeof body - 1;
    int got = 0;
    while (got < len) { int r = httpd_req_recv(req, body + got, len - got); if (r <= 0) break; got += r; }
    body[got > 0 ? got : 0] = 0;

    char ssid[33] = {0}, pass[65] = {0};
    form_get(body, "ssid", ssid, sizeof ssid);
    form_get(body, "pass", pass, sizeof pass);
    if (!ssid[0]) { httpd_resp_sendstr(req, "Pick a network first."); return ESP_OK; }

    creds_save(ssid, pass);
    strncpy(s_join_ssid, ssid, sizeof s_join_ssid - 1);
    wifi_config_t cfg = {0};
    strncpy((char *)cfg.sta.ssid, ssid, sizeof(cfg.sta.ssid) - 1);
    strncpy((char *)cfg.sta.password, pass, sizeof(cfg.sta.password) - 1);
    esp_wifi_set_mode(WIFI_MODE_APSTA);   // re-enable STA (we dropped it for a stable AP)
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    s_ip[0] = 0;
    s_conn_tries = 0;
    s_prov = QN_PROV_CONNECTING;
    esp_wifi_connect();
    httpd_resp_sendstr(req, "Saved. The reader is connecting now — you can close this page.");
    return ESP_OK;
}

// Captive-portal DNS: answer every A query with the AP IP (192.168.4.1) so a
// phone that joins the setup AP auto-opens the portal.
static void dns_task(void *arg)
{
    (void)arg;
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) { vTaskDelete(NULL); return; }
    struct sockaddr_in sa = { .sin_family = AF_INET, .sin_port = htons(53),
                              .sin_addr.s_addr = htonl(INADDR_ANY) };
    if (bind(s, (struct sockaddr *)&sa, sizeof sa) != 0) { close(s); vTaskDelete(NULL); return; }
    s_dns_sock = s;
    uint8_t buf[300];
    while (s_prov == QN_PROV_AP || s_prov == QN_PROV_CONNECTING || s_prov == QN_PROV_FAILED) {
        struct sockaddr_in from; socklen_t fl = sizeof from;
        int n = recvfrom(s, buf, sizeof buf, 0, (struct sockaddr *)&from, &fl);
        if (n < 12) continue;
        buf[2] |= 0x80; buf[3] = 0x80;              // flags: response, recursion available
        buf[6] = 0; buf[7] = 1;                     // ancount = 1
        buf[8] = buf[9] = buf[10] = buf[11] = 0;    // ns/ar = 0
        if (n + 16 <= (int)sizeof buf) {
            uint8_t *a = buf + n;
            a[0]=0xC0; a[1]=0x0C; a[2]=0; a[3]=1; a[4]=0; a[5]=1;   // name ptr, A, IN
            a[6]=0; a[7]=0; a[8]=0; a[9]=60;                         // TTL 60s
            a[10]=0; a[11]=4; a[12]=192; a[13]=168; a[14]=4; a[15]=1;
            sendto(s, buf, n + 16, 0, (struct sockaddr *)&from, fl);
        }
    }
    close(s); s_dns_sock = -1;
    vTaskDelete(NULL);
}

void hal_wifi_provision_start(void)
{
    if (s_prov != QN_PROV_IDLE) return;
    // Set the state FIRST so on_wifi stops auto-reconnecting the STA — the boot
    // update-check may already have STA hopping channels trying to reach the
    // secrets.ini network, which would drag the SoftAP off its channel and make
    // the phone unable to join.
    s_prov = QN_PROV_AP;
    s_conn_tries = 0;

    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_ap_ssid, sizeof s_ap_ssid, "PalmQuran-%02X%02X", mac[4], mac[5]);
    s_join_ssid[0] = 0;

    if (s_wifi_inited)
        esp_wifi_disconnect();   // halt any in-flight STA attempt so the AP channel is stable
    wifi_ensure_inited();
    if (!s_ap_netif) s_ap_netif = esp_netif_create_default_wifi_ap();

    wifi_config_t ap = {0};
    strncpy((char *)ap.ap.ssid, s_ap_ssid, sizeof(ap.ap.ssid) - 1);
    ap.ap.ssid_len = strlen(s_ap_ssid);
    ap.ap.channel = 1;
    ap.ap.max_connection = 4;
    strncpy((char *)ap.ap.password, AP_PASS, sizeof(ap.ap.password) - 1);
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;   // secured; password is in the QR

    // One-shot scan needs a STA iface. Then a CLEAN AP-only (re)start so the
    // SoftAP owns channel 1 instead of inheriting the STA's last channel (an
    // ESP32 quirk: the AP can end up on the STA's old channel, so a phone that
    // cached the SSID on ch1 never finds it and silently fails to join).
    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_start();
    prov_do_scan();
    esp_wifi_stop();
    esp_wifi_set_mode(WIFI_MODE_AP);
    esp_wifi_set_config(WIFI_IF_AP, &ap);
    esp_wifi_start();
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_max_tx_power(84);          // ~20dBm for the best setup-link margin

    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.stack_size = 8192;
    hc.lru_purge_enable = true;
    hc.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&s_prov_srv, &hc) == ESP_OK) {
        httpd_uri_t root = { .uri = "/",     .method = HTTP_GET,  .handler = prov_root };
        httpd_uri_t scan = { .uri = "/scan", .method = HTTP_GET,  .handler = prov_scan };
        httpd_uri_t wifi = { .uri = "/wifi", .method = HTTP_POST, .handler = prov_wifi };
        httpd_uri_t any  = { .uri = "/*",    .method = HTTP_GET,  .handler = prov_root };
        httpd_register_uri_handler(s_prov_srv, &root);
        httpd_register_uri_handler(s_prov_srv, &scan);
        httpd_register_uri_handler(s_prov_srv, &wifi);
        httpd_register_uri_handler(s_prov_srv, &any);
    }
    xTaskCreate(dns_task, "capdns", 3072, NULL, 5, NULL);
    ESP_LOGW(TAG, "provisioning AP \"%s\" up — join it, portal at http://192.168.4.1/", s_ap_ssid);
}

void hal_wifi_provision_stop(void)
{
    if (s_prov == QN_PROV_IDLE) return;
    QnProvState was = s_prov;
    s_prov = QN_PROV_IDLE;           // lets dns_task exit its loop
    if (s_prov_srv) { httpd_stop(s_prov_srv); s_prov_srv = NULL; }
    if (s_dns_sock >= 0) { close(s_dns_sock); s_dns_sock = -1; }
    // If we connected, keep STA up; otherwise drop back to plain STA mode.
    esp_wifi_set_mode(WIFI_MODE_STA);
    (void)was;
}

// --- On-device entry (D-pad): scan + direct STA join ----------------------
// The scene drops the setup AP (hal_wifi_provision_stop) before calling these,
// so the radio is a plain STA — a live scan here is safe (no SoftAP channel to
// disturb, unlike the portal's one-shot cached scan).
int hal_wifi_scan(QnWifiAP *out, int max)
{
    if (!out || max <= 0) return 0;
    wifi_ensure_inited();
    // Must be in a station mode and started to scan.
    wifi_mode_t m = WIFI_MODE_NULL;
    esp_wifi_get_mode(&m);
    if (m != WIFI_MODE_STA && m != WIFI_MODE_APSTA) esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_start();   // no-op if already running

    // Same generous per-channel dwell as the portal scan so a weak home router
    // (~-85dBm) still shows up, not just the strong neighbours.
    wifi_scan_config_t sc = {
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        .scan_time.active = { .min = 120, .max = 400 },
    };
    if (esp_wifi_scan_start(&sc, true) != ESP_OK) return -1;   // blocking
    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    if (n > 40) n = 40;
    wifi_ap_record_t *recs = n ? calloc(n, sizeof(*recs)) : NULL;
    if (recs) esp_wifi_scan_get_ap_records(&n, recs);

    int cnt = 0;   // records come back strongest-first; keep that order
    for (int i = 0; recs && i < n && cnt < max; i++) {
        if (!recs[i].ssid[0]) continue;
        bool dup = false;
        for (int j = 0; j < cnt; j++)
            if (!strcmp(out[j].ssid, (char *)recs[i].ssid)) { dup = true; break; }
        if (dup) continue;
        snprintf(out[cnt].ssid, sizeof out[cnt].ssid, "%s", (char *)recs[i].ssid);
        out[cnt].rssi   = recs[i].rssi;
        out[cnt].secure = recs[i].authmode != WIFI_AUTH_OPEN;
        cnt++;
    }
    free(recs);
    ESP_LOGW(TAG, "hal_wifi_scan: %d networks", cnt);
    return cnt;
}

void hal_wifi_connect_creds(const char *ssid, const char *pass)
{
    if (!ssid || !ssid[0]) return;
    wifi_ensure_inited();
    if (!pass) pass = "";
    creds_save(ssid, pass);                       // same NVS store as the portal
    strncpy(s_join_ssid, ssid, sizeof s_join_ssid - 1);
    s_join_ssid[sizeof s_join_ssid - 1] = 0;

    wifi_config_t cfg = {0};
    strncpy((char *)cfg.sta.ssid, ssid, sizeof(cfg.sta.ssid) - 1);
    strncpy((char *)cfg.sta.password, pass, sizeof(cfg.sta.password) - 1);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    esp_wifi_start();
    esp_wifi_set_ps(WIFI_PS_NONE);

    s_ip[0] = 0;
    s_conn_tries = 0;
    s_prov = QN_PROV_CONNECTING;   // on_wifi drives the join + flips to CONNECTED
    esp_wifi_connect();
    ESP_LOGW(TAG, "joining \"%s\" (on-device entry)…", ssid);
}

bool ota_start(void)
{
    if (s_started) { ESP_LOGI(TAG, "OTA mode already active (ip=%s)", s_ip[0] ? s_ip : "connecting"); return true; }
    s_started = true;

    wifi_up(15000);   // event-driven; the local upload server also works once up

    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.stack_size = 8192;
    hc.lru_purge_enable = true;
    hc.uri_match_fn = httpd_uri_match_wildcard;   // for /takes/*
    if (httpd_start(&s_server, &hc) == ESP_OK) {
        httpd_uri_t root = { .uri = "/", .method = HTTP_GET, .handler = root_get };
        httpd_uri_t upd  = { .uri = "/update", .method = HTTP_POST, .handler = update_post };
        httpd_uri_t tks  = { .uri = "/takes*", .method = HTTP_GET, .handler = takes_get };
        httpd_register_uri_handler(s_server, &root);
        httpd_register_uri_handler(s_server, &upd);
        httpd_register_uri_handler(s_server, &tks);
    } else {
        ESP_LOGE(TAG, "http server failed to start");
    }
    return true;
}

const char *ota_ip(void) { return s_ip[0] ? s_ip : NULL; }

// --- HAL interface (called from the portable Settings scene) -------------
void hal_ota_start(void) { ota_start(); }

// --- GitHub Releases pull (self-update over HTTPS) -----------------------
static char s_status[64];
const char *hal_ota_status(void) { return s_status[0] ? s_status : NULL; }
static void set_status(const char *s) { snprintf(s_status, sizeof(s_status), "%s", s); }

// Download the latest firmware.bin from GitHub and flash it (blocking). Reboots
// on success; sets a status string and returns on failure.
void hal_ota_apply(void)
{
    set_status("Downloading update...");
    ESP_LOGW(TAG, "pull: %s", OTA_FW_URL);
    esp_http_client_config_t http = {
        .url = OTA_FW_URL,
        .crt_bundle_attach = esp_crt_bundle_attach,   // Mozilla roots (covers GitHub)
        .timeout_ms = 20000,
        .keep_alive_enable = true,
        // GitHub's CDN (objects.githubusercontent.com) sends large response
        // headers; the default 512B buffer overflows ("HTTP_CLIENT: Out of buffer").
        .buffer_size = 4096,
        .buffer_size_tx = 2048,
    };
    esp_https_ota_config_t cfg = { .http_config = &http };
    esp_err_t r = esp_https_ota(&cfg);
    if (r == ESP_OK) {
        set_status("Updated! Rebooting...");
        ESP_LOGW(TAG, "pull OTA ok — rebooting");
        vTaskDelay(pdMS_TO_TICKS(1000));
        esp_restart();
    } else {
        ESP_LOGE(TAG, "pull OTA failed: %s", esp_err_to_name(r));
        set_status("Update failed");
    }
}

static void pull_task(void *arg)
{
    (void)arg;
    for (int i = 0; i < 200 && !s_ip[0]; i++) vTaskDelay(pdMS_TO_TICKS(100));  // await IP
    if (!s_ip[0]) { set_status("Wi-Fi failed"); vTaskDelete(NULL); return; }
    hal_ota_apply();   // reboots on success; sets status on failure
    vTaskDelete(NULL);
}

void hal_ota_pull(void)
{
    set_status("Connecting to Wi-Fi...");
    ota_start();   // Wi-Fi STA + local /update server (fallback for a same-network push)
    xTaskCreate(pull_task, "ota_pull", 8192, NULL, 5, NULL);
}

// --- Boot-time auto-update: fetch the latest version tag and compare ------
typedef struct { char *buf; int len, cap; } TextBuf;
static esp_err_t ver_evt(esp_http_client_event_t *e)
{
    if (e->event_id == HTTP_EVENT_ON_DATA && e->user_data) {
        TextBuf *t = (TextBuf *)e->user_data;
        int n = e->data_len;
        if (n > t->cap - 1 - t->len) n = t->cap - 1 - t->len;
        if (n > 0) { memcpy(t->buf + t->len, e->data, n); t->len += n; t->buf[t->len] = '\0'; }
    }
    return ESP_OK;
}

static bool http_get_text(const char *url, char *out, int cap)
{
    TextBuf t = { out, 0, cap };
    out[0] = '\0';
    esp_http_client_config_t c = {
        .url = url, .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000, .event_handler = ver_evt, .user_data = &t,
        .buffer_size = 4096, .buffer_size_tx = 2048,   // GitHub CDN has big headers
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    esp_err_t e = esp_http_client_perform(h);   // follows the GitHub redirect
    int sc = esp_http_client_get_status_code(h);
    esp_http_client_cleanup(h);
    return e == ESP_OK && sc == 200 && t.len > 0;
}

// Connect Wi-Fi, compare the latest release's version.txt to this build's
// FW_VERSION. Returns true (Wi-Fi left up) if a different version is available;
// otherwise tears Wi-Fi back down and returns false. Called once at boot.
bool hal_ota_boot_check(void)
{
    if (!wifi_up(6000)) { wifi_down(); return false; }   // no Wi-Fi → just boot

    char latest[48];
    if (!http_get_text(OTA_VER_URL, latest, sizeof(latest))) {
        ESP_LOGW(TAG, "version check failed — skipping");
        time_sync_wait(4000);   // still worth the date before the radio goes
        wifi_down();
        return false;
    }
    for (int i = (int)strlen(latest) - 1; i >= 0 &&
         (latest[i] == '\n' || latest[i] == '\r' || latest[i] == ' ' || latest[i] == '\t'); i--)
        latest[i] = '\0';

    ESP_LOGW(TAG, "auto-update: installed=%s latest=%s", FW_VERSION, latest);
    // Grab the date while the radio is still up — this boot window is the only
    // networking the device does in a normal session.
    time_sync_wait(4000);
    if (strcmp(latest, FW_VERSION) == 0) { wifi_down(); return false; }  // up to date
    return true;   // newer/different available — leave Wi-Fi up for hal_ota_apply()
}

// --- Background boot check (non-blocking, splash-friendly) ----------------
// Same probe as hal_ota_boot_check(), but run off the render thread so the
// splash can play the Basmalah while Wi-Fi comes up. Sets s_update_avail on a
// version mismatch, grabs the clock, then drops the radio — we never flash at
// boot now; the user pulls it from Settings once Home badges the availability.
static volatile bool s_update_avail = false;
static bool s_check_started = false;

static void boot_check_task(void *arg)
{
    (void)arg;
    if (wifi_up(6000)) {
        char latest[48];
        if (http_get_text(OTA_VER_URL, latest, sizeof(latest))) {
            for (int i = (int)strlen(latest) - 1; i >= 0 &&
                 (latest[i] == '\n' || latest[i] == '\r' || latest[i] == ' ' || latest[i] == '\t'); i--)
                latest[i] = '\0';
            ESP_LOGW(TAG, "boot check: installed=%s latest=%s", FW_VERSION, latest);
            if (latest[0] && strcmp(latest, FW_VERSION) != 0) s_update_avail = true;
        } else {
            ESP_LOGW(TAG, "boot check: version fetch failed");
        }
        time_sync_wait(4000);   // this boot window is the only scheduled network
        wifi_down();
    } else {
        wifi_down();
    }
    vTaskDelete(NULL);
}

void hal_ota_check_start(void)
{
    if (s_check_started) return;   // one probe per boot
    s_check_started = true;
    xTaskCreate(boot_check_task, "ota_check", 8192, NULL, 4, NULL);
}

bool hal_ota_update_available(void) { return s_update_avail; }

const char *hal_ota_url(void)
{
    static char url[32];
    if (!s_ip[0]) return NULL;              // still connecting
    snprintf(url, sizeof(url), "http://%s/", s_ip);
    return url;
}

void ota_mark_valid(void)
{
    // Cancel the pending rollback once we've booted + initialised successfully.
    const esp_partition_t *run = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "running from %s — OTA image marked valid (rollback cancelled)", run->label);
    }
}
