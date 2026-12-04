#!/usr/bin/env python3
# build_translation.py — per-ayah English translation -> sdcard/quran/trans/<s>.qtr
#
# Fetches a full English translation from the quran.com v4 API and writes one
# streamed pack per surah, mirroring the .qwm word-gloss packs (see
# core/quran/translation.c). Unlike the glosses, a translation is ONE prose
# string per ayah — no per-word split, no basmala reconciliation (a translation
# does not repeat the basmala at the head of every surah the way the Uthmani
# glyph text bakes it into ayah 1).
#
# Default translation: Pickthall (Marmaduke Pickthall, 1930). It is in the public
# domain, so it can be bundled and sold with the device with no licensing — the
# deciding factor for a commercial product. Pass --translation-id / --match to
# use a different quran.com translation resource if you later license one.
#
# Output format (little-endian), streamed like .qwm:
#   header { "QNTR", u16 version=1, u16 surah, u16 n_ayat, u16 reserved }
#   index[n_ayat] { u16 ayah, u16 reserved, u32 blob_off, u32 blob_len }
#   blob (per ayah) { utf8 bytes, NOT NUL-terminated (len is exact) }
# The loader allocates len+1 and terminates. ~1.2 MB total across 114 surahs.
import argparse
import html
import json
import os
import re
import struct
import sys
import time
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "sdcard", "quran", "trans")
RESOURCES = "https://api.quran.com/api/v4/resources/translations"
BY_CHAPTER = ("https://api.quran.com/api/v4/verses/by_chapter/{s}"
              "?translations={tid}&per_page=50&page={p}&fields=verse_key")
# quran.com 403s the default python-urllib user-agent; send a real one.
HEADERS = {"User-Agent": "Mozilla/5.0", "Accept": "application/json"}

MAGIC = b"QNTR"
VERSION = 1
IDX_STRIDE = 12   # u16 ayah, u16 reserved, u32 blob_off, u32 blob_len

# Pickthall's resource id on quran.com (stable, verified at runtime via --match).
DEFAULT_TID = 19
DEFAULT_MATCH = "pickthall"

_TAG_RE = re.compile(r"<[^>]+>")       # footnote <sup foot_note=...>N</sup> etc.
_WS_RE = re.compile(r"\s+")


def http_json(url):
    for attempt in range(5):
        try:
            req = urllib.request.Request(url, headers=HEADERS)
            with urllib.request.urlopen(req, timeout=30) as r:
                return json.load(r)
        except Exception as e:  # noqa: BLE001 — retry any transient failure
            if attempt == 4:
                raise
            print(f"  retry: {e}", file=sys.stderr)
            time.sleep(1.5 * (attempt + 1))


def resolve_tid(want_id, match):
    """Confirm the resource id really is the translation we want; fall back to a
    name/author match so a shifted quran.com id can't silently ship the wrong
    text."""
    data = http_json(RESOURCES)
    byid = {t["id"]: t for t in data["translations"]}
    if want_id in byid:
        t = byid[want_id]
        hay = f"{t.get('name','')} {t.get('author_name','')}".lower()
        if match.lower() in hay:
            print(f"translation {want_id}: {t.get('name')} "
                  f"/ {t.get('author_name')} ({t.get('language_name')})")
            return want_id
        print(f"id {want_id} is '{t.get('name')}', not '{match}' — searching",
              file=sys.stderr)
    for t in data["translations"]:
        hay = f"{t.get('name','')} {t.get('author_name','')}".lower()
        if match.lower() in hay and t.get("language_name") == "english":
            print(f"matched '{match}' -> id {t['id']}: {t.get('name')} "
                  f"/ {t.get('author_name')}")
            return t["id"]
    raise SystemExit(f"no English translation matching '{match}' on quran.com")


def clean(text):
    """Strip footnote HTML, unescape entities, collapse whitespace."""
    text = _TAG_RE.sub("", text or "")
    text = html.unescape(text)
    return _WS_RE.sub(" ", text).strip()


def fetch_surah(surah, tid):
    """ayah(int) -> english prose string, in ayah order."""
    verses = {}
    page = 1
    while True:
        data = http_json(BY_CHAPTER.format(s=surah, tid=tid, p=page))
        for v in data["verses"]:
            _, ayah = (int(x) for x in v["verse_key"].split(":"))
            tr = v.get("translations") or []
            verses[ayah] = clean(tr[0]["text"]) if tr else ""
        pg = data.get("pagination") or {}
        if not pg.get("next_page"):
            break
        page = pg["next_page"]
        time.sleep(0.2)
    return verses


def write_qtr(path, surah, ayat):
    """ayat: ordered list of (ayah_no, text). Writes the streamed .qtr."""
    n = len(ayat)
    header = MAGIC + struct.pack("<HHHH", VERSION, surah, n, 0)
    index = bytearray()
    blobs = bytearray()
    blob_base = len(header) + n * IDX_STRIDE
    for ayah_no, text in ayat:
        enc = text.encode("utf-8")
        index += struct.pack("<HHII", ayah_no, 0, blob_base + len(blobs), len(enc))
        blobs += enc
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(header)
        f.write(index)
        f.write(blobs)


# Ayah counts per surah (1-based), so we emit a slot for every ayah even if the
# API drops one. Sourced from the canonical Hafs count.
AYAH_COUNTS = [
    7, 286, 200, 176, 120, 165, 206, 75, 129, 109, 123, 111, 43, 52, 99, 128,
    111, 110, 98, 135, 112, 78, 118, 64, 77, 227, 93, 88, 69, 60, 34, 30, 73,
    54, 45, 83, 182, 88, 75, 85, 54, 53, 89, 59, 37, 35, 38, 29, 18, 45, 60,
    49, 62, 55, 78, 96, 29, 22, 24, 13, 14, 11, 11, 18, 12, 12, 30, 52, 52, 44,
    28, 28, 20, 56, 40, 31, 50, 40, 46, 42, 29, 19, 36, 25, 22, 17, 19, 26, 30,
    20, 15, 21, 11, 8, 8, 19, 5, 8, 8, 11, 11, 8, 3, 9, 5, 4, 7, 3, 6, 3, 5, 4,
    5, 6,
]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("surahs", nargs="*", type=int, help="surahs (default: all)")
    ap.add_argument("--translation-id", type=int, default=DEFAULT_TID)
    ap.add_argument("--match", default=DEFAULT_MATCH,
                    help="name/author substring that the id must match")
    args = ap.parse_args()

    tid = resolve_tid(args.translation_id, args.match)
    only = args.surahs or range(1, 115)
    missing = 0
    for surah in only:
        verses = fetch_surah(surah, tid)
        n_ayat = AYAH_COUNTS[surah - 1]
        ayat = []
        for ayah in range(1, n_ayat + 1):
            text = verses.get(ayah, "")
            if not text:
                print(f"MISSING {surah}:{ayah} — emitting empty", file=sys.stderr)
                missing += 1
            ayat.append((ayah, text))
        out = os.path.join(OUT_DIR, f"{surah}.qtr")
        write_qtr(out, surah, ayat)
        print(f"wrote {out}: {n_ayat} ayat")
        time.sleep(0.2)
    if missing:
        print(f"\n{missing} ayah(s) emitted empty (not returned by API)",
              file=sys.stderr)


if __name__ == "__main__":
    main()
