// tools/pack_audit.c — cross-check the sources the reader relies on.
//
// For every surah: qdb ayah count vs the timing table's n_ayat vs how many ayat
// the glyph pack actually resolves. A gap between "navigable range" (timing) and
// "has a glyph" (pack) is exactly what surfaces as "This ayah isn't on the SD
// card" in the reader. Runs against the sim HAL (repo sdcard/).
#include "quran_db.h"
#include "timing.h"
#include "arabic_text.h"
#include <stdio.h>

static int audit_dir(const char *dir);

int main(void)
{
    static const char *DIRS[] = {
        "reader_sm", "reader_md", "reader_lg", "reader_xl", "reader_xxl",
        "reader_sm_tj", "reader_md_tj", "reader_lg_tj", "reader_xl_tj", "reader_xxl_tj",
    };
    int total = 0;
    for (size_t i = 0; i < sizeof(DIRS) / sizeof(DIRS[0]); i++) {
        printf("### %s\n", DIRS[i]);
        total += audit_dir(DIRS[i]);
    }
    printf("\n=== %d total discrepancy(ies) across all packs ===\n", total);
    return 0;
}

static int audit_dir(const char *dir)
{
    int problems = 0;
    for (int s = 1; s <= QDB_SURAH_COUNT; s++) {
        int qn = qdb_ayah_count(s);

        TimingTable t; int tn = -1;
        if (timing_open(&t, s)) { tn = t.n_ayat; }

        char path[64];
        snprintf(path, sizeof(path), "packs/%s/%d.qgp", dir, s);
        GlyphPack gp; int pack_ok = glyphpack_open(&gp, path);
        int pack_entries = pack_ok ? glyphpack_count(&gp) : -1;

        // How many ayat 1..qn actually resolve a glyph?
        int missing_first = 0, missing_count = 0;
        if (pack_ok) {
            for (int a = 1; a <= qn; a++) {
                AyahGlyphs g;
                if (!glyphpack_get(&gp, s, a, &g)) {
                    if (!missing_count) missing_first = a;
                    missing_count++;
                }
            }
        }

        bool nav_gap = (tn > 0 && pack_ok && tn > pack_entries);
        if (!pack_ok || missing_count || nav_gap || (tn > 0 && tn != qn)) {
            problems++;
            printf("S%-3d qdb=%-3d timing=%-4d pack=%s entries=%-3d",
                   s, qn, tn, pack_ok ? "ok" : "MISSING", pack_entries);
            if (missing_count)
                printf("  glyph-miss=%d (first ayah %d)", missing_count, missing_first);
            if (nav_gap)
                printf("  NAV-GAP: timing lets you reach ayah >%d", pack_entries);
            if (tn > 0 && tn != qn)
                printf("  [timing n_ayat != qdb]");
            printf("\n");
        }
        if (pack_ok) glyphpack_close(&gp);
        if (tn >= 0) timing_close(&t);
    }
    printf("\n%d surah(s) with a discrepancy.\n", problems);
    return 0;
}
