#!/usr/bin/env python3
"""Derive JLCPCB pick-and-place rotation + origin for every SMT part by fitting
JLCPCB's OWN library footprint (EasyEDA, fetched per LCSC number) onto the pads of the
placed KiCad footprint. Run with KiCad's bundled python, AFTER gen_assembly.py has
written the BOM, then re-run gen_assembly.py so the CPL picks the result up:

    python3 gen_assembly.py && $KPY jlc_orient.py && python3 gen_assembly.py

Why: JLCPCB's 0-degree orientation and part origin are those of their library
footprint, not KiCad's. KiCad's SOIC/TSSOP/SOT-23-6/LGA lands sit 90 deg off theirs,
SOT-23 180 deg, and connectors/modules have a different origin -- emitting the raw
KiCad rotation (what gen_assembly.py did before) mounts those parts turned.

Pads are matched by pad NUMBER where the numbering agrees, otherwise geometrically
(the jack: KiCad names pads T/R1/S, JLCPCB 1..6). The fit error is reported: a large
one means the land pattern does not match the part JLCPCB will place.

Output: fab/jlc_orient.json  {ref: {rot, x, y, kx, ky, krot}}  (CPL frame: Y up).
gen_assembly.py only applies an entry while (kx, ky, krot) still equal the board, so a
stale file can never rotate a part that has since moved.
"""
import os, sys, csv, json, math, subprocess
import pcbnew

HERE  = os.path.dirname(os.path.abspath(__file__))
CACHE = os.path.join(HERE, ".jlc_cache")
API   = "https://easyeda.com/api/products/{}/components?version=6.4.19.5"
# Library parts whose pad NUMBERS mean the opposite of ours (netlist: LED pad 1 = K).
# C2286 (KT-0603R) numbers the anode 1 in JLCPCB's symbol -> fit with pads swapped.
SWAP_12 = {"C2286"}
MAXFIT  = 0.6          # mm; beyond this the land pattern is suspect

def lib_part(lcsc):
    os.makedirs(CACHE, exist_ok=True)
    path = os.path.join(CACHE, lcsc + ".json")
    if not os.path.exists(path) or os.path.getsize(path) < 200:
        subprocess.run(["curl", "-s", "-m", "30", API.format(lcsc), "-o", path], check=True)
    r = json.load(open(path))["result"]
    pd = r["packageDetail"]["dataStr"]
    ox, oy, k = float(pd["head"]["x"]), float(pd["head"]["y"]), 0.254      # 10 mil units
    pads = []
    for sh in pd["shape"]:
        f = sh.split("~")
        if f[0] == "PAD": pads.append((f[8], (float(f[2]) - ox) * k, -(float(f[3]) - oy) * k))
    return pads

ANGLES = range(0, 360, 45)        # 45s: the nav switch sits diagonally

def rot(p, th):
    c, s = round(math.cos(math.radians(th)), 9), round(math.sin(math.radians(th)), 9)
    return (p[0] * c - p[1] * s, p[0] * s + p[1] * c)

def fit(E, B):
    """E, B: [(name, x, y)] -> (err, theta, tx, ty) placing E's origin on the board."""
    uniq = lambda L: {n for n in {n for n, _, _ in L} if sum(1 for m, _, _ in L if m == n) == 1}
    common = sorted(uniq(E) & uniq(B))
    best = None
    if len(common) >= 2:                                   # match by pad number
        e = {n: (x, y) for n, x, y in E}; b = {n: (x, y) for n, x, y in B}
        for th in ANGLES:
            re = {n: rot(e[n], th) for n in common}
            tx = sum(b[n][0] - re[n][0] for n in common) / len(common)
            ty = sum(b[n][1] - re[n][1] for n in common) / len(common)
            err = max(math.hypot(re[n][0] + tx - b[n][0], re[n][1] + ty - b[n][1]) for n in common)
            if best is None or err < best[0]: best = (err, th, tx, ty)
        if best[0] <= MAXFIT: return best
        best = None      # numbers disagree (uSD: detect/shield pads numbered differently)
    for th in ANGLES:                           # geometric: nearest-pad fit
        re = [rot((x, y), th) for _, x, y in E]
        for ex, ey in re:
            for _, bx, by in B:
                tx, ty = bx - ex, by - ey
                err = max(min(math.hypot(x + tx - qx, y + ty - qy) for _, qx, qy in B) for x, y in re)
                if best is None or err < best[0]: best = (err, th, tx, ty)
    return best

b = pcbnew.LoadBoard(os.path.join(HERE, "qurannode.kicad_pcb")); mm = pcbnew.ToMM
out, bad = {}, 0
for row in csv.DictReader(open(os.path.join(HERE, "fab", "qurannode-bom-jlc.csv"))):
    lcsc = row["LCSC Part #"]
    E = lib_part(lcsc)
    if lcsc in SWAP_12: E = [({"1": "2", "2": "1"}.get(n, n), x, y) for n, x, y in E]
    for ref in row["Designator"].split(","):
        fp = b.FindFootprintByReference(ref)
        B = [(p.GetNumber(), mm(p.GetPosition().x), -mm(p.GetPosition().y)) for p in fp.Pads() if p.GetNumber()]
        err, th, tx, ty = fit(E, B)
        kx, ky, kr = mm(fp.GetPosition().x), -mm(fp.GetPosition().y), fp.GetOrientationDegrees() % 360
        out[ref] = dict(rot=th, x=round(tx, 4), y=round(ty, 4), kx=round(kx, 4), ky=round(ky, 4), krot=round(kr))
        notes = []
        if (th - kr) % 360 and not (len(B) == 2 and (th - kr) % 180 == 0 and ref[0] != "D"):
            notes.append(f"rot {kr:.0f} -> {th}")
        if math.hypot(tx - kx, ty - ky) > 0.15: notes.append(f"origin {tx - kx:+.2f},{ty - ky:+.2f}")
        if err > MAXFIT: notes.append(f"!! LAND MISMATCH {err:.2f} mm"); bad += 1
        if notes: print(f"  {ref:5} {lcsc:9} {row['Comment']:16} fit {err:.2f} mm  " + "; ".join(notes))
json.dump(out, open(os.path.join(HERE, "fab", "jlc_orient.json"), "w"), indent=0, sort_keys=True)
print(f"jlc_orient: {len(out)} parts -> fab/jlc_orient.json" + (f"   ({bad} LAND MISMATCH!)" if bad else "   (all lands fit)"))
