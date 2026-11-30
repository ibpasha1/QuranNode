"""QuranNode MAINBOARD enclosure -- SINGLE SOURCE OF TRUTH for all dimensions.

This is the case for the custom KiCad mainboard (hardware/pcb/kicad, respin v3), where
everything -- ESP32, DAC, charger, nav switch, mic, and the LCD module on its header --
lives on ONE board. (The older ../params.py case is for the loose-module prototype and
still feeds the PCB outline generator; do not merge the two.)

Imported by build_case.py (FreeCAD B-rep builder) and render.py.

Frames
  board  : KiCad, origin top-left of the PCB, X right, Y DOWN  (what the layout uses)
  device : X 0..IW (0 = left wall inner face), Y 0..IH with Y UP (0 = bottom wall inner
           face), Z 0 = outer back face, +Z toward the screen.
  b2d() converts board -> device. Every board-derived number below is quoted in BOARD mm
  so it can be checked against the layout directly.

Z stack (back -> front)
  floor | bay (battery + speaker, under the board) | PCB | LCD gap | LCD module | glass
"""

# ----------------------------------------------------------------- board
PCB_W, PCB_H  = 62.8, 150.0     # Edge.Cuts
PCB_T         = 1.6
PCB_GAP       = 0.6             # board edge -> cavity wall, per side
IW, IH        = PCB_W + 2*PCB_GAP, PCB_H + 2*PCB_GAP     # 64.0 x 151.2 cavity

def b2d(bx, by):
    """board (x right, y down) -> device (x right, y up)"""
    return (bx + PCB_GAP, IH - PCB_GAP - by)

# ----------------------------------------------------------------- shell
WALL_S        = 2.8             # long side walls
WALL_E        = 3.2             # top/bottom end walls (jack barrel ends flush with the outside)
FLOOR_T       = 1.6             # back skin
TOP_T         = 1.6             # front skin
R_OUT         = 7.5             # outer corner radius (plan view)
R_IN          = 3.0             # cavity corner radius (<= 3.3 or the R2 board corners foul)
CHAMFER_BACK  = 1.8             # 45 deg facet round the back -- prints clean on the bed
CHAMFER_FRONT = 0.8             # crisp facet round the glass side
SHELF         = 1.8             # ledge the board sits on (1.2 of it is under the board)

BAY_H         = 7.2             # floor -> board underside (cell 6.3 + swell room)
LCD_GAP       = 5.8             # board top -> LCD module PCB back. Set by the WROOM can (3.1) sitting
                                # right under the module's own microSD slot (~2.3 off its back,
                                # MEASURED 8.3 overall - 6.0) + 0.4. The module therefore cannot
                                # be soldered down onto its header plastic: it floats on the
                                # printed lcdspacer (LCD_SPACER_T) and the pins still come
                                # 1.3-1.5 out of the back of the board (glass -> pin tips
                                # MEASURED 14.7-15.0).
                                # J4 (speaker JST) is under the module and is NOT fitted: the
                                # speaker leads solder into its holes from the back. J5 (mated
                                # 8.0) is in the chin, clear of the module, under J5_POCKET.
SCR_BODY_T    = 6.0             # glass top -> module PCB back (MEASURED on the cap-touch module)
SCR_SEAT      = 4.4             # glass top -> module PCB front (6.0 - 1.6 PCB)
LCD_HDR_PLASTIC = 2.6           # header plastic below the module PCB (MEASURED 4.2 incl. PCB)
LCD_SPACER_T  = LCD_GAP - LCD_HDR_PLASTIC      # 3.2  printed bar under the header plastic

Z_BAY   = FLOOR_T                         # 1.6
Z_PCB   = Z_BAY + BAY_H                   # 8.8   board underside
Z_TOP   = Z_PCB + PCB_T                   # 10.4  board top (component side)
TOTAL   = Z_TOP + LCD_GAP + SCR_BODY_T    # 22.2  overall thickness, glass flush
Z_LID   = TOTAL - TOP_T                   # 20.6  lid underside == tray rim == seam
OW      = IW + 2*WALL_S                   # 69.6
OL      = IH + 2*WALL_E                   # 157.6

# ----------------------------------------------------------------- lid lip + snaps
LIP_T, LIP_GAP = 1.4, 0.30      # lip ring; it reaches down to the board and clamps its rim
LIP_CRUSH      = 0.10           # lip stops this far above the board (take up with the snaps)
SNAP_W, SNAP_PROJ, SNAP_H = 10.0, 0.9, 2.0     # detent nibs (wedge both ways -> opens by hand)
SNAP_DROP      = 3.0            # nib centre below the lid underside
SNAP_TABS = [                   # (edge, centre along that edge) device mm
    ("B", 28.5),
    ("T", 8.0), ("T", 45.0),
    ("L", 20.0), ("L", 60.0), ("L", 95.0), ("L", 131.0),
    ("R", 30.0), ("R", 62.0), ("R", 95.0), ("R", 126.0),
]
PRY = dict(edge="L", pos=114.0, w=10.0)        # fingernail slot at the seam
SNAPS_ON = False                # printed detents wear after a few openings -> the lid is screwed instead

# ----------------------------------------------------------------- lid screws (M3 x 6, in through the SIDE walls)
# The board has no holes and fills the cavity (0.6 a side, walls 2.8), so there is no path
# for a screw from the back. Each one goes sideways: through the tray wall, then self-taps
# into a boss on the inside of the lid's lip. Boss ends 0.35 short of the LCD module's edge.
SCREW = dict(clr_d=3.4,         # hole through the tray wall
             pilot_d=2.6,       # hole in the lid boss (M3 cuts its own thread; open to 2.8 if it splits)
             head_d=6.0,        # hole for the head: socket cap, 5.5 (5.68 max over the knurl)
             head_h=3.0,        # socket cap head height
             head_depth=WALL_S + LIP_GAP,   # 3.1: the head hole goes right THROUGH the tray wall and
                                # the head seats on the lid's lip, 0.1 under flush. The head is then
                                # the pin that stops the lid lifting. Thread runs 6.0 in from the
                                # lip: 3.6 in plastic, tip 2.4 past the boss.
             csk=False,         # True: 90 deg countersink for flat-head screws (set head_depth ~1)
             len=6.0,
             z=3.0)             # axis above the board top: thread is 1.5 over the board (bare there)
                                # and 1.3 under the LCD module's PCB, which the tip reaches under
SCREW_BOSS = dict(w=7.0, t=2.2, below=2.7)     # along the wall, inward of the lip, under the axis
SCREWS = [("L", 25.0), ("R", 25.0),            # (side, device Y): chin, clear of chase / LED notches
          ("L", 138.6), ("R", 138.6)]          # board Y 12: above the WROOM, bare board edge both sides

# ----------------------------------------------------------------- SCREEN (3.5" ST7796S cap-touch module, MEASURED)
LCD_HDR_BY    = 99.0            # board Y of the J3 header row
SCR_GLASS_W, SCR_GLASS_H = 55.5, 84.9   # cover glass (MEASURED 55.5 x 84.9/85.0)
SCR_MOD_W, SCR_MOD_H = 55.5, 97.9   # module PCB (MEASURED); glass and PCB are the same width
LCD_GLASS_HDR = 6.3             # PCB header-end edge -> glass edge. Sighted readings: 6.0 this end,
                                # 5.7 / "about 6.2 both ends" -- but 97.9 - 84.9 says they sum to
                                # 13.0, so +-0.4. Tune from the first test-fit lid.
LCD_HDR_EDGE  = 2.2             # PCB header-end edge -> pin row (scaled off a photo, +-0.25)
LCD_HDR_OFF   = LCD_GLASS_HDR - LCD_HDR_EDGE + SCR_GLASS_H/2   # 46.55  header row -> glass centre
SCR_CX, SCR_CY = b2d(PCB_W/2, LCD_HDR_BY - LCD_HDR_OFF)
SCR_WIN_W, SCR_WIN_H = SCR_GLASS_W + 0.4, SCR_GLASS_H + 1.0   # lid window: 0.2 / 0.5 per side (the
                                # long axis carries the LCD_GLASS_HDR + LCD_HDR_EDGE uncertainty)
SCR_ACT_W, SCR_ACT_H = 49.0, 74.0   # lit area (render only)
SCR_RECESS_CLR = 1.0
SCR_PAD_GAP   = 0.3             # lid's pad over the module PCB's far end stops this short of it

# ----------------------------------------------------------------- NAV (Alps SKRHABE010 + printed cap)
NAV_BX, NAV_BY = 31.4, 125.6    # SW1
NAV_STICK_TOP  = 5.0            # stem top above the board (Alps drawing)
NAV_STICK      = 1.95           # stem, square with R0.5 corners (Alps drawing)
NAV_SOCKET_CLR = 0.10           # per side; tune for a light press fit
NAV_SOCKET_D   = 1.6            # how far the cap swallows the stem ("keytop fitting area" 1.7 max;
                                # the o3 collar below it tops out at 3.0)
NAV_CAP_D      = 15.0           # visible disc
NAV_HOLE_CLR   = 0.8            # radial gap disc -> lid hole: the stem tilts 3.7 deg about a
                                # pivot 0.5 above the board, so the disc swings ~0.7 sideways
NAV_PROUD      = 0.9            # disc stands this far above the lid
NAV_FLANGE_D   = 18.0           # captive flange under the lid
NAV_FLANGE_T   = 1.0
NAV_FLANGE_GAP = 0.8            # lid underside -> flange (press + tilt travel)
NAV_COL_D      = 5.0

# ----------------------------------------------------------------- RESET / BOOT (pinholes)
BTN_B          = [(53.95, 110.70), (54.34, 119.60)]    # SW2 reset, SW3 boot
BTN_PIN_D      = 1.8            # paperclip hole
BTN_TUBE_D     = 4.2            # guide tube OD (steers the clip onto the actuator)
BTN_TUBE_END   = 2.2            # tube stops this far above the board (TL3342 actuator top = 1.54, o2.0)

# ----------------------------------------------------------------- MIC (ICS-43434, bottom port -> BACK)
MIC_BX, MIC_BY = 9.4, 105.64    # the 0.5 mm port hole through the board
MIC_BORE       = 1.6
MIC_CHIM_D     = 5.0            # chimney from the floor up to the board
MIC_GASKET     = 0.5            # foam ring between chimney and board

# ----------------------------------------------------------------- SPEAKER (28 mm, back-firing, under the board)
SPK_BX, SPK_BY = 31.4, 32.5     # centred; clear of the J4 pin stubs
SPK_D, SPK_T   = 28.0, 5.5
SPK_RING_T, SPK_RING_H = 1.2, 3.0
SPK_GRILLE_R   = 13.2           # rosette envelope

# ----------------------------------------------------------------- BATTERY (EEMB LP603449, under the board)
BATT           = dict(bx=31.4, by=78.25, w=51.0, h=34.5, t=6.3)   # clear of J3/J5 pin stubs
BATT_FENCE_H   = 2.2

# ----------------------------------------------------------------- wire chases (bay -> top side, round the board edge)
CHASE_W, CHASE_D = 6.0, 1.4     # groove in the wall
CHASES = [("L", 112.0)]         # battery leads -> J5   (side, board Y)
                                # (speaker leads need none: they solder into J4 from the back)

# J5 with the battery plug mated is 8.0 tall and the wires leave straight up, so the lid
# is relieved above it. Board-frame rectangle; depth is cut into the lid's underside.
J5_POCKET = dict(x0=25.0, y0=108.4, x1=33.4, y1=115.4, depth=0.8)

# ----------------------------------------------------------------- EDGE PORTS (board X of the centre, Z above board top)
# USB-C XKB U262: shell 8.94 x 3.15, front 1.0 past the board edge.
USB   = dict(bx=45.40, zc=1.6, w=9.6,  h=3.8,  relief_w=12.8, relief_h=7.0, shell_out=1.0)
# J1's rear shell-leg slots end 1.03 from the board edge (copper to 0.83), i.e. over the
# ledge -- relieve it there so the solder fillets hang free. Board X span; depth below the board.
USB_LEG_RELIEF = dict(x0=39.5, x1=51.3, depth=1.2)
# HOOYA PJ-31060: plug axis 1.9 above the board, o5.0 nose ending 3.6 past the board edge.
# The 6.4 x 4.0 body itself runs 1.5 past the edge, so it beds into a pocket in the wall.
JACK  = dict(bx=10.40, zc=1.9, d=5.6, body_w=6.4, body_h=4.0, body_out=1.5)
# Hirose DM3AT: card back edge sits ~1.1 past the board edge when locked (2.7 below the
# outside of the wall), needs 0.8 more push to release, pops out to +5.1. Hence the scoop.
SD    = dict(bx=22.32, zc=0.9, w=12.4, h=1.8, scoop_w=17.0, scoop_h=6.5, scoop_d=2.6)
SD_SLOT_OPEN = True             # True: card slot + scoop through the top wall (dev / bring-up units).
                                # False: wall is closed; the card's 1.1 overhang gets a blind pocket
                                # that is open toward the lid, so the board still drops in with the
                                # card fitted. build_case.py always writes the other variant too
                                # (print/tray_sdclosed.stl or tray_sdopen.stl).
SD_POCKET_D  = 1.0              # blind pocket depth into the wall (card is 0.5 into it when locked)
LEDS_BY = [136.46, 143.0]       # D3 charge (red), D4 (green) -- glow through slits in the right wall
LED_SLIT = dict(len=4.0, h=1.2, z=0.5)

# ----------------------------------------------------------------- board support posts (board XY, B side is bare there)
POSTS_B = [(31.4, 125.6),       # under the nav switch (takes every press)
           (54.1, 115.2),       # under RESET/BOOT
           (9.0, 53.5), (53.8, 53.5),      # either side of the WROOM (touch presses land here)
           (10.0, 136.0), (31.4, 141.0)]   # jack / USB insertion
POST_D = 4.5

# ----------------------------------------------------------------- decoration
FLUTE = dict(y0=48.0, y1=108.0, pitch=3.0, r=1.6, depth=0.45,    # grip flutes, both long sides,
             z0=CHAMFER_BACK + 1.2, z1=Z_LID - 1.6)                # tray only: the lid rim stays clean
DEBOSS = 0.4                    # back (on the bed: two layers)
DEBOSS_FRONT = 0.3
EMBLEM = dict(cx=32.0, cy=62.0, r=17.0, line=1.0)               # Rub el Hizb on the back
