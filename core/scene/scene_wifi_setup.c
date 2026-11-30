// scene_wifi_setup.c — Wi-Fi onboarding, two ways to the same result.
//
// 1. PHONE (default): the device raises its own access point + a captive portal
//    (hal_wifi_provision_*). This screen shows a QR the user scans to JOIN that
//    AP; the portal then lets them pick their home network and type the password.
// 2. ON-DEVICE (D-pad): no phone needed. The device scans nearby networks, the
//    user picks one from a list and types the password on an on-screen keyboard
//    driven entirely by the pad/encoder (hal_wifi_scan + hal_wifi_connect_creds).
//
// Both paths save the same NVS creds and report progress through the same
// QnProvState, so the "Connected" handling below covers either one. No-op-safe
// in the sim (canned scan list + a short fake connect).
#include "scene.h"
#include "hal.h"
#include "theme.h"
#include "font.h"
#include "canvas.h"
#include "qrcodegen.h"
#include "plat.h"
#include <stdio.h>
#include <string.h>

// Which screen of the flow we're on. QR is the entry point; SELECT drops into
// the on-device path (SCAN -> KEYS -> STATUS).
typedef enum { M_QR, M_SCAN, M_KEYS, M_STATUS } Mode;
static Mode s_mode;

static uint32_t s_connected_at;   // ms we first saw CONNECTED (for auto-advance)

// --- on-device entry state ------------------------------------------------
#define MAX_APS 16
static QnWifiAP s_aps[MAX_APS];
static int   s_ap_n;              // networks found (set by the scan)
static int   s_scan_sel;          // row in the list (last two rows are actions)
static int   s_scan_top;          // first visible row (scroll)
static bool  s_scanning;          // a scan is pending/running
static int   s_scan_warmup;       // frames to show "Scanning…" before we block

static char  s_ssid[33];
static char  s_pass[65];
static bool  s_edit_ssid;         // keyboard target: true = SSID (manual), else password
static bool  s_show_pass;         // reveal the password instead of masking it

static int   s_krow, s_kcol;      // keyboard cursor (rows 0..2 chars, row 3 = functions)
static int   s_layer;             // 0 = abc, 1 = ABC, 2 = 123/symbols

// 3 char rows x 10 columns per layer, then a 5-button function row.
static const char *KB[3][3] = {
    { "abcdefghij", "klmnopqrst", "uvwxyz.-_@" },   // lower
    { "ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ.-_@" },   // upper
    { "1234567890", "!@#$%&*()?", "+-=_/:;,.~" },   // digits / symbols
};
#define KB_COLS 10
#define KB_FUNC 5

static void go_next(void)
{
    SceneID r = scene_take_return();
    scene_switch(r == SCENE_COUNT ? SCENE_HOME : r);
}

static void enter_scan(void)
{
    hal_wifi_provision_stop();   // drop the setup AP; a plain-STA scan is clean
    s_mode = M_SCAN;
    s_ap_n = 0;
    s_scan_sel = s_scan_top = 0;
    s_scanning = true;
    s_scan_warmup = 1;           // let one "Scanning…" frame paint before we block
}

static void start_keyboard(bool edit_ssid)
{
    s_edit_ssid = edit_ssid;
    s_show_pass = false;
    s_krow = s_kcol = 0;
    s_layer = 0;
    s_mode = M_KEYS;
}

static void on_enter(void)
{
    s_connected_at = 0;
    s_mode = M_QR;
    s_ssid[0] = s_pass[0] = '\0';
    hal_wifi_provision_start();
}

static void on_leave(void)
{
    hal_wifi_provision_stop();   // keeps the STA link if it connected; drops the AP
}

// ===========================================================================
// QR (phone) screen — unchanged from the original flow.
// ===========================================================================
static void draw_qr(Canvas *c, const char *ssid, int cx, int top)
{
    const char *pass = hal_wifi_ap_pass();
    char payload[96];
    if (pass && pass[0])
        snprintf(payload, sizeof payload, "WIFI:T:WPA;S:%s;P:%s;;", ssid, pass);
    else
        snprintf(payload, sizeof payload, "WIFI:T:nopass;S:%s;;", ssid);

    static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(8)];
    static uint8_t tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(8)];
    if (!qrcodegen_encodeText(payload, tmp, qr, qrcodegen_Ecc_MEDIUM,
                              qrcodegen_VERSION_MIN, 8, qrcodegen_Mask_AUTO, true))
        return;

    int size  = qrcodegen_getSize(qr);
    int scale = 4;
    int dim   = size * scale;
    int quiet = 3 * scale;
    int ox = cx - dim / 2, oy = top;
    canvas_rect_fill(c, ox - quiet, oy - quiet, dim + 2 * quiet, dim + 2 * quiet,
                     RGB565(255, 255, 255));
    canvas_draw_qr(c, qr, ox, oy, scale, COLOR_BLACK, RGB565(255, 255, 255));
}

static void draw_qr_screen(Canvas *c)
{
    QnProvState st = hal_wifi_prov_state();
    const char *ap = hal_wifi_ap_ssid();

    ui_text_centered(c, 36, &ui_font_body, "Scan to set up Wi-Fi", THEME_TEXT);
    if (ap) draw_qr(c, ap, CANVAS_WIDTH / 2, 72);

    int y = 272;
    ui_text_centered(c, y, &ui_font_cap, "1. Scan with your phone camera", THEME_DIM); y += 17;
    ui_text_centered(c, y, &ui_font_cap, "2. Join the network it offers",  THEME_DIM); y += 17;
    ui_text_centered(c, y, &ui_font_cap, "3. Pick your Wi-Fi + password",   THEME_DIM); y += 20;
    if (ap) {
        const char *pass = hal_wifi_ap_pass();
        char b[64];
        if (pass && pass[0]) snprintf(b, sizeof b, "or join \"%s\"  pw: %s", ap, pass);
        else                 snprintf(b, sizeof b, "or join \"%s\"", ap);
        ui_text_centered(c, y, &ui_font_cap, b, THEME_LABEL); y += 20;
    }

    const char *status =
        st == QN_PROV_CONNECTING ? "Connecting to your network..." :
        st == QN_PROV_FAILED     ? "That didn't work - try again"  :
                                   "No phone? Press OK to type it here";
    ui_text_centered(c, y, &ui_font_cap, status,
                     st == QN_PROV_FAILED ? THEME_BADGE : THEME_ACCENT);

    KeyChip k[2] = {
        { "OK", "ON DEVICE", 2, { INPUT_NAV_SELECT, INPUT_ENC_PUSH } },
        { "BK", "SKIP",      2, { INPUT_BTN_BACK, INPUT_BTN_MENU } },
    };
    theme_keybar(c, k, 2);
}

// ===========================================================================
// SCAN (network list) screen.
// ===========================================================================
// Signal strength -> 1..4 bars.
static int rssi_bars(int8_t rssi)
{
    if (rssi >= -55) return 4;
    if (rssi >= -67) return 3;
    if (rssi >= -78) return 2;
    return 1;
}

static void draw_bars(Canvas *c, int x, int y, int bars, color_t on, color_t off)
{
    for (int i = 0; i < 4; i++) {
        int h = 4 + i * 3;
        canvas_rect_fill(c, x + i * 5, y + (13 - h), 3, h, i < bars ? on : off);
    }
}

#define SCAN_VISIBLE 9

static void draw_scan_screen(Canvas *c)
{
    if (s_scanning) {
        ui_text_centered(c, 210, &ui_font_title, "Scanning...", THEME_ACCENT);
        ui_text_centered(c, 242, &ui_font_cap, "Looking for nearby networks", THEME_DIM);
        return;
    }

    int total = s_ap_n + 2;                 // + "Type network name" + "Scan again"
    ui_text_centered(c, 54, &ui_font_cap, "Pick your network", THEME_LABEL);

    int y0 = 76, rowh = 36;
    for (int i = 0; i < SCAN_VISIBLE && s_scan_top + i < total; i++) {
        int idx = s_scan_top + i;
        int y = y0 + i * rowh;
        bool sel = (idx == s_scan_sel);
        if (sel) theme_sel_block(c, 8, y - 2, CANVAS_WIDTH - 16, rowh - 4);
        color_t fg = sel ? THEME_SEL_TEXT : THEME_TEXT;

        if (idx < s_ap_n) {
            char name[34];
            snprintf(name, sizeof name, "%s", s_aps[idx].ssid);
            ui_text(c, 18, y + 9, &ui_font_body, name, fg);
            if (s_aps[idx].secure)
                ui_text(c, CANVAS_WIDTH - 64, y + 10, &ui_font_cap, "lock",
                        sel ? THEME_SEL_TEXT : THEME_DIM);
            draw_bars(c, CANVAS_WIDTH - 36, y + 7, rssi_bars(s_aps[idx].rssi),
                      sel ? THEME_SEL_TEXT : THEME_ACTIVE, sel ? THEME_SEL_TEXT : THEME_GRID);
        } else if (idx == s_ap_n) {
            ui_text(c, 18, y + 9, &ui_font_body, "+  Type network name", fg);
        } else {
            ui_text(c, 18, y + 9, &ui_font_body, "\x7f  Scan again", fg);
        }
    }

    KeyChip k[2] = {
        { "^v", "MOVE",   2, { INPUT_NAV_UP, INPUT_NAV_DOWN } },
        { "OK", "SELECT", 2, { INPUT_NAV_SELECT, INPUT_ENC_PUSH } },
    };
    theme_keybar(c, k, 2);
}

// ===========================================================================
// KEYS (on-screen keyboard) screen.
// ===========================================================================
static const char *func_label(int i)
{
    switch (i) {
    case 0: return s_layer == 0 ? "ABC" : s_layer == 1 ? "123" : "abc";
    case 1: return "space";
    case 2: return "del";
    case 3: return s_edit_ssid ? "" : (s_show_pass ? "hide" : "show");
    default: return "OK";
    }
}

static void draw_keyboard_screen(Canvas *c)
{
    // Which field + prompt.
    const char *buf = s_edit_ssid ? s_ssid : s_pass;
    char prompt[48];
    if (s_edit_ssid) snprintf(prompt, sizeof prompt, "Network name");
    else             snprintf(prompt, sizeof prompt, "Password for %s", s_ssid);
    ui_text_centered(c, 56, &ui_font_cap, prompt, THEME_LABEL);

    // Field box with the text (password masked unless revealed).
    int fx = 14, fy = 74, fw = CANVAS_WIDTH - 28, fh = 34;
    canvas_rect_fill(c, fx, fy, fw, fh, THEME_PANEL);
    canvas_rect(c, fx, fy, fw, fh, THEME_GRID);
    char shown[66];
    if (!s_edit_ssid && !s_show_pass) {
        int n = (int)strlen(buf); if (n > 64) n = 64;
        for (int i = 0; i < n; i++) shown[i] = '*';
        shown[n] = '\0';
    } else {
        snprintf(shown, sizeof shown, "%s", buf);
    }
    bool blink = (plat_millis() / 500) & 1;
    const char *disp = shown;                     // keep the tail visible if it's long
    int sl = (int)strlen(shown);
    if (sl > 34) disp = shown + (sl - 34);
    ui_text(c, fx + 8, fy + 10, &ui_font_body, disp, THEME_TEXT);
    if (blink)                                    // caret, drawn after the text
        ui_text(c, fx + 8 + ui_text_width(&ui_font_body, disp), fy + 10,
                &ui_font_body, "_", THEME_TEXT);

    // Key grid.
    int gx = 10, gw = CANVAS_WIDTH - 20, cellw = gw / KB_COLS;
    int gy = 196, rowh = 40;
    for (int r = 0; r < 3; r++) {
        const char *row = KB[s_layer][r];
        for (int col = 0; col < KB_COLS; col++) {
            int x = gx + col * cellw, y = gy + r * rowh;
            bool sel = (r == s_krow && col == s_kcol);
            if (sel) theme_sel_block(c, x, y, cellw - 2, rowh - 4);
            char ch[2] = { row[col], 0 };
            int tw = ui_text_width(&ui_font_title, ch);
            ui_text(c, x + (cellw - 2 - tw) / 2, y + 8, &ui_font_title, ch,
                    sel ? THEME_SEL_TEXT : THEME_TEXT);
        }
    }
    // Function row.
    int fyr = gy + 3 * rowh, fcw = gw / KB_FUNC;
    for (int i = 0; i < KB_FUNC; i++) {
        int x = gx + i * fcw, y = fyr;
        bool sel = (s_krow == 3 && s_kcol == i);
        const char *lbl = func_label(i);
        if (sel) theme_sel_block(c, x, y, fcw - 2, rowh - 4);
        color_t fg = (i == 4) ? (sel ? THEME_SEL_TEXT : THEME_ACTIVE)
                              : (sel ? THEME_SEL_TEXT : THEME_LABEL);
        if (lbl[0]) {
            int tw = ui_text_width(&ui_font_body, lbl);
            ui_text(c, x + (fcw - 2 - tw) / 2, y + 9, &ui_font_body, lbl, fg);
        }
    }

    KeyChip k[2] = {
        { "+", "MOVE",  4, { INPUT_NAV_UP, INPUT_NAV_DOWN, INPUT_NAV_LEFT, INPUT_NAV_RIGHT } },
        { "OK", "TYPE", 2, { INPUT_NAV_SELECT, INPUT_ENC_PUSH } },
    };
    theme_keybar(c, k, 2);
}

// ===========================================================================
// STATUS (connecting / failed) — CONNECTED is handled in on_render for both paths.
// ===========================================================================
static void draw_status_screen(Canvas *c)
{
    QnProvState st = hal_wifi_prov_state();
    if (st == QN_PROV_FAILED) {
        ui_text_centered(c, 170, &ui_font_title, "Couldn't connect", THEME_BADGE);
        ui_text_centered(c, 206, &ui_font_cap, "Check the password and try again", THEME_DIM);
        KeyChip k[1] = { { "BK", "RETRY", 1, { INPUT_BTN_BACK } } };
        theme_keybar(c, k, 1);
        return;
    }
    char b[48]; snprintf(b, sizeof b, "Joining %s", s_ssid);
    ui_text_centered(c, 180, &ui_font_title, "Connecting...", THEME_ACCENT);
    ui_text_centered(c, 214, &ui_font_cap, b, THEME_DIM);
}

// ===========================================================================
static void on_render(Canvas *c)
{
    theme_clear(c);
    theme_header(c, "Wi-Fi Setup", THEME_TITLE, NULL, THEME_DIM);

    // Success looks the same whichever path got us here.
    if (hal_wifi_prov_state() == QN_PROV_CONNECTED) {
        ui_text_centered(c, 150, &ui_font_display, "Connected", THEME_ACTIVE);
        const char *net = hal_wifi_sta_ssid();
        if (net && net[0]) {
            char b[48]; snprintf(b, sizeof b, "to %s", net);
            ui_text_centered(c, 188, &ui_font_body, b, THEME_TEXT);
        }
        ui_text_centered(c, 220, &ui_font_cap, "Wi-Fi is ready.", THEME_DIM);
        KeyChip k[1] = { { "OK", "DONE", 3,
            { INPUT_NAV_SELECT, INPUT_ENC_PUSH, INPUT_BTN_BACK } } };
        theme_keybar(c, k, 1);
        return;
    }

    switch (s_mode) {
    case M_QR:     draw_qr_screen(c);       break;
    case M_SCAN:   draw_scan_screen(c);     break;
    case M_KEYS:   draw_keyboard_screen(c); break;
    case M_STATUS: draw_status_screen(c);   break;
    }
}

static void on_tick(uint32_t dt_ms)
{
    (void)dt_ms;
    if (hal_wifi_prov_state() == QN_PROV_CONNECTED) {
        if (!s_connected_at) s_connected_at = plat_millis();
        else if (plat_millis() - s_connected_at > 2500) go_next();
        return;
    }
    // Run the (blocking) scan one frame after entering SCAN, so "Scanning…"
    // is on screen while the radio works — same main-thread scan the portal does.
    if (s_mode == M_SCAN && s_scanning) {
        if (s_scan_warmup > 0) { s_scan_warmup--; return; }
        int n = hal_wifi_scan(s_aps, MAX_APS);
        s_ap_n = n > 0 ? n : 0;
        s_scan_sel = 0;
        s_scan_top = 0;
        s_scanning = false;
    }
}

// --- input per screen ------------------------------------------------------
static void scan_input(InputEvent e)
{
    if (s_scanning) return;
    int total = s_ap_n + 2;
    switch (e.type) {
    case INPUT_NAV_UP: case INPUT_ENC_CCW:
        s_scan_sel = (s_scan_sel - 1 + total) % total; break;
    case INPUT_NAV_DOWN: case INPUT_ENC_CW:
        s_scan_sel = (s_scan_sel + 1) % total; break;
    case INPUT_NAV_SELECT: case INPUT_ENC_PUSH:
        if (s_scan_sel < s_ap_n) {
            snprintf(s_ssid, sizeof s_ssid, "%s", s_aps[s_scan_sel].ssid);
            if (!s_aps[s_scan_sel].secure) {        // open network: no password
                s_pass[0] = '\0';
                hal_wifi_connect_creds(s_ssid, s_pass);
                s_mode = M_STATUS;
            } else {
                s_pass[0] = '\0';
                start_keyboard(false);              // type the password
            }
        } else if (s_scan_sel == s_ap_n) {
            s_ssid[0] = '\0';
            start_keyboard(true);                   // type the SSID manually
        } else {
            s_scanning = true; s_scan_warmup = 1;   // scan again
        }
        break;
    case INPUT_BTN_BACK:
        s_mode = M_QR;
        hal_wifi_provision_start();                 // bring the QR/portal back
        break;
    default: break;
    }
    // Keep the selection inside the scroll window.
    if (s_scan_sel < s_scan_top) s_scan_top = s_scan_sel;
    else if (s_scan_sel >= s_scan_top + SCAN_VISIBLE) s_scan_top = s_scan_sel - SCAN_VISIBLE + 1;
}

static void kb_append(char ch)
{
    char *buf = s_edit_ssid ? s_ssid : s_pass;
    size_t max = s_edit_ssid ? 32 : 64;
    size_t n = strlen(buf);
    if (n < max) { buf[n] = ch; buf[n + 1] = '\0'; }
}

static void kb_commit(void)
{
    if (s_edit_ssid) {
        if (s_ssid[0]) { s_pass[0] = '\0'; start_keyboard(false); }  // now the password
    } else {
        hal_wifi_connect_creds(s_ssid, s_pass);
        s_mode = M_STATUS;
    }
}

static void kb_press(void)
{
    if (s_krow < 3) { kb_append(KB[s_layer][s_krow][s_kcol]); return; }
    switch (s_kcol) {
    case 0: s_layer = (s_layer + 1) % 3; break;
    case 1: kb_append(' '); break;
    case 2: { char *b = s_edit_ssid ? s_ssid : s_pass; size_t n = strlen(b); if (n) b[n - 1] = '\0'; } break;
    case 3: if (!s_edit_ssid) s_show_pass = !s_show_pass; break;
    default: kb_commit(); break;
    }
}

static void keyboard_input(InputEvent e)
{
    int w = s_krow < 3 ? KB_COLS : KB_FUNC;
    switch (e.type) {
    case INPUT_NAV_UP:
        s_krow = (s_krow + 3) % 4;
        if (s_kcol >= (s_krow < 3 ? KB_COLS : KB_FUNC)) s_kcol = (s_krow < 3 ? KB_COLS : KB_FUNC) - 1;
        break;
    case INPUT_NAV_DOWN:
        s_krow = (s_krow + 1) % 4;
        if (s_kcol >= (s_krow < 3 ? KB_COLS : KB_FUNC)) s_kcol = (s_krow < 3 ? KB_COLS : KB_FUNC) - 1;
        break;
    case INPUT_NAV_LEFT:  s_kcol = (s_kcol - 1 + w) % w; break;
    case INPUT_NAV_RIGHT: s_kcol = (s_kcol + 1) % w; break;
    case INPUT_ENC_CW:    // walk forward through every key (row-major)
        if (++s_kcol >= w) { s_kcol = 0; s_krow = (s_krow + 1) % 4; }
        break;
    case INPUT_ENC_CCW:
        if (--s_kcol < 0) { s_krow = (s_krow + 3) % 4; s_kcol = (s_krow < 3 ? KB_COLS : KB_FUNC) - 1; }
        break;
    case INPUT_NAV_SELECT: case INPUT_ENC_PUSH:
        kb_press(); break;
    case INPUT_BTN_BACK:
        if (!s_edit_ssid && s_ssid[0] && s_scan_sel >= s_ap_n) start_keyboard(true); // manual: back to SSID
        else enter_scan();                                                           // else back to the list
        break;
    default: break;
    }
}

static void on_input(InputEvent e)
{
    if (hal_wifi_prov_state() == QN_PROV_CONNECTED) {
        if (e.type == INPUT_NAV_SELECT || e.type == INPUT_ENC_PUSH || e.type == INPUT_BTN_BACK)
            go_next();
        return;
    }
    switch (s_mode) {
    case M_QR:
        if (e.type == INPUT_NAV_SELECT || e.type == INPUT_ENC_PUSH) enter_scan();
        else if (e.type == INPUT_BTN_BACK || e.type == INPUT_BTN_MENU) go_next();
        break;
    case M_SCAN: scan_input(e); break;
    case M_KEYS: keyboard_input(e); break;
    case M_STATUS:
        // Only a failed attempt is interactive; a success is caught above.
        if (e.type == INPUT_BTN_BACK) {
            if (hal_wifi_prov_state() == QN_PROV_FAILED) start_keyboard(false); // re-type password
        }
        break;
    }
}

static const SceneCallbacks CB = {
    .on_enter = on_enter,
    .on_exit = on_leave,
    .on_render = on_render,
    .on_input = on_input,
    .on_tick = on_tick,
};

void scene_wifi_setup_register(void) { scene_register(SCENE_WIFI_SETUP, &CB); }
