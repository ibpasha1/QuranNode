# QuranNode — mainboard enclosure

The 3D-printed case for the **custom KiCad mainboard** (`hardware/pcb/kicad`, respin v3).
The older case one folder up (`../params.py`) is for the loose-module prototype and still
feeds the PCB outline generator — leave it alone.

**69.6 × 157.6 × 22.2 mm**, four printed parts, four M3 × 6 screws in through the sides:

| Part | What it does |
|------|--------------|
| `tray` | back + walls. Battery/speaker bay under the board, ledge + posts the board sits on, all ports, speaker rosette, mic chimney |
| `lid` | front. Flush screen window, a deep lip that reaches down and clamps the board's rim, four screw bosses inside the lip |
| `navcap` | thumb disc pressed onto the Alps stick switch, held captive under the lid |
| `lcdspacer` | 3.2 mm bar that slips over the LCD header pins and sets the module's height off the board |

![front](render_front.png)
![back](render_back.png)
![exploded](render_exploded.png)

## Regenerate

```sh
cd hardware/enclosure/mainboard
/Applications/FreeCAD.app/Contents/Resources/bin/freecadcmd build_case.py   # STEP, FCStd, print/*.stl, build/*.stl
/Applications/FreeCAD.app/Contents/Resources/bin/python render.py           # render_*.png
```

Every dimension lives in `mb_params.py`. Board-derived numbers are quoted in **board**
coordinates (KiCad, Y down) so they can be checked against the layout. `build_case.py`
ends with a report: each part must be one valid solid, the parts must not overlap, and
the mock board/LCD/battery must not intrude into any of them.

## Stack (back → front)

| z (mm) | |
|---|---|
| 0 – 1.6 | back skin |
| 1.6 – 8.8 | bay: LP603449 cell (6.3) + 28 mm speaker (5.5), under the board |
| 8.8 – 10.4 | mainboard |
| 10.4 – 16.2 | `LCD_GAP` 5.8: WROOM can (3.1) under the module's own microSD slot (2.3) |
| 16.2 – 22.2 | LCD module (6.0, measured), glass flush with the lid |

## Print

`print/*.stl` are already lying on the right face. No supports.

- **tray** — back on the bed. The back chamfer and the 0.4 mm ornament are bed-side on purpose.
- **lid** — front face on the bed (smooth front, lip grows upward).
- **navcap** — top on the bed; the flange is a 45° cone so it needs no support.
- **lcdspacer** — flat on the bed.
- `tray.stl` follows `SD_SLOT_OPEN` in `mb_params.py` (open slot + scoop by default, for
  bring-up). `tray_sdclosed.stl` is the same tray with the top wall closed for units that
  ship: fit the card before the board goes in; it is reached by opening the lid.
- 0.2 mm layers, 3 walls (the screw bosses want solid walls round the 2.6 mm pilot holes).
- Colours in the renders: green tray, ivory lid, brass-coloured cap.

## Assemble

1. Speaker into its ring (cone toward the rosette). Solder its leads **into the J4 holes
   from the back of the board** — J4 is not fitted (see below).
2. Foam ring (0.5 mm) on the mic chimney. Tape the cell between the fences, leads out
   toward the left wall.
3. Board in **bottom edge first**: jack nose and USB shell into their openings, then lower
   the top edge onto the ledge. Bring the battery lead up the chase in the left wall and
   plug it into J5.
4. LCD: slip `lcdspacer` over the module's header pins, push the pins through J3 until the
   header plastic sits on the spacer, and solder from the back (pins stand ~1.3 mm proud).
   The module must NOT be pushed down further: its microSD slot would land on the WROOM can.
5. Drop the nav cap into the lid from inside, then lower the lid on; the cap finds the stem.
6. Four M3 × 6 screws, two per long side, through the tray wall into the lid's bosses. They
   cut their own thread in the plastic: stop when the head seats, do not torque.
7. To open: screws out, then a fingernail in the slot on the left side.

The screws go in sideways because the board has no holes and fills the cavity, so nothing
can pass from back to front. They are socket head cap screws (head 5.5 × 3.0): the head
hole goes right through the tray wall, the head seats on the lid's lip and ends 0.1 mm
under flush, and it is the head itself that pins the lid down. Other head styles: `SCREW`
in `mb_params.py`. The old snap detents are still in the code behind `SNAPS_ON`.

## Things found on the board while fitting the case

1. **Nav switch orientation — fixed on the board.** The Alps SKRHABE010 operates along
   its body *diagonals*, so SW1 is now mounted at 45° (commit d04e66a). The cap is round
   and its square socket simply seats 45° round; nothing in the case changed.
2. **J4 cannot be populated.** It is under the LCD module and a mated JST-PH plug is 8.0 mm
   tall plus wire. Solder the speaker leads into the J4 holes from the back instead; the
   speaker lives directly underneath.
3. **The LCD module sets the thickness.** It is 6.0 mm glass-to-PCB-back (not the 4.3 of
   the prototype numbers) and its microSD slot (2.3 mm off the back) sits right over the
   WROOM can (3.1 mm), so `LCD_GAP = 5.8` is the floor. J5's mated plug (8.0 mm + wire)
   has ~10 mm under the lid in the chin.
4. **The mic faces the back.** ICS-43434 is bottom-ported through the board, so the sound
   hole is on the back of the case, not the front.
5. **Battery lead length.** The cell sits under the middle of the board (clear of the J3
   and J5 pin stubs); its lead has to reach round the left edge to J5 — about 60 mm.

## Verify before a final print

- **LCD window position** — glass 55.5 × 84.9 and module PCB 97.9 long are clamped calliper
  readings (2026-11-30). Where the glass sits along the PCB is not: `LCD_GLASS_HDR` 6.3 ± 0.4
  (sighted readings disagree by 1.3 mm) and `LCD_HDR_EDGE` 2.2 ± 0.25 (scaled off a photo).
  The window has 0.5 mm per end. Print ONE lid, see which end the gap is at, and move
  `LCD_GLASS_HDR` by that much.
- **LCD vs WROOM** — 0.4 mm between the module's microSD slot and the WROOM can; both
  positions are scaled from photos. Check with the first assembled unit.
- **Nav cap fit** — socket is 1.95 + 2 × 0.10; tune `NAV_SOCKET_CLR` for a light press fit.
- **microSD** — the card sits 2.7 mm below the outside of the wall when locked; the scoop
  is there so a fingernail can give it the last 0.8 mm. Try it.
- **Screw bite** — pilot holes are 2.6 mm; if a boss splits along the layers, open
  `SCREW["pilot_d"]` to 2.8.

Connector dimensions come from the manufacturers' drawings (Alps SKRH, HOOYA PJ-31060,
Hirose DM3AT, XKB U262, E-Switch TL3342, JST PH, TDK ICS-43434).
