#!/usr/bin/env python3
"""Pipeline step (e2), run AFTER finalize.py: finish the TPS63020 (VSON-14, 0.5 mm
pitch) pad escapes that FreeRouting leaves open.

FR reliably routes ONE pad of each multi-pin node (VOUT 4-5, L2 6-7, L1 8-9, VIN
10-11-12) and then cannot fit its class-width track onto the neighbour 0.5 mm away,
and it will not run a GND signal pin into the exposed pad. Both are the standard
hand-layout moves, done here geometrically (no hard-coded coordinates, so this
survives re-placement / re-routing):

  * same-net pads that are adjacent in a pad column are bridged pad-centre to
    pad-centre with a pad-width track;
  * GND signal pads get a straight stub into the GND exposed pad.

(The old version of this step bridged +3V3 plane islands at fixed coordinates; the
planes are solid now that signals are kept off In1/In2 -- see build_board.py.)
Verify with kicad-cli DRC afterwards: expect 0 unconnected.
"""
import os, json, pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
PCB  = os.path.join(HERE, "qurannode.kicad_pcb")
REG  = json.load(open(os.path.join(HERE, "placement_hints.json")))["tag"]["REG"]
W    = 0.25                                   # just under the 0.27 mm pad width

b  = pcbnew.LoadBoard(PCB)
fp = b.FindFootprintByReference(REG)
smd = [p for p in fp.Pads() if p.GetAttribute() == pcbnew.PAD_ATTRIB_SMD]
ep  = max(smd, key=lambda p: p.GetSize().x * p.GetSize().y)          # exposed pad
pins = [p for p in smd if p is not ep]

def track(a, c, net):
    t = pcbnew.PCB_TRACK(b)
    t.SetStart(pcbnew.VECTOR2I(a[0], a[1])); t.SetEnd(pcbnew.VECTOR2I(c[0], c[1]))
    t.SetWidth(pcbnew.FromMM(W)); t.SetLayer(pcbnew.F_Cu); t.SetNetCode(net)
    b.Add(t)

added = 0
pitch = pcbnew.FromMM(0.5)
for p in pins:
    pp = p.GetPosition()
    for q in pins:
        qp = q.GetPosition()
        # the next pad down the same column, same net
        if p.GetNetCode() == q.GetNetCode() and pp.x == qp.x and 0 < qp.y - pp.y <= pitch * 1.1:
            track((pp.x, pp.y), (qp.x, qp.y), p.GetNetCode()); added += 1
    if p.GetNetCode() == ep.GetNetCode():                             # GND pin -> exposed pad
        ex = ep.GetPosition().x + (1 if pp.x > ep.GetPosition().x else -1) * ep.GetSize().x // 4
        track((pp.x, pp.y), (ex, pp.y), p.GetNetCode()); added += 1

pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard(PCB, b)
print(f"heal_plane: added {added} pad-escape tracks on {REG}; run kicad-cli DRC to confirm 0 unconnected")
