# QuranNode mainboard — FAB + ASSEMBLY (respin v3, 2026-11-27)

Board is **routed and clean: 0 unconnected, 0 electrical DRC** (remaining 12 DRC are
silk-over-copper/edge — cosmetic, JLCPCB auto-clips). Regenerate everything from the
scripts in `../` (see `../HANDOFF.md` §2 for the pipeline).

| File | Upload to JLCPCB as |
|------|---------------------|
| `qurannode_gerbers.zip` | Gerber (4-layer, 1.6 mm, **ENIG**) — bare-board fab |
| `qurannode-cpl.csv` | CPL / pick-and-place — **90 SMT parts, all Top** |
| `qurannode-bom-jlc.csv` | BOM — **33 lines** (v3 adds two part numbers: the Alps nav switch C139794 and a 1 MΩ C26083) |

CPL frame matches the gerbers (X = board X, Y = −board Y). Rotation and origin of every
part are solved by `../jlc_orient.py`, which fits JLCPCB's own library footprint onto our
pads (ICs come out −90°, SOT-23 180°, connectors/module get JLCPCB's origin); all 90 lands
fit within 0.45 mm. D1/D2 (BAT54J, C86299) polarity is checked too: JLCPCB's symbol and
footprint both put the cathode bar on pad 1, as does our netlist. In JLCPCB's preview
still glance at the D1/D2 stripe and the pin-1 dots on U2–U6.

Stock checked live against JLCPCB's assembly library on 2026-11-27: all 33 lines found
and in stock (lowest: PCM5102A 6.1k, SKRHABE010 6.5k, MWSA0402S 6.9k, ICS-43434 9.8k,
560 k 10k). J2 (C114218) **is** in the assembly library (11.4k).

## Respin v3 (2026-11-27) — design-review fixes
v2 was DRC-clean but electrically unsound: the placer put each passive at the centroid
of its nets, not at its IC. v3 re-places and re-routes the whole board.

| Area | v2 problem | v3 fix |
|------|-----------|--------|
| Placement | TPS63020 inductor 60 mm from the IC, FB trace 97 mm beside a switch node; no decoupling at U1/U2/U4 | every passive placed at the IC pad it serves (`placement_hints.json`, written by `gen_netlist.py`) |
| Planes | ~130 signal segments routed through In1 GND / In2 +3V3 | signals restricted to F.Cu/B.Cu; planes are solid (old plane-island healing no longer needed) |
| Power tracks | everything 0.2 mm | VBUS/VBAT/VSYS, switch nodes, class-D outputs 0.4 mm |
| Speaker amp | at the DAC, 138 mm class-D runs, ferrites at the speaker end | U3 + ferrites at J4; long run is the DAC line-level pair |
| Soft-latch | VBAT leaked through D_BTN into GPIO21 of the unpowered ESP32 → could not switch off | second BAT54 (button → GPIO21, net `NAV_SNS`) |
| USB power | latch dropped on every reset / in ROM download mode | Q_VBUS (2N7002) holds the latch whenever VBUS is present |
| Backlight | low-side FET on the module's LED logic pin | GPIO15 → 100 R → LED (the prototype wiring); Q1 removed |
| Headphones | 100 R + 2.2 µF = 550 Hz high-pass into 32 Ω | DC-block caps removed (PCM5102A is ground-centred) |
| Charge current | 1 A (1k2) | 600 mA (2 × 1k in series) |
| Headphone detect | jack tip-switch wired straight to GPIO46: with no plug the pin rode the audio (±3 V, ~24 mA into the pin clamp, false "plug in" on peaks) | tip-switch → 100 k → GPIO46, 1 MΩ pull-up, 1 µF to GND: pin sits at ~0.3 V unplugged, 3.3 V plugged (~1.3 s to mute the speaker, 0.2 s to unmute). Firmware now follows the jack continuously (60 ms debounce), not only at clip start |
| **ESP32 pin table** | `gen_netlist.py` had a spurious GND at module pin 16, shifting IO46…IO1 by one pin: every signal from pin 16 on (display, SD, nav, I2S mic, BOOT, power-hold…) was on the wrong GPIO, SD_CS sat on a ground pin, PSRAM pins were driven. Present since the first board commit; every earlier "nets match the netlist" check passed because the netlist itself was wrong | table corrected and cross-checked against KiCad's `RF_Module:ESP32-S3-WROOM-1` symbol **and** JLCPCB's C2913202 part; `gen_netlist.py` now refuses to run if the table and the KiCad symbol disagree. All 34 module connections re-verified on the routed board against `pin_config.h` |
| Speaker gain | 2 × 20 k summing → gain 7.5: the amp clipped everything above −15 dBFS | 2 × 100 k (+ a matching 50 k on IN−) → gain 2.5 per the PAM8302A formula 150 k/(10 k + Rin); retune these four resistors for louder/quieter |
| Headphone jack | ring-2 contact open: a 4-pole phone headset had no ground return | ring-2 tied to GND (3-pole and 4-pole plugs both work) |
| Regulator | 2 × 22 µF out, no VINA cap | 3 × 22 µF out + 0.1 µF at VINA, as in the TPS63020 datasheet circuit |
| Backlight | LED input floated while GPIO15 was unconfigured | 100 k pull-down |
| microSD | DAT1/DAT2 floating | 10 k pull-ups on both |
| Debug access | none besides USB | UART0 TX/RX on bare 1.5 mm test pads (TP1/TP2, beside the module) |
| Nav switch | invented 6-pad land, unknown part, guessed pin order, hand-soldered | **Alps SKRHABE010 (C139794)**, land + pin functions from JLCPCB's library part, machine-placed. The stem tips toward the body corners, so the part is mounted at 45° (CPL rotation 315) with the A corner up: A/D/C/B = up/down/left/right (letters per the Alps datasheet, whose drawing confirms the diagonal operating directions), to confirm at bring-up (a wrong guess is a remap in `pin_config.h`). Lid opening/knob need rework for the 7.5 mm body |

Not changed, still open: antenna sits mid-board under the LCD (consider WROOM-1U +
U.FL — same pads, needs its own LCSC #); J4 height under the LCD needs a
physical check (LCD header pin-1 side and battery JST polarity were confirmed by hand).
The jack (J6) pad functions were checked against the HOOYA PJ-31060 datasheet: terminal 1
sleeve, 2 ring-2, 3/5 ring + its switch, 4/6 tip + its switch (normally closed) — the
same structure KiCad's footprint names S, R2, R1/R1N, T/TN at the same positions.
(GPIO46 no longer straps high with headphones in: the 1 MΩ pull-up loses to the pin's
reset pull-down.)

## v2 respin fixed these pinout bugs (all datasheet-verified)
| Ref | Was | Fix |
|-----|-----|-----|
| U2 PCM5102A | pinout entered **reversed** (19/20 pins wrong) | corrected to SLAS859C; LCSC C107671 |
| U3 PAM8302A | VDD/GND + VO± swapped, pin2(NC) tied GND; SOIC-8 land | corrected pinout; **MSOP-8** land (C113367) |
| U5 TPS63020 | 12-pad DFN land (real part is 14-pad VSON, 0.5 mm) | **custom `TPS63020_DSJ_VSON14` footprint**; C15483 |
| U6 USBLC6 | D+/D− **cross-wired** across the two TVS lines | rewired 1&6=D+, 3&4=D−; both Type-C sides tied |
| MK1 mic | INMP441 (out of stock) | **ICS-43434** (C5656610, in stock); new land |
| L1 inductor | 4×4 land, part is 4.4×4.2 (only 0.3 mm overlap) | **custom `MWSA0402S` footprint**; C408334 |
| U7/U8 protect | DW01A+FS8205 mis-wired + redundant | **removed** (LP603449 has its own PCM); cell− → GND |
| SD_MISO pull-up | placed at power centroid, net unroutable | pinned near J2 in `build_board.py` |

## Machine-placed SMD connectors + module (in the CPL/BOM, exact footprint match)
`U1` ESP32 (C2913202) · `J1` USB-C (**C319148** XKB U262-161N, JLC Basic) ·
`J2` µSD (**C114218** Hirose DM3AT) · `J6` 3.5 mm jack (**C2939583** HOOYA PJ-31060).
Caveats at order time: USB-C is "High" difficulty + a support fixture (~$0.03/part);
the jack is "Standard-only"; **confirm J2 (C114218) is in JLC's *assembly* library** —
if it's LCSC-stock-only, toggle J2 back to hand-solder.

## Hand-populate (excluded from the SMT CPL/BOM — buy + solder separately)
`J4/J5` JST-PH — **through-hole, cannot be reflowed**.
`J3` is **bare holes, no part**: the LCD module's own 14-pin header solders straight
into the row (the footprint carries no header body, silk is just a box round the holes).
`SW2/SW3` RST/BOOT (E-Switch **TL3342** 6 mm land —
hand-fit a TL3342-compatible; the in-stock TS-1187A is 5.1 mm and does not fit).

## Off-board (device cost, not the PCBA quote)
3.5" ST7796S cap-touch module · 28 mm speaker · EEMB LP603449 cell (must ship with its
protection PCB, since the on-board protection was removed) · enclosure.

## Still worth a glance before ordering
- **560 k (C227139)** ~8 k stock — fine for one build, re-check for volume.
- **PCM5102A (C107671)** ~1.6 k stock — buy early.
- The two custom footprints (`TPS63020_DSJ_VSON14`, `MWSA0402S`) are datasheet-derived;
  cross-check against JLCPCB's part preview when you place the order.
