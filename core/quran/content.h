// content.h — data OTA: manifest-driven, verified, atomic updates of SD-card
// content (Phase 1: glyph / timing / tajweed packs; Phase 2: reciter audio).
//
// This is NOT firmware OTA. It touches no flash partition and no bootloader —
// only files under /sdcard. Every file lands via the HAL's temp-file +
// CRC-verify + atomic-rename path (hal_content_fetch / hal_fs_write_atomic), so
// an interrupted or corrupt download is always a no-op that retries next time,
// never a torn pack or half an ayah. The "installed manifest" on the card
// (state/content.installed) is the version ledger: what is confirmed present.
//
// A sync is manifest-driven, resumable and idempotent — re-running after a drop
// re-fetches only what is missing or out of date.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Longest SD-relative content path we track, e.g. "audio/abdulbasit/114/6.mp3".
#define CONTENT_PATH_MAX 80
// Upper bound on entries held in RAM for one sync pass. Comfortable for all data
// packs; Phase 2 scopes audio sync to a single reciter and may need a streaming
// pass if a full reciter's per-ayah count ever exceeds this.
#define CONTENT_MAX_ENTRIES 512

typedef struct {
    char     path[CONTENT_PATH_MAX];   // SD-relative, e.g. "packs/reader_lg/78.qgp"
    uint32_t version;                  // monotonic; higher is newer; 0 = "absent"
    uint32_t crc;                      // crc32 of the file's bytes (qn_crc32)
    uint32_t bytes;                    // expected file length
} ContentEntry;

typedef struct {
    int checked;    // in-scope entries considered this pass
    int uptodate;   // already current on the card
    int fetched;    // files downloaded + verified this pass
    int failed;     // files that needed updating but didn't land (will retry)
} ContentSyncResult;

// Progress hook for the UI; called once per in-scope entry. May be NULL.
typedef void (*ContentProgressFn)(int done, int total);

// Parse manifest text into entries. Lines are "path version crc(hex) bytes";
// blank lines and lines beginning with '#' are skipped. Returns the number of
// entries (capped at `max`), or -1 if a non-comment line is malformed. `len`
// bounds the scan; the text need not be NUL-terminated.
int content_parse_manifest(const char *text, size_t len, ContentEntry *out, int max);

// Run one sync pass against a freshly fetched manifest. `prefix` filters which
// entries are considered: NULL or "" = all; "audio/abdulbasit/" = one reciter.
// Fetches only entries newer than the installed ledger or missing from the card,
// each verified + atomic via hal_content_fetch. Rewrites the installed ledger to
// reflect what actually succeeded, then returns the tally.
ContentSyncResult content_sync(const char *new_text, const char *prefix,
                               ContentProgressFn on_progress);

// Cheap, version-only check for the Settings badge: true if anything in scope is
// newer than the installed ledger or missing from the card. No file hashing.
bool content_update_available(const char *new_text, const char *prefix);
