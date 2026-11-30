# Engineering notes — mainboard first run and production provisioning

Written 2026-11-29 as a handoff so a fresh Claude session can pick up. Covers the
custom mainboard (`hardware/pcb/kicad/`), the firmware that goes with it, the
JLCPCB order, and the production flashing / anti-cloning work that is next.

## 1. Where things stand

| Item | State |
|---|---|
| Branch | `pcb/respin-v2-verified-pinouts`, pushed, head `c9af7a6` |
| Board | 62.8 x 150 mm, 4-layer (F.Cu / In1 GND / In2 +3V3 / B.Cu). DRC 0 errors, 0 unconnected |
| Order | 5 boards ordered from JLCPCB: 1.6 mm ENIG, top-side Standard PCBA, JLCPCB-added edge rails |
| Order follow-up | JLCPCB will email a review / advanced-option fee for J6 (jack) and MK1 (mic). The order waits on a reply |
| Firmware | Builds (`cd firmware && pio run -e devkit_st7796s`). The new power and jack code has never run on real hardware |
| Production tooling | Not started. Design proposed, three decisions pending (section 6) |

The PCB folder is clean in git. The working tree holds other sessions' uncommitted
work (`core/`, `hal/sim`, parts of `firmware/main/main.c` and `hal/esp32/hal_esp32.c`,
`hardware/enclosure/mainboard/`, `website/`). Do not sweep it into commits: add
explicit paths only.

## 2. Circuit summary

ESP32-S3-WROOM-1-N16R8, PCM5102A DAC, PAM8302A speaker amp, TP4056 charger,
TPS63020 buck-boost, USBLC6 ESD, ICS-43434 mic, ST7796S LCD on 14 bare holes (J3),
microSD, Alps SKRHABE010 nav switch, soft-latch power (AO3401A Q_PWR,
2N7002 Q_HOLD + Q_VBUS, 2x BAT54J).

`gen_netlist.py` is the circuit source of truth. Pin numbers for firmware are in
`firmware/components/qn/drivers/pin_config.h`.

## 3. What changed in this round (commits 265999a, d04e66a, c9af7a6)

- **ESP32 pin table was off by one from pin 16** since the first board commit (a
  spurious GND at pin 16). Every earlier "pads match netlist" check passed because
  it compared against the wrong table. Fixed; `check_module_pins()` in
  `gen_netlist.py` now aborts if the table disagrees with KiCad's
  `RF_Module:ESP32-S3-WROOM-1` symbol.
- **Headphone detect**: jack tip-switch -> 100k -> GPIO46, 1M pull-up, 1 uF to GND.
  The pin previously rode the +/-3 V audio. Ring-2 grounded for CTIA headsets.
- **J3 (LCD)** is bare plated holes; the LCD's own header solders in.
- **Speaker gain** set to 2.5 (four 100k resistors: RsumL, RsumR, Rinn1, Rinn2).
- **TPS63020**: added 22 uF on +3V3 and 100 nF on VSYS at pin 1.
- **Backlight** 100k pull-down on LCD_LED.
- **SD** 10k pull-ups on DAT1 and DAT2.
- **UART test pads** TP_TX / TP_RX (excluded from assembly).
- **Nav switch** mounted at 45 degrees (CPL rotation 315); pin labels follow the
  Alps datasheet (the JLC symbol swaps B and D; wiring is unchanged).

Firmware:

- `hal/esp32/power_esp32.c` (new): power latch, battery gauge on GPIO3,
  low-battery switch-off (under 3300 mV for 5 samples), `gpio_hold_en` on
  PIN_PWR_HOLD through `esp_restart`.
- `hal/esp32/hal_esp32.c`: centre held 2 s = off (deep sleep while USB is in,
  because USB holds the latch on); centre held 4 s from boot = recovery.
- `hal/esp32/audio_esp32.c`: debounced jack state, `hp_poll()` follows the jack
  continuously.
- `firmware/main/main.c`: `power_esp32_latch()` is the first call in `app_main`.

## 4. Bring-up checklist when the boards arrive

Hand-fit parts: LCD into J3, battery connector J5, speaker leads soldered direct
(J4 will not fit under the LCD), SW2/SW3 buttons (fit at least reset).

Then check, in order:

1. Power-on: hold centre about 1 to 2 s. Rails: VSYS, +3V3.
2. USB enumerates and flashes without holding any button.
3. LCD, SD card, nav directions (remap in `pin_config.h` if the 45 degree mount
   puts them wrong).
4. Audio: speaker plays; inserting headphones mutes the speaker; removing them
   restores it; inserting during playback switches live.
5. Battery gauge reads a plausible voltage; charging works.
6. Power off on battery (2 s centre hold) and on USB (deep sleep, centre wakes).
7. OTA restart on battery does not power the unit off.

Known risks and open items:

- Antenna sits under the LCD: Wi-Fi range may suffer.
- Charging never terminates while the unit runs on USB.
- Headphone output level is modest.
- Long USB (about 120 mm) and EN (about 106 mm) traces.
- No on-screen battery indicator yet.
- LCD stand-off height still to be measured.
- Disabling `CONFIG_SPIRAM_MEMTEST` would shorten the power-on hold.

## 5. PCB pipeline (run from `hardware/pcb/kicad/`)

```
KPY=~/Applications/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3
CLI=~/Applications/KiCad.app/Contents/MacOS/kicad-cli

. .venv/bin/activate && python3 gen_netlist.py
$KPY build_board.py
java -jar tools/freerouting-1.9.0.jar -de qurannode.dsn -do qurannode.ses -mp 60 -mt 1
$KPY finalize.py
$KPY heal_plane.py
$CLI pcb drc ...
# gerbers + drill, zip qurannode-*.g* qurannode.drl (14 files)
python3 gen_assembly.py && $KPY jlc_orient.py && python3 gen_assembly.py
```

Traps:

- A `build_board.py` crash leaves a stale `.dsn` that FreeRouting will route
  anyway. Check the build output before routing.
- `-mp 20` can leave nets unrouted; use `-mp 60`.
- pcbnew SWIG: read footprint geometry first, mutate last.
- `cp` is aliased interactive in this shell; use `command cp -f`.
- Firmware builds with PlatformIO, not `idf.py`.
- Verify pinouts against an independent source (KiCad symbol libs, `.jlc_cache/`,
  datasheets), never against the netlist.

Re-ordering a batch uses the same three files in `fab/`:
`qurannode_gerbers.zip`, `qurannode-bom-jlc.csv`, `qurannode-cpl.csv`.
Assembly details are in `fab/ASSEMBLY-NOTES.md`.

## 6. Next task: production flashing and anti-cloning

The owner will assemble units by hand (JLCPCB boards, printed cases) and asked for
a fast flashing script, each unit's ID recorded in a database, and an ID check on
boot so the design cannot be ripped off.

Proposed design (nothing built yet):

1. **Factory script** (one command per unit): flash over USB, read the chip's
   factory eFuse ID, assign a serial, write a licence signed with a private key
   into the unit, record serial / chip ID / firmware version / date in the
   database, run a self-test.
2. **Boot check**: firmware verifies the licence signature against an embedded
   public key and against its own chip ID. Works offline.
3. **Update gate** (optional, online): the update server only serves serials that
   are in the database.

Limits already explained to the owner:

- The PCB itself can always be copied; only firmware and content can be protected.
- A boot check alone can be patched out. Closing that needs ESP32-S3 secure boot
  and flash encryption, which burn one-way eFuses. Leave them off the 5 prototypes.
- The updater currently pulls `firmware.bin` from GitHub releases on
  `ibpasha1/QuranNode` with no login, so the firmware is likely public today. That
  must change before any of this protects much.

Decisions still needed from the owner:

1. Database location: local SQLite on the Mac (recommended) or a cloud database.
2. Failed check: hard block with an "unregistered unit" screen (recommended) or
   run but refuse updates and downloads.
3. Scope: build parts 1 and 2 now, defer secure boot, encryption and the update
   gate until the prototypes are proven (recommended).

## 7. Working rules for this repo

- Commit and push only when the owner asks.
- Commit messages and PR descriptions end with the attribution lines the session
  provides.
- Several Claude sessions share this folder: check `git status` first and add
  explicit paths.
- The owner said not to worry about the enclosure for circuit work.
