# QuranNode — V1 Checklist

**Product:** a learning Quran device for **kids and adults** — read, listen, and practice.
**Scope decisions:** one **default reciter** bundled, **download others over Wi-Fi** (one active at a
time to keep the SD simple + reliable). Correctness and reliability are *gating* — a wrong ayah or a
crash in a muṣḥaf is a trust-killer.

Each item has a **done = 100%** bar so completion is measurable, not vibes.

---

## Content audit — 2026-09-10

Ran a presence audit of the SD content (`tools`-free, per-surah vs the canonical 6236 ayat):

| Data | Status |
|---|---|
| Audio — abdulbasit (default reciter) | **6236 / 6236 present** ✅ |
| Word timings (`.qtm`) | **114 / 114 surahs, all ayat covered** ✅ |
| Glyph packs (`.qgp`), all 5 sizes × mono/tajwīd | **114 / 114 each** ✅ |
| Word-by-word (`.qwm`) | **0 files — absent** ❌ |

**Takeaway:** the whole Quran already renders + plays + has timings at every font size. The content
*pipeline* is effectively complete. Two things remain:
1. **Correctness verification** (presence ≠ correctness) — see Section A.
2. **Word-by-word data** is missing entirely — decide: source it, or cut from V1 (Section A/E).

*(Note: there's also an `audio/library/` folder — confirm what it is before shipping.)*

---

## A. Content & correctness *(foundation)*
- [x] All 114 surahs have glyph packs (all sizes). *(present — audited)*
- [x] Default reciter audio complete (6236/6236). *(present — audited)*
- [x] Timings cover every ayah of every surah. *(present — audited)*
- [ ] **Text verified against a canonical source** (Tanzil/QPC) — diff clean, any mismatch a hard blocker.
- [ ] **Timing sync spot-checked** — sample a few ayat per juz, confirm the word highlight lands right.
- [ ] **No corrupt/zero-byte files** — audio + packs open and decode across all 114.
- [ ] **Word-by-word** meaning + transliteration for all ayat, OR explicitly cut from V1.

## B. Reader
- [ ] Every surah flawless at all font sizes, tajwīd on/off, smooth scroll, tall-ayah scroll/clip correct, end-of-ayah medallion. *Done:* walk all 114 × 3 font sizes, no visual defect.
- [ ] Resume exactly where you left off.

## C. Navigation
- [ ] Jump by **surah (named list) / juz / page / ayah**, discoverable enough a child finds it with no manual. *Done:* any ayah in a few taps; tested on a non-technical user.

## D. Listen & follow *(headline practice feature — deterministic, can be 100%)*
- [ ] Word highlight + auto-scroll synced (latency-compensated) across the whole Quran.
- [ ] Controls: play/pause, next/prev ayah, **speed 0.5–2×**, repeat, continuous play across ayat/surahs. *Done:* several surahs through, sync holds, controls never wedge.

## E. Practice
- [ ] **Ayah Loop (A–B)** — repeat count + speed + inter-repeat pause, exact boundaries.
- [ ] **Hifz** scheduler + progressive-hide drill — **decision:** fully polish for V1 or defer to beta. *Done (if in):* schedule + drill end-to-end, no data loss.

## F. Progress / motivation
- [ ] Khatm/page tracking, resume, finish-by-date, kid-friendly presentation. *Done:* credits correctly, survives reboot, **no state-blob data wipe** (append-only + A/B + CRC).

## G. Reciter management *(new)*
- [ ] One default reciter shipped.
- [ ] **Wi-Fi: browse + download** another reciter (audio + timings) from the content server; **one active at a time** (download replaces). Glyph packs stay shared.
- [ ] **Robust to SD write failures + interrupted downloads** (verify/resume, no half-written reciter). *Done:* fresh device downloads a reciter and plays it end-to-end; a killed download recovers cleanly.

## H. Settings *(parent- and kid-usable)*
- [ ] Reciter select/download, font size, brightness, tajwīd, default speed, optional **Kids mode** (bigger text, simpler home). *Done:* a non-technical parent sets it up unaided.

## I. Product robustness *(gating for "in real hands")*
- [ ] **No crashes** — audit alloc failures, longest ayat (2:282), page turns, empty/edge data.
- [ ] **Graceful missing/failed SD** — clear message, never bricks.
- [ ] **Power-loss-safe** writes for progress/state.
- [ ] **Battery** indicator + low-power behavior.
- [ ] **OTA update** path reliable.
- [ ] **First-boot onboarding:** Wi-Fi + reciter, then read.

## J. Out of V1
- **Recite voice-follow/grade** → labeled **Beta** (engine built; tune for V1.1 — cross-voice matching is inherently fuzzy).
- **TRAIN capture / Wi-Fi take-sharing** → dev tooling; hide or strip.

---

## Where the real work concentrates (post-audit)
1. **Correctness verification** (text vs canonical, timing sync, no corruption) — presence is done; *correctness* isn't.
2. **Reciter download + SD reliability.**
3. **Crash/robustness hardening.**
4. **Kids+adults discoverability.**
5. **Word-by-word:** source the data or cut it.
