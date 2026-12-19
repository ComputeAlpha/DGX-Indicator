#!/usr/bin/env python3
"""U4 (RP2354B) pin 62 (GND) sits between VREG_AVDD (61) and VREG_LX (63): tie it inward to
the exposed GND pad under the body before Freerouting (the usual QFN treatment).
usage: fr_u4_ep.py board.kicad_pcb"""
import sys, pcbnew
PCB = sys.argv[1]
b = pcbnew.LoadBoard(PCB)
MM, T = pcbnew.FromMM, pcbnew.ToMM
u4 = b.FindFootprintByReference('U4')
pads = {p.GetNumber(): p for p in u4.Pads()}
p62, ep = pads['62'], pads['81']
assert p62.GetNetname() == 'GND' and ep.GetNetname() == 'GND'
x, y = T(p62.GetPosition().x), T(p62.GetPosition().y)
e = ep.GetBoundingBox()
ex1, ey2 = T(e.GetLeft()), T(e.GetBottom())
assert ex1 > x + 2 and ey2 < y, (x, y, ex1, ey2)          # left-side pin below the EP, as placed
pts = [(x, y), (x + 0.85, y), (ex1 + 0.2, ey2 - 0.2)]
for a, c in zip(pts, pts[1:]):
    t = pcbnew.PCB_TRACK(b)
    t.SetLayer(pcbnew.B_Cu); t.SetNetCode(p62.GetNetCode()); t.SetWidth(MM(0.2))
    t.SetStart(pcbnew.VECTOR2I(MM(a[0]), MM(a[1]))); t.SetEnd(pcbnew.VECTOR2I(MM(c[0]), MM(c[1])))
    t.SetLocked(True); b.Add(t)
pcbnew.SaveBoard(PCB, b, True)
print('U4 pin 62 tied to the EP')
