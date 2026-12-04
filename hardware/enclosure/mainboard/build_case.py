#!/usr/bin/env freecadcmd
# ============================================================================
#  QuranNode MAINBOARD enclosure -> FreeCAD B-rep + STEP + print-ready STL
# ----------------------------------------------------------------------------
#  Four printed parts round the custom KiCad mainboard:
#    tray   (back + walls: battery/speaker bay, board ledge, ports, grille)
#    lid    (front: flush screen window, deep lip that clamps the board rim)
#    navcap (thumb disc on the Alps stick switch, captive under the lid)
#    lcdspacer (bar under the LCD header that sets the module's height)
#  Lid is held by four M3 x 6 screws in through the side walls.
#
#  Run headless:
#    /Applications/FreeCAD.app/Contents/Resources/bin/freecadcmd build_case.py
#
#  Frames + every dimension: mb_params.py.
# ============================================================================
import os, sys, math
import FreeCAD as App
import Part
from FreeCAD import Vector as V

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mb_params as P

WS, WE = P.WALL_S, P.WALL_E
Z_BAY, Z_PCB, Z_TOP, Z_LID, TOTAL = P.Z_BAY, P.Z_PCB, P.Z_TOP, P.Z_LID, P.TOTAL
IW, IH = P.IW, P.IH

# ----------------------------------------------------------------- helpers
def box(x0, y0, z0, x1, y1, z1):
    return Part.makeBox(x1-x0, y1-y0, z1-z0, V(x0, y0, z0))

def cyl(d, h, at, axis=(0, 0, 1)):
    return Part.makeCylinder(d/2.0, h, V(*at), V(*axis))

def rrect(sx, sy, sz, r, at=(0, 0, 0)):
    parts = [Part.makeBox(sx-2*r, sy, sz, V(r, 0, 0)),
             Part.makeBox(sx, sy-2*r, sz, V(0, r, 0))]
    for cx in (r, sx-r):
        for cy in (r, sy-r):
            parts.append(Part.makeCylinder(r, sz, V(cx, cy, 0)))
    s = parts[0]
    for p in parts[1:]: s = s.fuse(p)
    s.translate(V(*at))
    return s.removeSplitter()

def prism(pts, z0, h):
    """extrude a closed XY polygon"""
    w = Part.makePolygon([V(x, y, z0) for x, y in pts] + [V(pts[0][0], pts[0][1], z0)])
    return Part.Face(w).extrude(V(0, 0, h))

def slot_y(xc, zc, w, h, y0, y1):
    """obround (w x h) tunnel running along Y -- port openings"""
    L = y1 - y0
    s = box(xc-(w-h)/2, y0, zc-h/2, xc+(w-h)/2, y1, zc+h/2)
    for sx in (-1, 1):
        s = s.fuse(cyl(h, L, (xc+sx*(w-h)/2, y0, zc), (0, 1, 0)))
    return s

def fuse_all(base, items):
    for it in items: base = base.fuse(it)
    return base

def cut_all(base, items):
    return base.cut(Part.makeCompound(items)) if items else base

def chamfer_face_at(shape, zt, d):
    cands = [f for f in shape.Faces
             if f.BoundBox.ZLength < 1e-3 and abs(f.BoundBox.ZMin - zt) < 1e-3]
    f = max(cands, key=lambda f: f.Area)
    return shape.makeChamfer(d, f.OuterWire.Edges).removeSplitter()

def spin(shape, deg, cx, cy):
    """rotate a solid about a vertical axis through (cx, cy)"""
    shape.rotate(V(cx, cy, 0), V(0, 0, 1), deg)
    return shape

def rot(pts, a, cx=0.0, cy=0.0):
    c, s = math.cos(a), math.sin(a)
    return [(cx + x*c - y*s, cy + x*s + y*c) for x, y in pts]

# ----------------------------------------------------------------- ornament geometry
STAR_INNER = math.cos(math.radians(45)) / math.cos(math.radians(22.5))   # {8/2}: two squares

def star8(R, cx, cy, a0=0.0):
    pts = []
    for k in range(16):
        r = R if k % 2 == 0 else R*STAR_INNER
        a = a0 + math.radians(22.5*k)
        pts.append((cx + r*math.cos(a), cy + r*math.sin(a)))
    return pts

def kite(a, r_in, r_mid, r_out, hw, cx, cy):
    return rot([(r_in, 0), (r_mid, hw), (r_out, 0), (r_mid, -hw)], a, cx, cy)

def rosette(cx, cy):
    """speaker grille: a star-and-petal rosette, every web >= 1 mm"""
    holes = [star8(3.0, cx, cy)]
    for k in range(8):
        a = math.radians(45*k)
        holes.append(kite(a, 4.4, 6.6, 9.4, 1.5, cx, cy))
        holes.append(kite(a + math.radians(22.5), 7.2, 9.8, 12.4, 1.6, cx, cy))
        holes.append(kite(a, 10.8, 12.2, 13.4, 1.25, cx, cy))
    return holes

def square_frame(R, line, a, cx, cy, z0, h):
    def sq(r): return [(cx + r*math.cos(a + math.radians(45+90*k)),
                        cy + r*math.sin(a + math.radians(45+90*k))) for k in range(4)]
    return prism(sq(R), z0, h).cut(prism(sq(R - line*math.sqrt(2)), z0-1, h+2))

def annulus(r_out, r_in, cx, cy, z0, h):
    return cyl(2*r_out, h, (cx, cy, z0)).cut(cyl(2*r_in, h+2, (cx, cy, z0-1)))

# ----------------------------------------------------------------- key positions (device frame)
SPK  = P.b2d(P.SPK_BX, P.SPK_BY)
MIC  = P.b2d(P.MIC_BX, P.MIC_BY)
NAV  = P.b2d(P.NAV_BX, P.NAV_BY)
BATC = P.b2d(P.BATT["bx"], P.BATT["by"])
USBX = P.USB["bx"] + P.PCB_GAP
JACKX = P.JACK["bx"] + P.PCB_GAP
SDX  = P.SD["bx"] + P.PCB_GAP
SNAP_ZC = Z_LID - P.SNAP_DROP

# ----------------------------------------------------------------- outer body (shared by tray + lid)
def outer_body():
    body = rrect(P.OW, P.OL, TOTAL, P.R_OUT, (-WS, -WE, 0))
    body = chamfer_face_at(body, 0.0, P.CHAMFER_BACK)
    body = chamfer_face_at(body, TOTAL, P.CHAMFER_FRONT)
    F = P.FLUTE
    flutes, y = [], F["y0"]
    while y <= F["y1"] + 1e-6:
        for x in (-WS - F["r"] + F["depth"], IW + WS + F["r"] - F["depth"]):
            flutes.append(cyl(2*F["r"], F["z1"]-F["z0"], (x, y, F["z0"])))
        y += F["pitch"]
    return cut_all(body, flutes)

# ----------------------------------------------------------------- snaps
def _tab_frame(side, c):
    g = P.LIP_GAP
    if side == "B": return (c, g, (0, -1))
    if side == "T": return (c, IH-g, (0, 1))
    if side == "L": return (g, c, (-1, 0))
    return (IW-g, c, (1, 0))

def snap_nib(side, c):
    """wedge detent on the lip's outer face (0.3 buried in the lip so the fuse is clean)"""
    cx, cy, (nx, ny) = _tab_frame(side, c)
    h, pr, w = P.SNAP_H, P.SNAP_PROJ, P.SNAP_W
    prof = [(-0.3, SNAP_ZC-h/2), (pr, SNAP_ZC), (-0.3, SNAP_ZC+h/2)]      # (outward, z)
    if nx != 0:
        pts = [V(cx + nx*o, cy-w/2, z) for o, z in prof]
        ext = V(0, w, 0)
    else:
        pts = [V(cx-w/2, cy + ny*o, z) for o, z in prof]
        ext = V(w, 0, 0)
    return Part.Face(Part.makePolygon(pts + [pts[0]])).extrude(ext)

def snap_pocket(side, c):
    cx, cy, (nx, ny) = _tab_frame(side, c)
    depth = P.SNAP_PROJ - P.LIP_GAP + 0.35          # into the wall, from its inner face
    ph, w = P.SNAP_H + 0.6, P.SNAP_W + 0.8
    z0, z1 = SNAP_ZC - ph/2, SNAP_ZC + ph/2
    if side == "L": return box(-depth, cy-w/2, z0, 0.01, cy+w/2, z1)
    if side == "R": return box(IW-0.01, cy-w/2, z0, IW+depth, cy+w/2, z1)
    if side == "B": return box(cx-w/2, -depth, z0, cx+w/2, 0.01, z1)
    return box(cx-w/2, IH-0.01, z0, cx+w/2, IH+depth, z1)

# ----------------------------------------------------------------- lid screws (sideways through the wall)
SCREW_Z = Z_TOP + P.SCREW["z"]

def _screw_frame(side, c):
    """(point on the wall's outer face, inward unit X)"""
    return ((-WS, c, SCREW_Z), 1) if side == "L" else ((IW+WS, c, SCREW_Z), -1)

def screw_hole(side, c):
    """clearance hole + head seat in the tray wall"""
    (x, y, z), d = _screw_frame(side, c)
    K = P.SCREW
    hole = cyl(K["clr_d"], WS+2, (x - d, y, z), (d, 0, 0))
    if K["csk"]:
        h = (K["head_d"] - K["clr_d"]) / 2                             # 90 deg
        seat = Part.makeCone(K["head_d"]/2, K["clr_d"]/2, h, V(x, y, z), V(d, 0, 0))
        seat = seat.fuse(cyl(K["head_d"], 1, (x - d, y, z), (d, 0, 0)))
    else:
        seat = cyl(K["head_d"], K["head_depth"]+1, (x - d, y, z), (d, 0, 0))
    return hole.fuse(seat)

def screw_boss(side, c):
    """block on the lip's inner face, rooted in the lid skin so it prints without support"""
    B = P.SCREW_BOSS
    x0 = P.LIP_GAP + P.LIP_T - 0.1
    x1 = P.LIP_GAP + P.LIP_T + B["t"]
    if side == "R": x0, x1 = IW - x1, IW - x0
    return box(x0, c - B["w"]/2, SCREW_Z - B["below"], x1, c + B["w"]/2, Z_LID + 0.01)

def screw_pilot(side, c):
    (x, y, z), d = _screw_frame(side, c)
    return cyl(P.SCREW["pilot_d"], WS + P.LIP_GAP + P.LIP_T + P.SCREW_BOSS["t"] + 1, (x + d*WS, y, z), (d, 0, 0))

def screw_mock(side, c):
    (x, y, z), d = _screw_frame(side, c)
    K = P.SCREW
    seat = 0.0 if K["csk"] else K["head_depth"]
    s = cyl(3.0, K["len"], (x + d*seat, y, z), (d, 0, 0))
    if K["csk"]:
        return s.fuse(Part.makeCone(2.8, 1.5, 1.3, V(x, y, z), V(d, 0, 0)))
    return s.fuse(cyl(5.5, K["head_h"], (x + d*seat, y, z), (-d, 0, 0)))

# ----------------------------------------------------------------- TRAY (back)
def chase_dev_y(by): return IH - P.PCB_GAP - by

def build_tray(low, sd_open=P.SD_SLOT_OPEN):
    S = P.SHELF
    tray = low.cut(rrect(IW, IH, Z_LID - Z_PCB + 1, P.R_IN, (0, 0, Z_PCB)))            # board + top cavity
    tray = tray.cut(rrect(IW-2*S, IH-2*S, P.BAY_H + 0.01, max(0.5, P.R_IN-S), (S, S, Z_BAY)))   # bay under the board

    adds = []
    # mic chimney: seals the ICS-43434's through-board port to a hole in the back
    adds.append(cyl(P.MIC_CHIM_D, Z_PCB - P.MIC_GASKET - Z_BAY, (MIC[0], MIC[1], Z_BAY)))
    # board support posts
    for bx, by in P.POSTS_B:
        x, y = P.b2d(bx, by)
        adds.append(cyl(P.POST_D, P.BAY_H, (x, y, Z_BAY)))
    # speaker locating ring (leads leave through the gaps)
    ro = P.SPK_D/2 + 0.25 + P.SPK_RING_T
    ring = annulus(ro, ro - P.SPK_RING_T, SPK[0], SPK[1], Z_BAY, P.SPK_RING_H)
    ring = ring.cut(box(SPK[0]-ro-1, SPK[1]-3, Z_BAY-1, SPK[0]+ro+1, SPK[1]+3, Z_BAY+P.SPK_RING_H+1))
    adds.append(ring)
    # battery fences: low ribs, cell is taped down between them
    bw, bh, t, c, fh = P.BATT["w"]/2 + 0.4, P.BATT["h"]/2 + 0.4, 1.2, 5.0, P.BATT_FENCE_H
    bx, by = BATC
    for sx in (-15, 15):
        adds.append(box(bx+sx-c, by+bh, Z_BAY, bx+sx+c, by+bh+t, Z_BAY+fh))
        adds.append(box(bx+sx-c, by-bh-t, Z_BAY, bx+sx+c, by-bh, Z_BAY+fh))
    adds.append(box(bx-bw-t, by-c, Z_BAY, bx-bw, by+c, Z_BAY+fh))
    adds.append(box(bx+bw, by-c, Z_BAY, bx+bw+t, by+c, Z_BAY+fh))
    tray = fuse_all(tray, adds)

    cuts = []
    # USB-C: shell opening + a relief so the plug overmold seats fully
    U = P.USB; zc = Z_TOP + U["zc"]
    shell_front = -(U["shell_out"] - P.PCB_GAP)
    cuts.append(slot_y(USBX, zc, U["w"], U["h"], -WE-1, 2))
    cuts.append(slot_y(USBX, zc, U["relief_w"], U["relief_h"], -WE-1, shell_front - 0.2))
    R = P.USB_LEG_RELIEF                                               # ledge relief under the shell legs
    cuts.append(box(R["x0"]+P.PCB_GAP, 0, Z_PCB-R["depth"], R["x1"]+P.PCB_GAP, S+0.01, Z_PCB+0.01))
    # headphone jack barrel
    J = P.JACK
    cuts.append(cyl(J["d"], WE+3, (JACKX, -WE-1, Z_TOP + J["zc"]), (0, 1, 0)))
    jd = J["body_out"] - P.PCB_GAP + 0.3                               # body beds into the wall
    cuts.append(box(JACKX-J["body_w"]/2-0.3, -jd, Z_TOP-0.1, JACKX+J["body_w"]/2+0.3, 0.01, Z_TOP+J["body_h"]+0.3))
    # microSD: card slot + fingernail scoop
    D = P.SD; zc = Z_TOP + D["zc"]
    if sd_open:
        cuts.append(box(SDX-D["w"]/2, IH-2, zc-D["h"]/2, SDX+D["w"]/2, IH+WE+1, zc+D["h"]/2))
        cuts.append(slot_y(SDX, zc, D["scoop_w"], D["scoop_h"], IH+WE-D["scoop_d"], IH+WE+1))
    else:                                                              # blind pocket, open toward the lid
        cuts.append(box(SDX-D["w"]/2-0.3, IH-0.01, zc-D["h"]/2-0.2, SDX+D["w"]/2+0.3, IH+P.SD_POCKET_D, Z_LID+0.01))
    # charge / status LED slits (right wall)
    L = P.LED_SLIT
    for by_ in P.LEDS_BY:
        y = chase_dev_y(by_)
        cuts.append(box(IW-0.5, y-L["len"]/2, Z_TOP+L["z"], IW+WS+1, y+L["len"]/2, Z_TOP+L["z"]+L["h"]))
    # wire chases: bay -> component side, round the board edge
    for side, by_ in P.CHASES:
        y = chase_dev_y(by_); w = P.CHASE_W/2
        if side == "L": cuts.append(box(-P.CHASE_D, y-w, Z_BAY, S+0.01, y+w, Z_TOP+4.5))
        else:           cuts.append(box(IW-S-0.01, y-w, Z_BAY, IW+P.CHASE_D, y+w, Z_TOP+4.5))
    # mic bore + countersink on the back
    cuts.append(cyl(P.MIC_BORE, Z_PCB+1, (MIC[0], MIC[1], -1)))
    cuts.append(Part.makeCone(P.MIC_BORE/2 + 0.9, P.MIC_BORE/2, 0.9, V(MIC[0], MIC[1], 0)))
    # speaker rosette
    for pts in rosette(SPK[0], SPK[1]):
        cuts.append(prism(pts, -1, P.FLOOR_T + 2))
    # back ornament: ring round the grille + Rub el Hizb emblem
    d = P.DEBOSS
    cuts.append(annulus(P.SPK_GRILLE_R + 2.6, P.SPK_GRILLE_R + 1.7, SPK[0], SPK[1], -1, d+1))
    E = P.EMBLEM
    cuts.append(square_frame(E["r"], E["line"], 0.0, E["cx"], E["cy"], -1, d+1))
    cuts.append(square_frame(E["r"], E["line"], math.radians(45), E["cx"], E["cy"], -1, d+1))
    cuts.append(annulus(E["r"]*0.36, E["r"]*0.36 - E["line"], E["cx"], E["cy"], -1, d+1))
    # snap pockets + pry slot
    if P.SNAPS_ON:
        cuts += [snap_pocket(s, c) for s, c in P.SNAP_TABS]
    cuts += [screw_hole(s, c) for s, c in P.SCREWS]
    pr = P.PRY
    cuts.append(box(-WS-1, pr["pos"]-pr["w"]/2, Z_LID-1.2, -WS+1.1, pr["pos"]+pr["w"]/2, Z_LID+0.01))
    return cut_all(tray, cuts).removeSplitter()

# ----------------------------------------------------------------- LID (front)
def lip_notch(side, a, b, ztop):
    """clear the lip where a connector / wire passes; a..b along the edge (device mm)"""
    d = P.LIP_GAP + P.LIP_T + 0.5
    if side == "B": return box(a, -1, Z_TOP-1, b, d, ztop)
    if side == "T": return box(a, IH-d, Z_TOP-1, b, IH+1, ztop)
    if side == "L": return box(-1, a, Z_TOP-1, d, b, ztop)
    return box(IW-d, a, Z_TOP-1, IW+1, b, ztop)

def build_lid(high):
    g, t = P.LIP_GAP, P.LIP_T
    z0 = Z_TOP + P.LIP_CRUSH
    lip = rrect(IW-2*g, IH-2*g, Z_LID-z0, P.R_IN-g, (g, g, z0)).cut(
          rrect(IW-2*(g+t), IH-2*(g+t), Z_LID-z0+2, max(0.4, P.R_IN-g-t), (g+t, g+t, z0-1)))
    adds = [lip]
    # screen surround: thickened under the skin from the window's header edge to the far end of
    # the module PCB, where it stops just short of the PCB front. Nothing past the window at the
    # header end: the touch flex and the pin solder joints live there.
    rw = P.SCR_MOD_W/2 + P.SCR_RECESS_CLR
    y_far = P.SCR_CY - P.SCR_GLASS_H/2 - P.LCD_GLASS_HDR + P.SCR_MOD_H + P.SCR_RECESS_CLR
    adds.append(box(P.SCR_CX-rw, P.SCR_CY-P.SCR_WIN_H/2, TOTAL-P.SCR_SEAT+P.SCR_PAD_GAP,
                    P.SCR_CX+rw, y_far, Z_LID+0.01))
    # reset / boot guide tubes
    for bx, by in P.BTN_B:
        x, y = P.b2d(bx, by)
        zt = Z_TOP + P.BTN_TUBE_END
        adds.append(cyl(P.BTN_TUBE_D, Z_LID - zt + 0.01, (x, y, zt)))
    if P.SNAPS_ON:
        adds += [snap_nib(s, c) for s, c in P.SNAP_TABS]
    adds += [screw_boss(s, c) for s, c in P.SCREWS]
    lid = fuse_all(high, adds)

    cuts = [screw_pilot(s, c) for s, c in P.SCREWS]
    cuts.append(box(P.SCR_CX-P.SCR_WIN_W/2, P.SCR_CY-P.SCR_WIN_H/2, TOTAL-P.SCR_SEAT-0.5,
                    P.SCR_CX+P.SCR_WIN_W/2, P.SCR_CY+P.SCR_WIN_H/2, TOTAL+1))
    cuts.append(cyl(P.NAV_CAP_D + 2*P.NAV_HOLE_CLR, P.TOP_T+2, (NAV[0], NAV[1], Z_LID-1)))
    jp = P.J5_POCKET                                                   # room over the battery plug
    cuts.append(box(jp["x0"]+P.PCB_GAP, IH-P.PCB_GAP-jp["y1"], Z_LID-1,
                    jp["x1"]+P.PCB_GAP, IH-P.PCB_GAP-jp["y0"], Z_LID+jp["depth"]))
    for bx, by in P.BTN_B:
        x, y = P.b2d(bx, by)
        cuts.append(cyl(P.BTN_PIN_D, TOTAL, (x, y, Z_TOP)))
    # lip notches (device coords along each edge)
    pg = P.PCB_GAP
    cuts.append(lip_notch("B", 4.5+pg, 16.3+pg, Z_TOP+5.8))            # J6 jack
    cuts.append(lip_notch("B", 39.5+pg, 51.3+pg, Z_TOP+4.2))           # J1 USB-C
    cuts.append(lip_notch("T", 14.0+pg, 30.6+pg, Z_TOP+2.6))           # J2 microSD
    cuts.append(lip_notch("R", chase_dev_y(145.2), chase_dev_y(134.2), Z_TOP+2.4))   # LEDs D3/D4
    for side, by_ in P.CHASES:
        y = chase_dev_y(by_); w = P.CHASE_W/2 + 0.5
        cuts.append(lip_notch(side, y-w, y+w, Z_TOP+4.5))
    # front ornament: ring + direction ticks round the nav
    zd = TOTAL - P.DEBOSS_FRONT
    rh = P.NAV_CAP_D/2 + P.NAV_HOLE_CLR
    cuts.append(annulus(rh + 3.0, rh + 2.3, NAV[0], NAV[1], zd, 2))
    for k in range(4):
        a = math.radians(90*k)
        tri = rot([(rh+4.6, -1.5), (rh+6.4, 0), (rh+4.6, 1.5)], a, NAV[0], NAV[1])
        cuts.append(prism(tri, zd, 2))
    return cut_all(lid, cuts).removeSplitter()

# ----------------------------------------------------------------- NAV CAP
def build_navcap():
    x, y = NAV
    z_stick = Z_TOP + P.NAV_STICK_TOP
    z_top = TOTAL + P.NAV_PROUD
    z_fl = Z_LID - P.NAV_FLANGE_GAP                 # where the disc meets the flange cone
    rd, rf = P.NAV_CAP_D/2, P.NAV_FLANGE_D/2
    z_cone = z_fl - (rf - rd)                       # 45 deg -> prints top-down without support
    z_col = z_stick - P.NAV_SOCKET_D
    disc = cyl(2*rd, z_top - z_fl, (x, y, z_fl))
    f = max([f for f in disc.Faces if abs(f.BoundBox.ZMin - z_top) < 1e-3 and f.BoundBox.ZLength < 1e-3],
            key=lambda f: f.Area)
    disc = disc.makeChamfer(0.6, f.OuterWire.Edges)
    cap = disc.fuse(Part.makeCone(rf, rd, z_fl - z_cone, V(x, y, z_cone)))
    cap = cap.fuse(cyl(2*rf, P.NAV_FLANGE_T, (x, y, z_cone - P.NAV_FLANGE_T)))
    cap = cap.fuse(cyl(P.NAV_COL_D, z_cone - z_col, (x, y, z_col)))
    s = P.NAV_STICK/2 + P.NAV_SOCKET_CLR
    # SW1 is mounted at 45 deg (it operates along its body diagonals), so the stem is too
    cap = cap.cut(spin(box(x-s, y-s, z_col-1, x+s, y+s, z_stick + 0.3), 45, x, y)) # stick socket
    cap = cap.cut(Part.makeCone(s*1.45 + 0.5, s*1.1, 0.8, V(x, y, z_col)))         # lead-in
    cap = cap.cut(cyl(2.6, 1, (x, y, z_top - 0.3)))                                # thumb dot
    return cap.removeSplitter()

# ----------------------------------------------------------------- LCD SPACER
def build_lcdspacer():
    """bar that slips over the LCD header pins and sets the module's height off the board"""
    pg = P.PCB_GAP
    x0, x1 = 14.89 - 2.0, 47.91 + 2.0                    # J3 pins 1..14 (board X)
    y = IH - pg - P.LCD_HDR_BY
    bar = box(x0+pg, y-1.8, Z_TOP, x1+pg, y+1.8, Z_TOP + P.LCD_SPACER_T)
    holes = [cyl(1.3, P.LCD_SPACER_T+2, (14.89 + 2.54*k + pg, y, Z_TOP-1)) for k in range(14)]
    return cut_all(bar, holes).removeSplitter()

# ----------------------------------------------------------------- mock internals (renders + interference)
def mock_parts():
    pg = P.PCB_GAP
    def bb(x0, y0, x1, y1, h, z=Z_TOP):          # board-frame rectangle -> device box
        return box(x0+pg, IH-pg-y1, z, x1+pg, IH-pg-y0, z+h)
    pcb = rrect(P.PCB_W, P.PCB_H, P.PCB_T, 2.0, (pg, pg, Z_PCB))
    parts = dict(
        pcb=pcb,
        metal=Part.makeCompound([
            bb(6.4, 39.2, 24.4, 58.8, 3.1),                    # WROOM can
            slot_y(USBX, Z_TOP+1.6, 8.94, 3.15, IH-P.PCB_GAP-151.0, IH-P.PCB_GAP-143.6),   # USB-C shell
            bb(15.0, 0.3, 29.6, 17.0, 1.8),                    # microSD
            spin(bb(27.65, 121.85, 35.15, 129.35, 1.9), 45, *NAV),   # nav body (45 deg)
            cyl(3.0, 3.0, (NAV[0], NAV[1], Z_TOP)),             # nav collar
            spin(bb(30.42, 124.62, 32.38, 126.58, P.NAV_STICK_TOP), 45, *NAV),   # nav stem
        ]),
        dark=Part.makeCompound([
            bb(6.4, 33.2, 24.4, 39.2, 0.8),                    # WROOM antenna
            bb(7.2, 139.5, 13.6, 151.5, 4.0),                  # jack body
            cyl(5.0, 2.2, (JACKX, -3.0, Z_TOP + P.JACK["zc"]), (0, 1, 0)),          # jack nose
            bb(51.35, 108.1, 56.55, 113.3, 1.5), bb(51.74, 117.0, 56.94, 122.2, 1.5),   # reset/boot
            bb(16.8, 136.4, 24.0, 142.8, 1.2), bb(41.4, 111.0, 44.6, 115.0, 1.0),
        ]),
        white=Part.makeCompound([
            bb(26.0, 109.4, 32.4, 114.4, 8.0),                 # J5 JST-PH with the plug mated
        ]),
        battery=box(BATC[0]-P.BATT["w"]/2, BATC[1]-P.BATT["h"]/2, Z_BAY,
                    BATC[0]+P.BATT["w"]/2, BATC[1]+P.BATT["h"]/2, Z_BAY+P.BATT["t"]),
        speaker=cyl(P.SPK_D, 2.6, (SPK[0], SPK[1], Z_BAY)).fuse(cyl(15.0, P.SPK_T, (SPK[0], SPK[1], Z_BAY))),
    )
    y_hdr = P.SCR_CY - P.SCR_GLASS_H/2 - P.LCD_GLASS_HDR           # module PCB, header-end edge
    parts["lcd_pcb"] = box(P.SCR_CX-P.SCR_MOD_W/2, y_hdr, TOTAL-P.SCR_BODY_T,
                           P.SCR_CX+P.SCR_MOD_W/2, y_hdr+P.SCR_MOD_H, TOTAL-P.SCR_SEAT)
    parts["glass"] = box(P.SCR_CX-P.SCR_GLASS_W/2, P.SCR_CY-P.SCR_GLASS_H/2, TOTAL-P.SCR_SEAT,
                         P.SCR_CX+P.SCR_GLASS_W/2, P.SCR_CY+P.SCR_GLASS_H/2, TOTAL-0.02)
    if P.SCREWS:
        parts["screws"] = Part.makeCompound([screw_mock(s, c) for s, c in P.SCREWS])
    return parts

# ----------------------------------------------------------------- build + export
def main():
    doc = App.newDocument("qurannode_mainboard_case")
    body = outer_body()
    big = 400
    low  = body.common(box(-big, -big, -1, big, big, Z_LID))
    high = body.common(box(-big, -big, Z_LID, big, big, TOTAL+1))
    shapes = dict(tray=build_tray(low), lid=build_lid(high), navcap=build_navcap(),
                  lcdspacer=build_lcdspacer())
    mocks = mock_parts()

    feats = {}
    for name, shp in shapes.items():
        o = doc.addObject("Part::Feature", name.capitalize()); o.Shape = shp; feats[name] = o
    doc.recompute()
    doc.saveAs(os.path.join(HERE, "qurannode_mainboard_case.FCStd"))
    Part.export(list(feats.values()), os.path.join(HERE, "qurannode_mainboard_case.step"))
    for name, o in feats.items():
        Part.export([o], os.path.join(HERE, name + ".step"))

    import MeshPart, Mesh
    def mesh(shp, lin=0.06, ang=0.25):
        return MeshPart.meshFromShape(Shape=shp, LinearDeflection=lin, AngularDeflection=ang, Relative=False)
    # print-ready STLs: each part lying on its best face, z=0 on the bed
    pdir = os.path.join(HERE, "print"); os.makedirs(pdir, exist_ok=True)
    alt_name = "tray_sdclosed" if P.SD_SLOT_OPEN else "tray_sdopen"
    alt = build_tray(low, not P.SD_SLOT_OPEN)
    alt_ok = len(alt.Solids) == 1 and alt.isValid()
    for name, shp in list(shapes.items()) + [(alt_name, alt)]:
        s = shp.copy()
        if name in ("lid", "navcap"):                       # front face down
            s.rotate(V(0, 0, 0), V(0, 1, 0), 180)
        bbx = s.BoundBox
        s.translate(V(-bbx.XMin, -bbx.YMin, -bbx.ZMin))
        mesh(s).write(os.path.join(pdir, name + ".stl"))
    # assembled meshes (+ mock internals) for render.py
    bdir = os.path.join(HERE, "build"); os.makedirs(bdir, exist_ok=True)
    for name, shp in list(shapes.items()) + list(mocks.items()):
        mesh(shp, 0.012, 0.09).write(os.path.join(bdir, name + ".stl"))

    # ---- report + sanity checks
    ok = alt_ok
    print("%-7s solids=%d valid=%s (print-only variant)" % (alt_name, len(alt.Solids), alt.isValid()))
    for mname in ("pcb", "metal", "dark"):
        v = mocks[mname].common(alt).Volume
        if v > 0.01: print("  ! %s intrudes into %s: %.2f mm3" % (mname, alt_name, v))
    for name, shp in shapes.items():
        good = len(shp.Solids) == 1 and shp.isValid()
        ok &= good
        b = shp.BoundBox
        print("%-7s solids=%d valid=%s  %.1f x %.1f x %.1f mm  vol=%.1f cm3" % (
            name, len(shp.Solids), shp.isValid(), b.XLength, b.YLength, b.ZLength, shp.Volume/1000))
    for a, b in (("tray", "lid"), ("lid", "navcap"), ("tray", "navcap")):
        v = shapes[a].common(shapes[b]).Volume
        print("overlap %s/%s: %.2f mm3" % (a, b, v))
    for mname in ("pcb", "metal", "dark", "white", "battery", "speaker", "lcd_pcb", "glass"):
        for cname in shapes:
            v = mocks[mname].common(shapes[cname]).Volume
            if v > 0.01:
                print("  ! %s intrudes into %s: %.2f mm3" % (mname, cname, v))
    if "screws" in mocks:                                   # screws vs everything that is not the case
        for mname in ("pcb", "metal", "dark", "white", "lcd_pcb", "glass"):
            v = mocks["screws"].common(mocks[mname]).Volume
            d = mocks["screws"].distToShape(mocks[mname])[0]
            print("screws -> %-7s gap %.2f mm%s" % (mname, d, "  !! HIT %.2f mm3" % v if v > 0.01 else ""))
    print("SOLIDITY %s" % ("OK" if ok else "!! CHECK"))
    print("Overall: %.1f x %.1f x %.1f mm" % (P.OW, P.OL, TOTAL))
    print("Z: bay %.1f..%.1f | board %.1f..%.1f | LCD back %.1f | seam %.1f | glass %.1f" % (
        Z_BAY, Z_PCB, Z_PCB, Z_TOP, Z_TOP + P.LCD_GAP, Z_LID, TOTAL))

main()
