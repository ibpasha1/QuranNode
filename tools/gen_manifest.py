#!/usr/bin/env python3
"""gen_manifest.py — build the content-OTA manifest for the data OTA.

The device (core/quran/content.c + hal/esp32/content_esp32.c) updates SD-card
content — glyph/timing/tajweed packs now, reciter audio later — by comparing a
hosted manifest to what's installed on the card, then downloading only what's
newer or missing, verified by length + CRC and installed atomically.

This tool scans the repo's sdcard/ tree, computes each file's CRC-32 (the same
reflected poly 0xEDB88320 that qn_crc32 / zlib.crc32 use), and emits:

  content.manifest   lines: "<sd-rel-path> <version> <crc hex8> <bytes>"

Versions AUTO-BUMP on content change: a lockfile (content_versions.json) records
the CRC each path was last published at; when a file's CRC changes, its version
is incremented. That bump is exactly what makes a shipped device re-fetch the
corrected file — so the workflow is just "regenerate packs, run this, publish".

Publishing (GitHub Releases): asset names can't contain '/', so --emit-assets
copies every file to an output dir under its flattened name ('/'->'_'), beside
content.manifest, ready to attach to the release. The device flattens the same
way when it builds each download URL.

Usage:
  python3 tools/gen_manifest.py                      # manifest for default prefixes
  python3 tools/gen_manifest.py --prefix packs --prefix quran/timings
  python3 tools/gen_manifest.py --emit-assets dist/content   # staged for upload
  python3 tools/gen_manifest.py --audio abdulbasit           # include a reciter

By default audio is NOT included (it is large and Phase 2); pass --audio <id>
to add one reciter's tree, or --prefix audio to add everything.
"""
import argparse, json, os, shutil, sys, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SD = os.path.join(ROOT, "sdcard")
DEFAULT_PREFIXES = ["packs", "quran/timings", "quran/trans"]


def crc32(path):
    c = 0
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            c = zlib.crc32(chunk, c)
    return c & 0xFFFFFFFF


def iter_files(prefixes):
    """Yield (sd_rel_path, abs_path) for every file under the given prefixes."""
    for pre in prefixes:
        base = os.path.join(SD, pre)
        if not os.path.isdir(base):
            print(f"  (skip: no {pre}/ under sdcard/)", file=sys.stderr)
            continue
        for dirpath, _dirs, files in os.walk(base):
            for name in sorted(files):
                if name.startswith("."):
                    continue
                ap = os.path.join(dirpath, name)
                rel = os.path.relpath(ap, SD).replace(os.sep, "/")
                yield rel, ap


def main():
    ap = argparse.ArgumentParser(description="Build the content-OTA manifest.")
    ap.add_argument("--prefix", action="append", default=None,
                    help="SD-relative subtree to include (repeatable). "
                         f"Default: {DEFAULT_PREFIXES}")
    ap.add_argument("--audio", action="append", default=[],
                    help="Reciter id to include (adds audio/<id>). Repeatable.")
    ap.add_argument("--out", default=os.path.join(SD, "..", "content.manifest"),
                    help="Manifest output path (default: repo-root/content.manifest)")
    ap.add_argument("--lock", default=os.path.join(ROOT, "tools", "content_versions.json"),
                    help="Version lockfile (tracks per-path CRC → auto-bump).")
    ap.add_argument("--emit-assets", metavar="DIR", default=None,
                    help="Also stage files + manifest into DIR with flattened "
                         "('/'->'_') names, ready to attach to a GitHub release.")
    args = ap.parse_args()

    prefixes = args.prefix if args.prefix is not None else list(DEFAULT_PREFIXES)
    for rid in args.audio:
        prefixes.append(f"audio/{rid}")

    try:
        with open(args.lock) as f:
            lock = json.load(f)
    except (OSError, ValueError):
        lock = {}

    rows, bumped, added = [], 0, 0
    for rel, ap_ in iter_files(prefixes):
        if len(rel) >= 80:
            print(f"  !! path too long for the device (>=80): {rel}", file=sys.stderr)
            continue
        crc = crc32(ap_)
        size = os.path.getsize(ap_)
        prev = lock.get(rel)
        if prev is None:
            ver = 1
            added += 1
        elif prev.get("crc") != crc:
            ver = int(prev.get("version", 1)) + 1
            bumped += 1
        else:
            ver = int(prev.get("version", 1))
        lock[rel] = {"version": ver, "crc": crc}
        rows.append((rel, ver, crc, size))

    rows.sort(key=lambda r: r[0])
    text = "# QuranNode content manifest — path version crc(hex) bytes\n"
    text += "".join(f"{rel} {ver} {crc:08x} {size}\n" for rel, ver, crc, size in rows)

    with open(args.out, "w") as f:
        f.write(text)
    with open(args.lock, "w") as f:
        json.dump(lock, f, indent=2, sort_keys=True)
        f.write("\n")

    total_bytes = sum(r[3] for r in rows)
    print(f"wrote {args.out}: {len(rows)} files, {total_bytes/1024:.0f} KB "
          f"({added} new, {bumped} bumped)")

    if args.emit_assets:
        out = args.emit_assets
        os.makedirs(out, exist_ok=True)
        for rel, _v, _c, _s in rows:
            shutil.copy2(os.path.join(SD, rel), os.path.join(out, rel.replace("/", "_")))
        shutil.copy2(args.out, os.path.join(out, "content.manifest"))
        print(f"staged {len(rows)} assets + content.manifest in {out}/ "
              f"(flattened names; attach all to the release)")


if __name__ == "__main__":
    main()
