#!/usr/bin/env python3
"""Build a placed KiCad board from qurannode.net using KiCad's pcbnew engine, and
export a Specctra .dsn for FreeRouting. Run with KiCad's bundled python:

  $KPY build_board.py

Outline + placement anchors come from gen_board_outline (enclosure single source of
truth). Passives are placed at the centroid of the anchors they connect to.
"""
import os, re, sys, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pcbnew
import gen_board_outline as G

HERE = os.path.dirname(os.path.abspath(__file__))
# footprint libs: installed KiCad.app (~/Applications or /Applications) or the mounted DMG
FPDIR = next(d for d in (os.path.expanduser("~/Applications/KiCad.app/Contents/SharedSupport/footprints"),
                         "/Applications/KiCad.app/Contents/SharedSupport/footprints",
                         "/Volumes/KiCad/KiCad/KiCad.app/Contents/SharedSupport/footprints") if os.path.isdir(d))
NET = os.path.join(HERE, "qurannode.net")
OUT = os.path.join(HERE, "qurannode.kicad_pcb")
DSN = os.path.join(HERE, "qurannode.dsn")

def mm(v): return pcbnew.FromMM(float(v))
def V(x, y): return pcbnew.VECTOR2I(mm(x), mm(y))

# ---------------------------------------------------------------- parse netlist
src = open(NET).read()
comp_blocks = re.split(r'\(comp\s+\(ref', src)[1:]
comps = {}                                   # ref -> (value, footprint)
for b in comp_blocks:
    ref = re.search(r'^\s*"([^"]+)"', b).group(1)
    val = re.search(r'\(value "([^"]*)"\)', b)
    fp  = re.search(r'\(footprint "([^"]+)"\)', b)
    comps[ref] = (val.group(1) if val else "", fp.group(1) if fp else "")
netblk = src[src.index('(nets'):]
net_chunks = re.split(r'\(net\s*\n\s*\(code', netblk)[1:]
nets = {}                                    # netname -> [(ref, pin)]
ref_nets = {}                                # ref -> set(netnames)
for ch in net_chunks:
    nm = re.search(r'\(name "([^"]+)"\)', ch).group(1)
    nodes = re.findall(r'\(node\s*\(ref "([^"]+)"\)\s*\(pin "([^"]+)"\)', ch)
    nets[nm] = nodes
    for ref, pin in nodes:
        ref_nets.setdefault(ref, set()).add(nm)
print(f"parsed {len(comps)} comps, {len(nets)} nets")

# ---------------------------------------------------------------- anchors (CADed enclosure)
import math
GU = {lbl.split()[0]: xy for lbl, xy in G.GUIDES}   # "U1"->(x,y), "MK1"->, "J3" n/a
P = G.P
HDR_OFFSET = 49.4                                    # mm, LCD header row -> glass centre
J3_POS = G.d2b(P.SCR_CX, P.SCR_CY - HDR_OFFSET)      # LCD header aligned to the screen window
def clamp(x, y, hw=0.0, hh=0.0):
    # margin = pad half-extent so no copper hangs off-board (J2/J6 bit us at the
    # edges); floor at the old 3/4 mm so everything else keeps its position.
    mx, my = max(hw, 3), max(hh, 4)
    return (min(max(x,mx),G.BW-mx), min(max(y,my),G.BH-my))

# Main parts at their CADed ENCLOSURE positions (respect the case); small ICs + all
# passives cluster near the nets they connect to. NOTE: SKiDL refs vs enclosure labels
# -- SKiDL assigns SW1=nav, SW2=power (SW3/SW4 = reset/boot); the enclosure GUIDES
# label nav "SW4" / power "SW3", so map explicitly.
REF_ANCHOR = {r: GU[r] for r in ("J1","J2","J4","J5","J6","U1","U2","U4","MK1") if r in GU}
REF_ANCHOR["J3"]  = J3_POS
REF_ANCHOR["SW1"] = GU.get("SW4")   # nav 5-way -> nav enclosure spot (below LCD).
# (Mechanical power switch removed -> soft-latch; SW2/SW3 = reset/boot, cluster by net.)

# load footprints up front so placement uses real sizes (no overlaps). Rotate the LCD
# header 90 deg so its 14-pin row runs HORIZONTAL (module mounts portrait, centred).
fp_objs = {}
for ref,(val,fpid) in comps.items():
    lib,name = fpid.split(":",1)
    libdir = os.path.join(HERE,"qurannode.pretty") if lib=="qurannode" else f"{FPDIR}/{lib}.pretty"
    fp = pcbnew.FootprintLoad(libdir, name)
    if fp is None: print("  !! missing fp", fpid); continue
    fp.SetReference(ref); fp.SetValue(val)
    if "PinHeader_1x14" in name: fp.SetOrientationDegrees(90)
    # Alps SKRH tips toward its body corners: turn it 45 deg so the A corner (pad 1)
    # points up the board and the four directions line up with the device.
    if "SKRHABE010" in name: fp.SetOrientationDegrees(-45)
    # openings must face the board edge: at rot 0 the DM3AT card exits +y and the
    # PJ31060 barrel exits -y — both INTO the board. 180 points them outward.
    if "microSD_HC_Hirose" in name or "Jack_3.5mm_PJ31060" in name:
        fp.SetOrientationDegrees(180)
    fp_objs[ref] = fp

def half_ext(fp):
    # use pad EDGES (position +/- size/2), not centres, so big-pad parts (inductor)
    # don't overlap; small margin is then enough -> keeps routing fast.
    ps=list(fp.Pads())
    xmin=min(pcbnew.ToMM(p.GetPosition().x)-pcbnew.ToMM(p.GetSize().x)/2 for p in ps)
    xmax=max(pcbnew.ToMM(p.GetPosition().x)+pcbnew.ToMM(p.GetSize().x)/2 for p in ps)
    ymin=min(pcbnew.ToMM(p.GetPosition().y)-pcbnew.ToMM(p.GetSize().y)/2 for p in ps)
    ymax=max(pcbnew.ToMM(p.GetPosition().y)+pcbnew.ToMM(p.GetSize().y)/2 for p in ps)
    return ((xmax-xmin)/2+0.5, (ymax-ymin)/2+0.5)

def occ_ext(fp):
    # occupancy footprint = pads UNION courtyard, symmetric about the origin, so
    # padless regions (the WROOM antenna end!) still block the grid — R27 ended up
    # UNDER the ESP32 module when occupancy came from pads alone.
    hw, hh = half_ext(fp)
    xm, ym = hw-0.5, hh-0.5
    try:
        cy = fp.GetCourtyard(pcbnew.F_CrtYd)
        if cy.OutlineCount():
            bb = cy.BBox()
            xm = max(xm, abs(pcbnew.ToMM(bb.GetLeft())), abs(pcbnew.ToMM(bb.GetRight())))
            ym = max(ym, abs(pcbnew.ToMM(bb.GetTop())), abs(pcbnew.ToMM(bb.GetBottom())))
    except Exception: pass
    return (xm+0.5, ym+0.5)

# ---------------------------------------------------------------- placement
# Three tiers, all collision-checked with real rectangles (pads U courtyard):
#   1. ANCHORS   -- enclosure-fixed parts (connectors, module, mic, nav) at their CAD spots
#   2. FIXED     -- second-tier ICs pinned by hand (regulator, P-FET, ESD, amp, buttons)
#   3. HINTED    -- every passive / small semi goes to the nearest free spot to the IC pad
#                   it serves (placement_hints.json from gen_netlist.py), rotated so its
#                   matching pad faces that pin.
# The previous "centroid of connected anchors" rule put the buck-boost inductor 60 mm
# from its IC and every decoupling cap in one clump -- DRC-clean but electrically broken.
import json
H = json.load(open(os.path.join(HERE, "placement_hints.json")))
TAG = H["tag"]
FIXED = {                       # tag -> pad-array centre (x, y), board mm
    "REG":   (43.0, 113.0),     # TPS63020 + L1 + caps cluster, right of the battery JST
    "QPWR":  (36.5, 105.5),     # soft-latch P-FET between J5 (cell) and the regulator
    "ESD":   (37.6, 145.6),     # USBLC6 beside the USB-C receptacle
    "AMP":   (53.5, 23.5),      # PAM8302A at the speaker connector J4
    "RST":   (53.95, 110.7),
    "BOOT":  (54.34, 119.6),
}
EDGE_M, GAP = 0.8, 0.3          # copper-to-board-edge margin, body-to-body gap

def geom(fp, rot):
    """(pads-centre offset from origin, bbox rel. to pads centre, {pad: offset}) at rot."""
    fp.SetPosition(pcbnew.VECTOR2I(0, 0)); fp.SetOrientationDegrees(rot)
    ps = list(fp.Pads())
    ex = [(pcbnew.ToMM(p.GetBoundingBox().GetLeft()), pcbnew.ToMM(p.GetBoundingBox().GetTop()),
           pcbnew.ToMM(p.GetBoundingBox().GetRight()), pcbnew.ToMM(p.GetBoundingBox().GetBottom())) for p in ps]
    cx = (min(pcbnew.ToMM(p.GetPosition().x) for p in ps) + max(pcbnew.ToMM(p.GetPosition().x) for p in ps)) / 2
    cy = (min(pcbnew.ToMM(p.GetPosition().y) for p in ps) + max(pcbnew.ToMM(p.GetPosition().y) for p in ps)) / 2
    x0, y0, x1, y1 = min(e[0] for e in ex), min(e[1] for e in ex), max(e[2] for e in ex), max(e[3] for e in ex)
    rects = []
    is_module = "ESP32" in str(fp.GetFPID().GetLibItemName())
    if not is_module:                       # (module courtyard = body U antenna keep-out; split below)
        try:
            fp.BuildCourtyardCaches(); cy_ = fp.GetCourtyard(pcbnew.F_CrtYd)
            if cy_.OutlineCount():
                bb = cy_.BBox()
                x0, y0 = min(x0, pcbnew.ToMM(bb.GetLeft())), min(y0, pcbnew.ToMM(bb.GetTop()))
                x1, y1 = max(x1, pcbnew.ToMM(bb.GetRight())), max(y1, pcbnew.ToMM(bb.GetBottom()))
        except Exception: pass
    rects.append((x0 - cx, y0 - cy, x1 - cx, y1 - cy))
    if is_module:                           # antenna keep-out rule area: nothing may sit in it
        for z in fp.Zones():
            bb = z.GetBoundingBox()
            rects.append((pcbnew.ToMM(bb.GetLeft()) - cx, pcbnew.ToMM(bb.GetTop()) - cy,
                          pcbnew.ToMM(bb.GetRight()) - cx, pcbnew.ToMM(bb.GetBottom()) - cy))
    pads = {}
    for p in ps:
        pads.setdefault(p.GetNumber(), (pcbnew.ToMM(p.GetPosition().x) - cx, pcbnew.ToMM(p.GetPosition().y) - cy))
    return rects, pads

occ = []                                    # placed rectangles (x0,y0,x1,y1)
def free(rects, x, y):
    for (a, b_, c, d) in rects:
        a, b_, c, d = a + x, b_ + y, c + x, d + y
        for (p, q, r_, s_) in occ:
            if a < r_ + GAP and c > p - GAP and b_ < s_ + GAP and d > q - GAP: return False
    return True
def inboard(rects, x, y):
    a, b_, c, d = rects[0]
    return a + x >= EDGE_M and c + x <= G.BW - EDGE_M and b_ + y >= EDGE_M and d + y <= G.BH - EDGE_M

pos, rot_of, padxy = {}, {}, {}             # ref -> centre, rotation, {pad: abs xy}
def commit(ref, x, y, rot):
    rects, pads = geom(fp_objs[ref], rot)
    if not free(rects, x, y): print(f"  !! {ref} overlaps an earlier part at ({x:.1f},{y:.1f})")
    occ.extend((a + x, b_ + y, c + x, d + y) for (a, b_, c, d) in rects)
    pos[ref], rot_of[ref] = (x, y), rot
    padxy[ref] = {n_: (px + x, py + y) for n_, (px, py) in pads.items()}

pin_net = {(ref, pin): nm for nm, nodes in nets.items() for ref, pin in nodes}
RAILS = {"GND", "+3V3", "VSYS", "VBAT", "VBUS"}

# tier 1: enclosure anchors (orientation was set at load: header 90, uSD/jack 180)
for ref, axy in REF_ANCHOR.items():
    if ref not in fp_objs or axy is None: continue
    fp = fp_objs[ref]; rot = fp.GetOrientationDegrees()
    hw, hh = half_ext(fp)
    x, y = clamp(*axy, hw, hh)
    rects, _ = geom(fp, rot)
    while not free(rects, x, y) and x < G.BW: x += 0.5     # e.g. the DAC slides right, off the jack
    commit(ref, x, y, rot)
# tier 2: hand-pinned ICs
for tag, (x, y) in FIXED.items():
    commit(TAG[tag], x, y, 0)
# tier 3: hinted parts, in priority order
STEP, REACH = 0.25, 14.0
for ref, tref, tpad in H["near"]:
    if ref in pos: continue
    tx, ty = padxy[tref][tpad]
    tnet = pin_net.get((tref, tpad))
    best = None
    for rot in (0, 90, 180, 270):
        rects, pads = geom(fp_objs[ref], rot)
        # the pad that must sit at the target: same net if the part touches it, else the
        # part's first non-rail pad, else its centre.
        mine = [pd for pd in pads if pin_net.get((ref, pd)) == tnet] or \
               [pd for pd in pads if pin_net.get((ref, pd)) not in RAILS]
        ox, oy = pads[mine[0]] if mine else (0.0, 0.0)
        n_ = int(REACH / STEP)
        for i in range(-n_, n_ + 1):
            for j in range(-n_, n_ + 1):
                x, y = tx + i * STEP, ty + j * STEP
                cost = math.hypot(x + ox - tx, y + oy - ty)
                if best is not None and cost >= best[0]: continue
                if inboard(rects, x, y) and free(rects, x, y): best = (cost, x, y, rot)
    if best is None:
        print(f"  !! no room for {ref} near {tref}.{tpad}"); best = (0, tx, ty, 0)
    commit(ref, best[1], best[2], best[3])
    if best[0] > 6: print(f"  ?? {ref} landed {best[0]:.1f} mm from {tref}.{tpad}")
missing = [r for r in comps if r not in pos and r in fp_objs]
if missing: sys.exit(f"unplaced parts (add a hint in gen_netlist.py): {missing}")
print(f"placed {len(pos)} parts (anchors + pinned ICs + pad-hinted passives)")

# ---------------------------------------------------------------- build board
board = pcbnew.NewBoard(OUT)
board.SetCopperLayerCount(4)
# JLCPCB-friendly design rules (so autoroute vias/tracks don't flag against defaults)
try:
    ds = board.GetDesignSettings()
    ds.m_ViasMinSize      = pcbnew.FromMM(0.3)
    ds.m_MinThroughDrill  = pcbnew.FromMM(0.2)
    ds.m_TrackMinWidth    = pcbnew.FromMM(0.15)
    ds.m_MinClearance     = pcbnew.FromMM(0.1)
    for attr,val in (("m_HoleClearance",0.15),("m_HoleToHoleMin",0.15),
                     ("m_CopperEdgeClearance",0.1),("m_MinThroughDrill",0.15)):
        if hasattr(ds,attr): setattr(ds,attr,pcbnew.FromMM(val))
except Exception as e:
    print("  (design-rule set skipped:", e, ")")
# outline
for (x1,y1),(x2,y2) in G.EDGES:
    s = pcbnew.PCB_SHAPE(board); s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(V(x1,y1)); s.SetEnd(V(x2,y2))
    s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1)); board.Add(s)
# LCD shield outline (55x97) on silk -- module sits above the board, glass up
lcd = pcbnew.PCB_SHAPE(board); lcd.SetShape(pcbnew.SHAPE_T_RECT)
lcd.SetStart(V(3.9,2)); lcd.SetEnd(V(58.9,99))
lcd.SetLayer(pcbnew.F_SilkS); lcd.SetWidth(mm(0.15)); board.Add(lcd)
def bare_holes(fp):
    """J3 is just a row of holes: the LCD module's own pin header solders straight in,
    nothing is fitted on the board. Drop the library footprint's header body (3D model,
    silk + fab drawing) and box the hole row instead. Courtyard stays (placement uses it)."""
    # read the pad geometry first: SWIG loses its types once items are removed
    ps = list(fp.Pads()); r = max(ps[0].GetSize().x, ps[0].GetSize().y) // 2 + mm(0.25)
    xs = [p.GetPosition().x for p in ps]; ys = [p.GetPosition().y for p in ps]
    x0, y0, x1, y1 = min(xs) - r, min(ys) - r, max(xs) + r, max(ys) + r
    box = pcbnew.PCB_SHAPE(fp); box.SetShape(pcbnew.SHAPE_T_RECT)
    box.SetStart(pcbnew.VECTOR2I(x0, y0)); box.SetEnd(pcbnew.VECTOR2I(x1, y1))
    box.SetLayer(pcbnew.F_SilkS); box.SetWidth(mm(0.12))
    old = [g for g in fp.GraphicalItems()
           if g.GetClass() == "PCB_SHAPE" and g.GetLayer() in (pcbnew.F_SilkS, pcbnew.F_Fab)]
    fp.Add(box)
    for g in old: fp.Remove(g)
    fp.Models().clear()

# place footprints so each part's pad-array CENTRE lands on its computed position
for ref, fp in fp_objs.items():
    fp.SetOrientationDegrees(rot_of[ref])
    fp.SetPosition(V(*pos[ref]))
    ps=list(fp.Pads()); xs=[p.GetPosition().x for p in ps]; ys=[p.GetPosition().y for p in ps]
    c=pcbnew.VECTOR2I((min(xs)+max(xs))//2, (min(ys)+max(ys))//2)
    fp.Move(pcbnew.VECTOR2I(V(*pos[ref]).x - c.x, V(*pos[ref]).y - c.y))
    board.Add(fp)
    try: fp.Reference().SetLayer(pcbnew.F_Fab)   # refs off silk -> no silk-over-copper
    except Exception: pass
# nets
netmap = {}
for nm in nets:
    ni = pcbnew.NETINFO_ITEM(board, nm); board.Add(ni); netmap[nm] = ni
assigned = 0
for nm, nodes in nets.items():
    for ref, pin in nodes:
        fp = fp_objs.get(ref)
        if not fp: continue
        for pad in fp.Pads():
            if pad.GetNumber() == pin:
                pad.SetNet(netmap[nm]); assigned += 1
print(f"assigned {assigned} pad-net connections")

# inner power planes: In1.Cu = GND, In2.Cu = +3V3, so every GND/3V3 pad vias to a
# solid plane and the router only has to do signals + VSYS/VBUS on the outer layers.
xs = [p for e in G.EDGES for p in (e[0][0], e[1][0])]
ys = [p for e in G.EDGES for p in (e[0][1], e[1][1])]
corners = [(min(xs),min(ys)),(max(xs),min(ys)),(max(xs),max(ys)),(min(xs),max(ys))]
for layer, netname in ((pcbnew.In1_Cu,"GND"), (pcbnew.In2_Cu,"+3V3")):
    z = pcbnew.ZONE(board); z.SetLayer(layer); z.SetNetCode(netmap[netname].GetNetCode())
    poly = z.Outline(); poly.NewOutline()
    for (x,y) in corners: poly.Append(mm(x), mm(y))
    # tight fill so the plane survives via fields (default 0.5/0.25 split the +3V3
    # plane into islands in the power corridor); 0.2/0.15 is within JLC 4-layer caps
    z.SetLocalClearance(mm(0.2)); z.SetMinThickness(mm(0.15))
    board.Add(z)
pcbnew.ZONE_FILLER(board).Fill(board.Zones())
print("added GND (In1) + 3V3 (In2) planes")

# last, after everything that walks pads (bare_holes upsets the SWIG type table)
for ref, fp in fp_objs.items():
    if "PinHeader_1x14" in comps[ref][1]: bare_holes(fp); break
pcbnew.SaveBoard(OUT, board)
print("saved", os.path.basename(OUT))
try:
    ok = pcbnew.ExportSpecctraDSN(board, DSN)
    print("DSN export:", ok, os.path.basename(DSN))
except TypeError:
    pcbnew.ExportSpecctraDSN(DSN)   # some builds take (filename) on the loaded board
    print("DSN export (1-arg):", os.path.basename(DSN))

# ---------------------------------------------------------------- routing rules (DSN)
# KiCad exports one 0.2 mm class with all four layers as signal layers. Two fixes the
# autorouter must be told about:
#   * POWER class, 0.4 mm: battery/USB/system rails, the buck-boost switch nodes and the
#     class-D outputs (0.4 still escapes the 0.5 mm-pitch VSON pads at 0.1 clearance).
#   * signals stay on F.Cu/B.Cu: FreeRouting used to run ~130 segments through the In1
#     GND / In2 +3V3 planes, slicing them into islands (hence the old heal_plane.py).
reg, amp = TAG["REG"], TAG["AMP"]
POWER = {"VBUS", "VBAT", "VSYS", "SPK_P", "SPK_N"}
POWER |= {nm for nm, nodes in nets.items() for ref, pin in nodes
          if (ref == reg and pin in ("6","7","8","9")) or (ref == amp and pin in ("5","8"))}
d = open(DSN).read()
m = re.search(r'\(class kicad_default (.*?)\n\s*\(circuit\s*\n\s*\(use_via ("[^"]+")\)\s*\n\s*\)\s*\n\s*\(rule.*?\n\s*\)\n\s*\)\n', d, re.S)
allnets = m.group(1).split(); via = m.group(2)
PLANES = {"GND", "+3V3"}                      # unrestricted: their pads via down to the planes
def cls(name, members, width, outer_only=True):
    lay = "        (use_layer F.Cu B.Cu)\n" if outer_only else ""
    return (f'    (class {name} {" ".join(members)}\n      (circuit\n        (use_via {via})\n'
            f'{lay}      )\n      (rule\n        (width {width})\n'
            f'        (clearance 150)\n      )\n    )\n')
d = d[:m.start()] + cls("kicad_default", [x for x in allnets if x not in POWER | PLANES], 200) \
                  + cls("power", [x for x in allnets if x in POWER], 400) \
                  + cls("planes", [x for x in allnets if x in PLANES], 250, outer_only=False) + d[m.end():]
open(DSN, "w").write(d)
print(f"DSN: power class (0.4 mm) = {sorted(POWER)}; signals restricted to F.Cu/B.Cu")
