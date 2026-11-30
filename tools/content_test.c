// content_test.c — deterministic tests for the data-OTA engine (content.c).
//
// Drives content_sync/content_update_available against an in-memory fake card
// and fake content host, so we can assert the safety properties that matter and
// can't be eyeballed on hardware:
//   - a fresh card pulls everything; a second run is a no-op (idempotent)
//   - a bumped version re-fetches just that file
//   - a failed/corrupt fetch leaves the old file intact and is NOT recorded, so
//     it retries next pass and never half-installs
//   - a file deleted from the card is re-fetched even if the ledger knew it
//   - prefix scoping only touches the requested subtree
//   - the ledger survives across runs and drives the availability badge
//
// The fake hal_content_fetch models the device contract exactly: it only marks a
// file present after length+crc verify, mirroring temp-file + atomic rename.
#include "content.h"
#include "crc32.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>

static int fails = 0;
#define CHECK(cond, ...) do {                                             \
    if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } \
} while (0)

// --- fake card: files present (by path) + the installed-ledger blob ---------
#define MAXF 64
static struct { char path[CONTENT_PATH_MAX]; bool present; } g_card[MAXF];
static int g_card_n;
static char   g_ledger[8192];
static size_t g_ledger_len;
static bool   g_ledger_set;

// --- fake host: files offered, with their verified bytes/crc ----------------
static struct { char path[CONTENT_PATH_MAX]; uint32_t crc, len; bool offered; } g_host[MAXF];
static int g_host_n;

// If set, hal_content_fetch returns false for this exact path once (a dropped
// or corrupt download), then clears — lets us test retry/no-half-install.
static char g_fail_once[CONTENT_PATH_MAX];

static void reset_all(void)
{
    memset(g_card, 0, sizeof g_card); g_card_n = 0;
    memset(g_host, 0, sizeof g_host); g_host_n = 0;
    g_ledger_len = 0; g_ledger_set = false; g_fail_once[0] = 0;
}

static int card_find(const char *p)
{ for (int i = 0; i < g_card_n; i++) if (!strcmp(g_card[i].path, p)) return i; return -1; }

static void card_set(const char *p, bool present)
{
    int i = card_find(p);
    if (i < 0) { i = g_card_n++; snprintf(g_card[i].path, CONTENT_PATH_MAX, "%s", p); }
    g_card[i].present = present;
}

static void host_offer(const char *p, uint32_t crc, uint32_t len)
{
    int i = g_host_n++;
    snprintf(g_host[i].path, CONTENT_PATH_MAX, "%s", p);
    g_host[i].crc = crc; g_host[i].len = len; g_host[i].offered = true;
}

// --- HAL seam the engine calls (the only four functions content.c uses) -----
bool hal_fs_exists(const char *rel)
{ int i = card_find(rel); return i >= 0 && g_card[i].present; }

bool hal_fs_slurp(const char *rel, uint8_t **out, size_t *len)
{
    if (strcmp(rel, "state/content.installed") != 0 || !g_ledger_set) return false;
    uint8_t *b = malloc(g_ledger_len ? g_ledger_len : 1);
    if (!b) return false;
    memcpy(b, g_ledger, g_ledger_len);
    *out = b; *len = g_ledger_len; return true;
}

bool hal_fs_write_atomic(const char *rel, const void *data, size_t len)
{
    if (strcmp(rel, "state/content.installed") != 0) return false;
    if (len > sizeof g_ledger) return false;
    memcpy(g_ledger, data, len); g_ledger_len = len; g_ledger_set = true;
    return true;
}

bool hal_content_fetch(const char *rel, uint32_t expect_crc, uint32_t expect_len)
{
    if (g_fail_once[0] && !strcmp(g_fail_once, rel)) { g_fail_once[0] = 0; return false; }
    for (int i = 0; i < g_host_n; i++) {
        if (!strcmp(g_host[i].path, rel) && g_host[i].offered) {
            // Device contract: only "install" (mark present) after verify passes.
            if (expect_len && g_host[i].len != expect_len) return false;
            if (expect_crc && g_host[i].crc != expect_crc) return false;
            card_set(rel, true);
            return true;
        }
    }
    return false;   // not offered by the host
}

// --- helpers ----------------------------------------------------------------
// Build a manifest string from (path, version, crc, len) rows.
typedef struct { const char *path; uint32_t ver, crc, len; } Row;
static void manifest(char *out, size_t cap, const Row *rows, int n)
{
    size_t off = snprintf(out, cap, "# test manifest\n");
    for (int i = 0; i < n; i++)
        off += snprintf(out + off, cap - off, "%s %u %08x %u\n",
                        rows[i].path, rows[i].ver, rows[i].crc, rows[i].len);
}

int main(void)
{
    // --- crc32 known-answer: "123456789" => 0xCBF43926 (standard CRC-32) ----
    CHECK(qn_crc32("123456789", 9) == 0xCBF43926u, "crc32 known vector");

    // --- parse: good, comments, malformed ----------------------------------
    {
        ContentEntry e[8];
        const char *good = "# hdr\n\npacks/a.qgp 3 a1b2c3d4 2048\nquran/timings/2.qtm 1 55667788 512\n";
        int n = content_parse_manifest(good, strlen(good), e, 8);
        CHECK(n == 2, "parse count = %d", n);
        CHECK(!strcmp(e[0].path, "packs/a.qgp") && e[0].version == 3 &&
              e[0].crc == 0xa1b2c3d4u && e[0].bytes == 2048, "parse fields");
        const char *bad = "packs/a.qgp 3 a1b2c3d4\n";   // too few fields
        CHECK(content_parse_manifest(bad, strlen(bad), e, 8) == -1, "malformed rejected");
    }

    char mtext[4096];
    Row base[] = {
        { "packs/reader_lg/78.qgp", 1, 0xAAAA0001, 2048 },
        { "packs/reader_lg/2.qgp",  1, 0xAAAA0002, 4096 },
        { "audio/abdulbasit/78/1.mp3", 1, 0xBBBB0001, 8000 },
    };

    // --- fresh card: everything fetched, idempotent on re-run ---------------
    reset_all();
    for (int i = 0; i < 3; i++) host_offer(base[i].path, base[i].crc, base[i].len);
    manifest(mtext, sizeof mtext, base, 3);

    CHECK(content_update_available(mtext, NULL), "fresh card: update available");
    ContentSyncResult r = content_sync(mtext, NULL, NULL);
    CHECK(r.checked == 3 && r.fetched == 3 && r.failed == 0 && r.uptodate == 0,
          "fresh sync fetched all (c=%d f=%d x=%d u=%d)",
          r.checked, r.fetched, r.failed, r.uptodate);
    CHECK(hal_fs_exists("packs/reader_lg/78.qgp"), "file present after fetch");

    r = content_sync(mtext, NULL, NULL);
    CHECK(r.fetched == 0 && r.uptodate == 3, "idempotent re-run (f=%d u=%d)",
          r.fetched, r.uptodate);
    CHECK(!content_update_available(mtext, NULL), "all current: no update");

    // --- version bump: only the bumped file re-fetches ----------------------
    {
        Row bumped[3]; memcpy(bumped, base, sizeof bumped);
        bumped[0].ver = 2; bumped[0].crc = 0xAAAA0099;          // corrected pack
        g_host[0].crc = 0xAAAA0099;                              // host serves the new bytes
        manifest(mtext, sizeof mtext, bumped, 3);
        CHECK(content_update_available(mtext, NULL), "bump: update available");
        r = content_sync(mtext, NULL, NULL);
        CHECK(r.fetched == 1 && r.uptodate == 2, "only bumped file refetched (f=%d u=%d)",
              r.fetched, r.uptodate);
        memcpy(base, bumped, sizeof base);   // base is now v2 for later rows
    }

    // --- corrupt/dropped download: old file intact, not recorded, retries ---
    {
        // Bump pack 2 so it *needs* a fetch, but fail that fetch once.
        Row v[3]; memcpy(v, base, sizeof v);
        v[1].ver = 2; v[1].crc = 0xAAAA0077;
        g_host[1].crc = 0xAAAA0077;
        manifest(mtext, sizeof mtext, v, 3);
        snprintf(g_fail_once, sizeof g_fail_once, "packs/reader_lg/2.qgp");
        r = content_sync(mtext, NULL, NULL);
        CHECK(r.failed == 1 && r.fetched == 0, "dropped fetch counted failed (f=%d x=%d)",
              r.fetched, r.failed);
        CHECK(content_update_available(mtext, NULL), "failed file still shows available");
        // Retry (no injected failure now) installs it.
        r = content_sync(mtext, NULL, NULL);
        CHECK(r.fetched == 1 && r.failed == 0, "retry installs the dropped file (f=%d x=%d)",
              r.fetched, r.failed);
        CHECK(!content_update_available(mtext, NULL), "current again after retry");
        memcpy(base, v, sizeof base);
    }

    // --- a file vanishes from the card: re-fetched even though ledger knew it -
    {
        card_set("packs/reader_lg/78.qgp", false);   // simulate deletion / bit-rot gap
        manifest(mtext, sizeof mtext, base, 3);
        CHECK(content_update_available(mtext, NULL), "missing file shows available");
        r = content_sync(mtext, NULL, NULL);
        CHECK(r.fetched == 1, "missing file re-fetched (f=%d)", r.fetched);
        CHECK(hal_fs_exists("packs/reader_lg/78.qgp"), "file restored");
    }

    // --- prefix scoping: audio-only sync ignores packs ----------------------
    {
        Row v[3]; memcpy(v, base, sizeof v);
        v[0].ver = 9; v[0].crc = 0xAAAA1111;        // a pack update we must NOT touch
        v[2].ver = 2; v[2].crc = 0xBBBB0099;        // an audio update we DO want
        g_host[0].crc = 0xAAAA1111; g_host[2].crc = 0xBBBB0099;
        manifest(mtext, sizeof mtext, v, 3);
        r = content_sync(mtext, "audio/abdulbasit/", NULL);
        CHECK(r.checked == 1 && r.fetched == 1, "prefix synced only audio (c=%d f=%d)",
              r.checked, r.fetched);
        // The pack update is still outstanding (we scoped it out) ...
        CHECK(content_update_available(mtext, "packs/"), "pack update still pending out of scope");
        CHECK(!content_update_available(mtext, "audio/"), "audio now current in scope");
    }

    if (fails == 0) printf("content_test: ALL PASS\n");
    else            printf("content_test: %d FAIL(s)\n", fails);
    return fails ? 1 : 0;
}
