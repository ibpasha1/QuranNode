#include "content.h"
#include "hal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

// The version ledger: the subset of manifest entries confirmed present + valid
// on the card. Read with hal_fs_slurp, rewritten atomically with
// hal_fs_write_atomic. If a power cut loses a ledger write the data files are
// still correct on disk (they were CRC-verified before rename); we simply
// re-fetch what the stale ledger no longer vouches for — idempotent, just
// bandwidth, never corruption.
#define INSTALLED_LEDGER "state/content.installed"

static bool in_scope(const char *path, const char *prefix)
{
    if (!prefix || !*prefix) return true;
    return strncmp(path, prefix, strlen(prefix)) == 0;
}

// Parse one line (NUL-terminated, no newline). Returns 0 = entry, 1 = skip
// (blank/comment), -1 = malformed.
static int parse_line(const char *line, ContentEntry *e)
{
    while (*line == ' ' || *line == '\t') line++;
    if (*line == '\0' || *line == '#') return 1;
    char path[CONTENT_PATH_MAX];
    unsigned long ver = 0, crc = 0, bytes = 0;
    // path carries no spaces; crc is hex, version/bytes decimal.
    if (sscanf(line, "%79s %lu %lx %lu", path, &ver, &crc, &bytes) != 4) return -1;
    if (strlen(path) >= CONTENT_PATH_MAX) return -1;
    snprintf(e->path, sizeof e->path, "%s", path);
    e->version = (uint32_t)ver;
    e->crc     = (uint32_t)crc;
    e->bytes   = (uint32_t)bytes;
    return 0;
}

int content_parse_manifest(const char *text, size_t len, ContentEntry *out, int max)
{
    int n = 0;
    const char *p = text, *end = text + len;
    char line[256];
    while (p < end && *p) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t ll = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (ll >= sizeof line) ll = sizeof line - 1;
        memcpy(line, p, ll);
        line[ll] = '\0';
        if (ll && line[ll - 1] == '\r') line[ll - 1] = '\0';   // tolerate CRLF
        ContentEntry e;
        int r = parse_line(line, &e);
        if (r < 0) return -1;
        if (r == 0 && n < max) out[n++] = e;
        if (!nl) break;
        p = nl + 1;
    }
    return n;
}

// Load the installed ledger. Always returns a heap array of CONTENT_MAX_ENTRIES
// capacity (so callers can upsert into it); *out is NULL only on OOM. Count is 0
// when there is no ledger yet (a fresh card).
static int load_installed(ContentEntry **out)
{
    ContentEntry *arr = malloc(sizeof(ContentEntry) * CONTENT_MAX_ENTRIES);
    *out = arr;
    if (!arr) return 0;
    uint8_t *buf = NULL; size_t len = 0;
    if (!hal_fs_slurp(INSTALLED_LEDGER, &buf, &len)) return 0;
    int n = content_parse_manifest((char *)buf, len, arr, CONTENT_MAX_ENTRIES);
    free(buf);
    return n < 0 ? 0 : n;   // a corrupt ledger is treated as empty → re-verify all
}

static uint32_t installed_version(ContentEntry *inst, int ni, const char *path)
{
    for (int i = 0; i < ni; i++)
        if (strcmp(inst[i].path, path) == 0) return inst[i].version;
    return 0;   // 0 = not in the ledger
}

static void upsert(ContentEntry *inst, int *ni, const ContentEntry *e)
{
    for (int i = 0; i < *ni; i++)
        if (strcmp(inst[i].path, e->path) == 0) { inst[i] = *e; return; }
    if (*ni < CONTENT_MAX_ENTRIES) inst[(*ni)++] = *e;
}

// A file is considered already in hand only if the ledger vouches for a version
// at least as new AND the file is actually on the card (so a deleted/bit-rotted
// file, or one whose ledger entry we lost, is re-fetched).
static bool already_have(ContentEntry *inst, int ni, const ContentEntry *e)
{
    return installed_version(inst, ni, e->path) >= e->version &&
           hal_fs_exists(e->path);
}

static void persist_installed(ContentEntry *inst, int ni)
{
    size_t cap = (size_t)ni * (CONTENT_PATH_MAX + 48) + 64;
    char *buf = malloc(cap);
    if (!buf) return;   // couldn't rewrite the ledger; data files are fine, we
                        // just re-verify next pass
    size_t off = 0;
    off += (size_t)snprintf(buf + off, cap - off,
                            "# QuranNode installed content ledger\n");
    for (int i = 0; i < ni && off < cap; i++)
        off += (size_t)snprintf(buf + off, cap - off, "%s %u %08x %u\n",
                                inst[i].path, inst[i].version, inst[i].crc,
                                inst[i].bytes);
    hal_fs_write_atomic(INSTALLED_LEDGER, buf, off);
    free(buf);
}

ContentSyncResult content_sync(const char *new_text, const char *prefix,
                               ContentProgressFn on_progress)
{
    ContentSyncResult res = {0, 0, 0, 0};
    if (!new_text) return res;

    ContentEntry *neu = malloc(sizeof(ContentEntry) * CONTENT_MAX_ENTRIES);
    if (!neu) return res;
    int nn = content_parse_manifest(new_text, strlen(new_text), neu, CONTENT_MAX_ENTRIES);
    if (nn < 0) { free(neu); return res; }   // malformed manifest → do nothing

    ContentEntry *inst = NULL;
    int ni = load_installed(&inst);
    if (!inst) { free(neu); return res; }

    int total = 0;
    for (int i = 0; i < nn; i++) if (in_scope(neu[i].path, prefix)) total++;

    int done = 0;
    for (int i = 0; i < nn; i++) {
        if (!in_scope(neu[i].path, prefix)) continue;
        res.checked++;
        if (already_have(inst, ni, &neu[i])) {
            res.uptodate++;
            upsert(inst, &ni, &neu[i]);        // keep the ledger line current
        } else if (hal_content_fetch(neu[i].path, neu[i].crc, neu[i].bytes)) {
            res.fetched++;
            upsert(inst, &ni, &neu[i]);         // now confirmed present + verified
        } else {
            res.failed++;                       // leave the ledger alone → retry
        }
        done++;
        if (on_progress) on_progress(done, total);
    }

    persist_installed(inst, ni);
    free(neu);
    free(inst);
    return res;
}

bool content_update_available(const char *new_text, const char *prefix)
{
    if (!new_text) return false;
    ContentEntry *neu = malloc(sizeof(ContentEntry) * CONTENT_MAX_ENTRIES);
    if (!neu) return false;
    int nn = content_parse_manifest(new_text, strlen(new_text), neu, CONTENT_MAX_ENTRIES);
    if (nn <= 0) { free(neu); return false; }

    ContentEntry *inst = NULL;
    int ni = load_installed(&inst);
    bool avail = false;
    for (int i = 0; i < nn && !avail; i++) {
        if (!in_scope(neu[i].path, prefix)) continue;
        if (!already_have(inst, ni, &neu[i])) avail = true;
    }
    free(neu);
    free(inst);
    return avail;
}
