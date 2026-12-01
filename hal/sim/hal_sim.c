// hal_sim.c — desktop (SDL2) implementation of the platform seam.
//
// Puts the 480x320 canvas in a resizable window (2x by default), maps the
// keyboard + mouse wheel onto the device's encoder/keys, and serves files from
// ./sdcard (mirroring the on-device /sdcard layout). Audio playback is stubbed
// here in M0 and filled in at M1a (dr_mp3 + SoundTouch).
#include "hal.h"
#include "canvas.h"
#include "content.h"
#include "crc32.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>

#define SIM_SCALE   2
#define SD_ROOT     "sdcard"

static SDL_Window   *s_win;
static SDL_Renderer *s_ren;
static SDL_Texture  *s_tex;      // ARGB8888, CANVAS_WIDTH x CANVAS_HEIGHT
static uint32_t     *s_argb;     // decode target
static bool          s_running;

// --- Input event queue ---------------------------------------------------
#define EVQ_CAP 64
static InputEvent s_evq[EVQ_CAP];
static int s_ev_head, s_ev_tail;

static void evq_push(InputEventType t)
{
    int next = (s_ev_tail + 1) % EVQ_CAP;
    if (next == s_ev_head) return;   // full: drop
    s_evq[s_ev_tail].type = t;
    s_evq[s_ev_tail].encoder_id = ENC_NAV;
    s_evq[s_ev_tail].pressed = true;
    s_ev_tail = next;
}

static InputEventType map_key(SDL_Keycode k)
{
    switch (k) {
    case SDLK_UP:        return INPUT_NAV_UP;
    case SDLK_DOWN:      return INPUT_NAV_DOWN;
    case SDLK_LEFT:      return INPUT_NAV_LEFT;
    case SDLK_RIGHT:     return INPUT_NAV_RIGHT;
    case SDLK_RETURN:    return INPUT_NAV_SELECT;
    case SDLK_SPACE:     return INPUT_BTN_PLAY;
    case SDLK_COMMA:     return INPUT_ENC_CCW;   // rotary: , = left
    case SDLK_PERIOD:    return INPUT_ENC_CW;    // rotary: . = right
    case SDLK_r:         return INPUT_ENC_PUSH;  // encoder click
    case SDLK_BACKSPACE: return INPUT_BTN_BACK;
    case SDLK_b:         return INPUT_BTN_BACK;
    case SDLK_TAB:       return INPUT_BTN_MODE;
    case SDLK_k:         return INPUT_BTN_BOOKMARK;
    case SDLK_m:         return INPUT_BTN_MENU;
    case SDLK_SLASH:     return INPUT_BTN_HELP;
    default:             return INPUT_NONE;
    }
}

// Drain the SDL event queue into our InputEvent queue.
static void sim_pump(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT:
            s_running = false;
            break;
        case SDL_KEYDOWN: {
            if (e.key.keysym.sym == SDLK_ESCAPE) { s_running = false; break; }
            // long-press variants with shift held (handy for testing)
            InputEventType t = map_key(e.key.keysym.sym);
            if (t == INPUT_NAV_SELECT && (e.key.keysym.mod & KMOD_SHIFT)) t = INPUT_NAV_SELECT_LONG;
            if (t == INPUT_ENC_PUSH  && (e.key.keysym.mod & KMOD_SHIFT)) t = INPUT_ENC_PUSH_LONG;
            if (t != INPUT_NONE) evq_push(t);
            break;
        }
        case SDL_MOUSEWHEEL:
            evq_push(e.wheel.y > 0 ? INPUT_ENC_CW : INPUT_ENC_CCW);
            break;
        case SDL_MOUSEBUTTONDOWN:
            if (e.button.button == SDL_BUTTON_LEFT) evq_push(INPUT_ENC_PUSH);
            break;
        }
    }
}

bool qn_hal_init(void)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    s_win = SDL_CreateWindow("QuranNode (sim)",
                             SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                             CANVAS_WIDTH * SIM_SCALE, CANVAS_HEIGHT * SIM_SCALE,
                             SDL_WINDOW_ALLOW_HIGHDPI);
    if (!s_win) { fprintf(stderr, "CreateWindow: %s\n", SDL_GetError()); return false; }
    s_ren = SDL_CreateRenderer(s_win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!s_ren) s_ren = SDL_CreateRenderer(s_win, -1, 0);
    SDL_RenderSetLogicalSize(s_ren, CANVAS_WIDTH, CANVAS_HEIGHT);
    s_tex = SDL_CreateTexture(s_ren, SDL_PIXELFORMAT_ARGB8888,
                              SDL_TEXTUREACCESS_STREAMING, CANVAS_WIDTH, CANVAS_HEIGHT);
    s_argb = malloc((size_t)CANVAS_WIDTH * CANVAS_HEIGHT * sizeof(uint32_t));
    s_running = true;

    printf("QuranNode simulator\n"
           "  Arrows: navigate    Enter: select    Space: play/pause\n"
           "  , / .  or wheel: rotary encoder    R / click: encoder press\n"
           "  Backspace/B: back   Tab: mode   K: bookmark   M: menu   Esc: quit\n");
    return true;
}

void hal_shutdown(void)
{
    if (s_argb) free(s_argb);
    if (s_tex) SDL_DestroyTexture(s_tex);
    if (s_ren) SDL_DestroyRenderer(s_ren);
    if (s_win) SDL_DestroyWindow(s_win);
    SDL_Quit();
}

bool hal_running(void) { return s_running; }

// Decode DSP-Mini's byte-swapped RGB565 (see the RGB565 macro in canvas.h) into
// ARGB8888 for SDL. The stored 16-bit value packs: bits15-13 g[4:2], bits12-8
// b[7:3], bits7-3 r[7:3], bits2-0 g[7:5].
static uint8_t s_brightness = 100;
void hal_set_brightness(uint8_t percent) { s_brightness = percent > 100 ? 100 : percent; }

void hal_display_push(const uint16_t *fb)
{
    uint32_t bri = s_brightness;
    for (int i = 0; i < CANVAS_WIDTH * CANVAS_HEIGHT; i++) {
        uint16_t v = fb[i];
        uint32_t r5 = (v >> 3) & 0x1F;
        uint32_t b5 = (v >> 8) & 0x1F;
        uint32_t g6 = ((v & 0x7) << 3) | ((v >> 13) & 0x7);
        uint32_t r = (r5 << 3) | (r5 >> 2);
        uint32_t g = (g6 << 2) | (g6 >> 4);
        uint32_t b = (b5 << 3) | (b5 >> 2);
        if (bri < 100) { r = r * bri / 100; g = g * bri / 100; b = b * bri / 100; }
        s_argb[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
    SDL_UpdateTexture(s_tex, NULL, s_argb, CANVAS_WIDTH * sizeof(uint32_t));
    SDL_RenderClear(s_ren);
    SDL_RenderCopy(s_ren, s_tex, NULL, NULL);
    SDL_RenderPresent(s_ren);
}

bool hal_input_poll(InputEvent *out)
{
    if (s_ev_head == s_ev_tail) sim_pump();
    if (s_ev_head == s_ev_tail) return false;
    *out = s_evq[s_ev_head];
    s_ev_head = (s_ev_head + 1) % EVQ_CAP;
    return true;
}

uint32_t plat_millis(void) { return SDL_GetTicks(); }

// --- Wall clock (host time) ------------------------------------------------
// A manual set (hal_clock_set) shifts the reported time by a delta rather than
// touching the host clock — enough to exercise the offline "set the time" UI.
static int64_t s_clk_delta;
int64_t hal_wall_clock(void) { return (int64_t)time(NULL) + s_clk_delta; }
void hal_clock_set(int64_t epoch) { s_clk_delta = epoch - (int64_t)time(NULL); }

// --- Wi-Fi provisioning (sim: no radio; just enough state to preview the UI) --
static QnProvState s_sim_prov = QN_PROV_IDLE;
static char        s_sim_sta[33];      // the network a dpad connect joined
static int         s_sim_connecting;   // polls remaining before we report CONNECTED
bool hal_wifi_have_creds(void) { return true; }   // sim never needs onboarding
void hal_wifi_provision_start(void) { s_sim_prov = QN_PROV_AP; }
void hal_wifi_provision_stop(void)  { s_sim_prov = QN_PROV_IDLE; }
const char *hal_wifi_ap_ssid(void)  { return "PalmQuran-SIM"; }
const char *hal_wifi_ap_pass(void)  { return "palmquran"; }
const char *hal_wifi_sta_ssid(void) { return s_sim_sta[0] ? s_sim_sta : NULL; }

QnProvState hal_wifi_prov_state(void)
{
    // Exercise the "Connecting..." UI for ~half a second, then succeed.
    if (s_sim_connecting > 0 && --s_sim_connecting == 0) s_sim_prov = QN_PROV_CONNECTED;
    return s_sim_prov;
}

// Canned network list so the on-device entry flow is fully clickable in the sim.
int hal_wifi_scan(QnWifiAP *out, int max)
{
    static const QnWifiAP fake[] = {
        { "HomeWiFi",     -42, true  },
        { "Neighbour_5G", -61, true  },
        { "CoffeeShop",   -78, false },
        { "Masjid-Guest", -83, true  },
    };
    int n = (int)(sizeof fake / sizeof fake[0]);
    if (n > max) n = max;
    for (int i = 0; i < n; i++) out[i] = fake[i];
    return n;
}

void hal_wifi_connect_creds(const char *ssid, const char *pass)
{
    (void)pass;
    snprintf(s_sim_sta, sizeof s_sim_sta, "%s", ssid ? ssid : "");
    s_sim_connecting = 30;             // ~0.5s of "Connecting..." at 60fps
    s_sim_prov = QN_PROV_CONNECTING;
}

// Power: the sim has no cell. Report a nearly-full, plugged "desk dock" so the
// Adhan Clock flow (and its battery indicator) is fully previewable.
int  hal_power_battery_mv(void)  { return 4080; }
int  hal_power_battery_pct(void) { return 92; }
bool hal_power_is_plugged(void)  { return true; }

// Device edition: QN_EDITION=standard|adhan overrides for quick testing; else the
// persisted state value; else ADHAN so the full feature set is previewable by
// default in the sim. (On device the default is STANDARD — see hal_esp32.c.)
QnEdition hal_device_edition(void)
{
    const char *env = getenv("QN_EDITION");
    if (env) return (strcasecmp(env, "adhan") == 0) ? QN_EDITION_ADHAN : QN_EDITION_STANDARD;
    uint8_t e = QN_EDITION_ADHAN; size_t got = 0;
    if (hal_state_load("edition", &e, sizeof(e), &got) && got == sizeof(e))
        return e == QN_EDITION_ADHAN ? QN_EDITION_ADHAN : QN_EDITION_STANDARD;
    return QN_EDITION_ADHAN;
}

void hal_device_set_edition(QnEdition e)
{
    uint8_t b = (e == QN_EDITION_ADHAN) ? QN_EDITION_ADHAN : QN_EDITION_STANDARD;
    hal_state_save("edition", &b, sizeof(b));
}

// The host always has a real clock, and nothing needs carrying across runs.
QnClockSource hal_clock_source(void) { return QN_CLOCK_SYNCED; }
void hal_clock_persist(void) {}

int hal_tz_offset_min(void)
{
    time_t t = time(NULL);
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

// --- Filesystem (rooted at ./sdcard) -------------------------------------
static void sd_path(char *dst, size_t n, const char *rel)
{
    snprintf(dst, n, "%s/%s", SD_ROOT, rel);
}

bool hal_fs_slurp(const char *rel, uint8_t **out_buf, size_t *out_len)
{
    char path[512]; sd_path(path, sizeof(path), rel);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return false; }
    uint8_t *buf = malloc((size_t)sz);
    if (!buf) { fclose(f); return false; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) { free(buf); return false; }
    *out_buf = buf; *out_len = got;
    return true;
}

bool hal_fs_exists(const char *rel)
{
    char path[512]; sd_path(path, sizeof(path), rel);
    struct stat st;
    return stat(path, &st) == 0;
}

// Streaming random-access reads (sim: plain files under ./sdcard).
struct HalFile { FILE *fp; };
HalFile *hal_fs_open(const char *rel)
{
    char path[512]; sd_path(path, sizeof(path), rel);
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    HalFile *f = calloc(1, sizeof(*f));
    if (!f) { fclose(fp); return NULL; }
    f->fp = fp;
    return f;
}
int hal_fs_pread(HalFile *f, void *buf, size_t len, size_t offset)
{
    if (!f || fseek(f->fp, (long)offset, SEEK_SET) != 0) return -1;
    return (int)fread(buf, 1, len, f->fp);
}
void hal_fs_close(HalFile *f) { if (f) { fclose(f->fp); free(f); } }

int hal_fs_list(const char *rel, char names[][64], int max, bool dirs_only)
{
    char path[512]; sd_path(path, sizeof(path), rel);
    DIR *d = opendir(path);
    if (!d) return 0;
    int n = 0;
    struct dirent *ent;
    while (n < max && (ent = readdir(d))) {
        if (ent->d_name[0] == '.') continue;
        if (dirs_only) {
            char full[600]; snprintf(full, sizeof(full), "%s/%s", path, ent->d_name);
            struct stat st;
            if (stat(full, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        }
        snprintf(names[n], 64, "%s", ent->d_name);
        n++;
    }
    closedir(d);
    return n;
}

// Create every missing parent directory of an SD-relative path (mkdir -p of the
// dirname). Best-effort: existing dirs and races are fine.
static void sim_mkparents(const char *rel)
{
    char path[512]; sd_path(path, sizeof(path), rel);
    for (char *p = path + 1; *p; p++) {
        if (*p == '/') { *p = '\0'; mkdir(path, 0755); *p = '/'; }
    }
}

bool hal_fs_write_atomic(const char *rel, const void *data, size_t len)
{
    sim_mkparents(rel);
    char path[512], tmp[540];
    sd_path(path, sizeof(path), rel);
    snprintf(tmp, sizeof(tmp), "%s.part", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, len, f) == len;
    fflush(f);
    fclose(f);
    // FAT rename won't clobber an existing file; match that on the host so the
    // sim exercises the same remove-then-rename the device does.
    if (ok) { remove(path); ok = rename(tmp, path) == 0; }
    if (!ok) remove(tmp);
    return ok;
}

// --- Persistent state (files under ./sdcard/state) -----------------------
bool hal_state_save(const char *name, const void *data, size_t len)
{
    mkdir(SD_ROOT "/state", 0755);
    char path[512]; snprintf(path, sizeof(path), "%s/state/%s", SD_ROOT, name);
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    size_t w = fwrite(data, 1, len, f);
    fclose(f);
    return w == len;
}

bool hal_state_load(const char *name, void *buf, size_t cap, size_t *out_len)
{
    char path[512]; snprintf(path, sizeof(path), "%s/state/%s", SD_ROOT, name);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    size_t n = fread(buf, 1, cap, f);
    fclose(f);
    if (out_len) *out_len = n;
    return true;
}

// --- Classroom sync (sim: a shared file so two instances actually follow) --
// No radio in the sim, so the "broadcast" is just the latest QnSyncMsg written
// to state/circle_sync.bin. Two simulator instances share ./sdcard (the repo
// folder), so running one as leader and one as follower genuinely syncs. We
// skip our own writes (my_seq) and anything not newer than what we've consumed.
static uint32_t s_mesh_seen_seq = 0;   // highest seq this instance has consumed
static uint32_t s_mesh_my_seq  = 0;    // highest seq this instance has broadcast

void hal_mesh_start(void) {}
void hal_mesh_stop(void)  {}

void hal_mesh_broadcast(const QnSyncMsg *m)
{
    if (!m) return;
    s_mesh_my_seq = m->seq;
    hal_state_save("circle_sync.bin", m, sizeof *m);
}

bool hal_mesh_poll(QnSyncMsg *out)
{
    QnSyncMsg m; size_t n = 0;
    if (!hal_state_load("circle_sync.bin", &m, sizeof m, &n) || n != sizeof m)
        return false;
    if (m.magic != QN_SYNC_MAGIC || m.version != QN_SYNC_VERSION) return false;
    if (m.seq == s_mesh_my_seq) return false;    // don't follow our own broadcast
    if (m.seq <= s_mesh_seen_seq) return false;  // stale / already consumed
    s_mesh_seen_seq = m.seq;
    if (out) *out = m;
    return true;
}

// --- OTA (no real update path in the sim; return a demo URL so the Settings
//     "Update firmware" screen previews correctly) --------------------------
// --- Remote scoring (Quran Teacher V2) — plain HTTP over BSD sockets -------
// Server URL from QN_TEACHER_URL (default: local server/app.py). Only
// http://host:port is supported — it's a LAN protocol.
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

int hal_score_remote(const uint8_t *wav, uint32_t wav_len, int surah, int ayah,
                     RemoteWord *out, int max_words)
{
    const char *url = getenv("QN_TEACHER_URL");
    if (!url) url = "http://127.0.0.1:8090";
    char host[128] = {0}, port[8] = "80";
    if (sscanf(url, "http://%127[^:/]:%7[0-9]", host, port) < 1) return 0;

    struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *ai;
    if (getaddrinfo(host, port, &hints, &ai) != 0) return 0;
    int fd = socket(ai->ai_family, ai->ai_socktype, 0);
    struct timeval tv = { .tv_sec = 15 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    if (connect(fd, ai->ai_addr, ai->ai_addrlen) != 0) {
        freeaddrinfo(ai); close(fd); return 0;
    }
    freeaddrinfo(ai);

    char hdr[256];
    int hl = snprintf(hdr, sizeof(hdr),
                      "POST /score?surah=%d&ayah=%d HTTP/1.1\r\n"
                      "Host: %s\r\nContent-Type: audio/wav\r\n"
                      "Content-Length: %u\r\nConnection: close\r\n\r\n",
                      surah, ayah, host, wav_len);
    bool ok = write(fd, hdr, hl) == hl;
    for (uint32_t off = 0; ok && off < wav_len; ) {
        ssize_t w = write(fd, wav + off, wav_len - off);
        if (w <= 0) { ok = false; break; }
        off += (uint32_t)w;
    }
    static char resp[4096];
    int rlen = 0;
    while (ok && rlen < (int)sizeof(resp) - 1) {
        ssize_t r = read(fd, resp + rlen, sizeof(resp) - 1 - rlen);
        if (r <= 0) break;
        rlen += (int)r;
    }
    close(fd);
    resp[rlen] = 0;
    if (!ok || !strstr(resp, " 200 ")) return 0;
    char *body = strstr(resp, "\r\n\r\n");
    if (!body) return 0;
    body += 4;

    static const char *VN[] = { "GOOD", "UNSURE", "MISMATCH", "MISSING", "UNCLEAR" };
    int n = 0;
    for (char *line = strtok(body, "\n"); line && n < max_words;
         line = strtok(NULL, "\n")) {
        if (line[0] == '#' || line[0] == 'w' || line[0] == '\r') continue;
        int wi; char vs[12]; float sc; unsigned a, b;
        if (sscanf(line, "%d,%11[^,],%f,%u,%u", &wi, vs, &sc, &a, &b) == 5) {
            uint8_t v = 4;
            for (uint8_t k = 0; k < 5; k++)
                if (!strcmp(vs, VN[k])) { v = k; break; }
            out[n++] = (RemoteWord){ v, sc, a, b };
        }
    }
    fprintf(stderr, "[teacher] remote score %d:%d -> %d words\n", surah, ayah, n);
    return n;
}

static bool s_sim_ota = false;
static uint32_t s_sim_ota_t0 = 0;   // when the pull started, for the phase demo
void hal_serve_blob(int idx, const char *name, const void *data, size_t len)
{ (void)idx; (void)name; (void)data; (void)len; }   // sim SD works; not needed
void hal_ota_start(void) { s_sim_ota = true; s_sim_ota_t0 = SDL_GetTicks(); printf("[sim] OTA update mode (no-op)\n"); }
const char *hal_ota_url(void) { return s_sim_ota ? "http://192.168.86.20/" : NULL; }
void hal_ota_pull(void) { s_sim_ota = true; s_sim_ota_t0 = SDL_GetTicks(); printf("[sim] OTA pull from GitHub (no-op)\n"); }
// Fake a realistic phase progression so the animated overlay can be seen
// end-to-end in the sim: connect -> download -> done, then loop.
const char *hal_ota_status(void)
{
    if (!s_sim_ota) return NULL;
    uint32_t e = SDL_GetTicks() - s_sim_ota_t0;
    if (e < 2500)  return "Connecting to Wi-Fi...";
    if (e < 7000)  return "Downloading update...";
    if (e < 9500)  return "Updated! Rebooting...";
    s_sim_ota_t0 = SDL_GetTicks();   // loop the demo
    return "Connecting to Wi-Fi...";
}
bool hal_ota_boot_check(void) { return false; }   // no auto-update in the sim
void hal_ota_apply(void) { printf("[sim] OTA apply (no-op)\n"); }
bool hal_recovery_requested(void) { return false; }

// Background boot check. Honest by default (no real network in the sim), but set
// QN_FAKE_UPDATE=1 to exercise the Home badge/popup + Settings availability flow.
static uint32_t s_check_t0 = 0;
static bool s_check_on = false;
void hal_ota_check_start(void)
{
    s_check_on = true;
    s_check_t0 = SDL_GetTicks();
    printf("[sim] OTA background check (no-op%s)\n",
           getenv("QN_FAKE_UPDATE") ? "; QN_FAKE_UPDATE demo armed" : "");
}
bool hal_ota_update_available(void)
{
    if (!s_check_on || !getenv("QN_FAKE_UPDATE")) return false;
    return (SDL_GetTicks() - s_check_t0) > 3000;   // "found" a few seconds in
}

// --- Content / data OTA (sim) --------------------------------------------
// Source content from a local directory ($QN_CONTENT_DIR, default "dist") that
// mirrors the on-device content host: a content.manifest plus the files it
// lists at their SD-relative paths. This lets the whole verified/atomic sync
// run under `make run` with no network — point QN_CONTENT_DIR at a folder of
// updated packs and the sim installs them into ./sdcard exactly as the device
// would from a GitHub release.
static char s_content_status[64];
static int  s_content_prog = -1;

static const char *content_dir(void)
{
    const char *d = getenv("QN_CONTENT_DIR");
    return (d && *d) ? d : "dist";
}

bool hal_content_fetch_manifest(char *out, int cap)
{
    char p[600]; snprintf(p, sizeof(p), "%s/content.manifest", content_dir());
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    size_t n = fread(out, 1, (size_t)cap - 1, f);
    fclose(f);
    out[n] = '\0';
    return n > 0;
}

bool hal_content_fetch(const char *rel, uint32_t expect_crc, uint32_t expect_len)
{
    char src[700]; snprintf(src, sizeof(src), "%s/%s", content_dir(), rel);
    FILE *f = fopen(src, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return false; }
    uint8_t *buf = malloc((size_t)sz);
    if (!buf) { fclose(f); return false; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    bool ok = (n == (size_t)sz) &&
              (expect_len == 0 || n == expect_len) &&
              (expect_crc == 0 || qn_crc32(buf, n) == expect_crc) &&
              hal_fs_write_atomic(rel, buf, n);
    free(buf);
    return ok;
}

void hal_content_sync_start(const char *prefix)
{
    char *m = malloc(1 << 16);
    if (!m) { snprintf(s_content_status, sizeof(s_content_status), "Out of memory");
              s_content_prog = -2; return; }
    if (!hal_content_fetch_manifest(m, 1 << 16)) {
        snprintf(s_content_status, sizeof(s_content_status), "No content source");
        s_content_prog = -2; free(m); return;
    }
    s_content_prog = 0;
    ContentSyncResult r = content_sync(m, prefix, NULL);
    snprintf(s_content_status, sizeof(s_content_status),
             r.failed ? "%d updated, %d failed" : "Up to date (%d new)",
             r.fetched, r.failed);
    s_content_prog = r.failed ? -2 : 100;
    printf("[sim] content sync: checked=%d uptodate=%d fetched=%d failed=%d\n",
           r.checked, r.uptodate, r.fetched, r.failed);
    free(m);
}

const char *hal_content_status(void) { return s_content_status[0] ? s_content_status : NULL; }
int hal_content_progress(void) { return s_content_prog; }

void hal_content_check_start(void) { /* availability is computed on demand below */ }

bool hal_content_update_available(void)
{
    if (!getenv("QN_CONTENT_DIR")) return false;   // honest no-op unless a source is set
    char *m = malloc(1 << 16);
    if (!m) return false;
    bool a = hal_content_fetch_manifest(m, 1 << 16) && content_update_available(m, NULL);
    free(m);
    return a;
}

// Audio (hal_audio_*) lives in hal/sim/audio_sim.cpp — dr_mp3 decode + SoundTouch
// pitch-preserving time-stretch + SDL playback.
