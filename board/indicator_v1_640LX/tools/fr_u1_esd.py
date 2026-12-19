#!/usr/bin/env python3
"""Pre-route the USBLC6-2SC6 (U1) before Freerouting.

Its middle pins (5 = VBUS, 2 = GND) sit between the two I/O pairs (1-6, 3-4), so on one
layer they are always boxed in.  place_back.py puts the middle row on a GND lattice row;
here each middle pin gets a short stub to a lattice via (VBUS_CONN then continues on In1),
and each I/O pair is tied under the body, so D+/D- may attach from either side.
usage: fr_u1_esd.py board.kicad_pcb
"""
import sys, pcbnew
PCB = sys.argv[1]
b = pcbnew.LoadBoard(PCB)
MM, T = pcbnew.FromMM, pcbnew.ToMM
u1 = b.FindFootprintByReference('U1')
pads = {p.GetNumber(): p for p in u1.Pads()}
xy = {n: (T(p.GetPosition().x), T(p.GetPosition().y)) for n, p in pads.items()}
assert pads['5'].GetNetname().endswith('VBUS_CONN') and pads['2'].GetNetname() == 'GND'
VV, VG = (169.6, 105.6), (174.4, 105.6)          # GND-strip lattice sites on the middle pin row
assert abs(xy['5'][1] - 105.6) < 0.01 and xy['5'][0] < xy['2'][0], xy   # placement as designed

def seg(a, c, net, w, layer=pcbnew.B_Cu):
    t = pcbnew.PCB_TRACK(b)
    t.SetLayer(layer); t.SetNetCode(net); t.SetWidth(MM(w))
    t.SetStart(pcbnew.VECTOR2I(MM(a[0]), MM(a[1]))); t.SetEnd(pcbnew.VECTOR2I(MM(c[0]), MM(c[1])))
    t.SetLocked(True); b.Add(t)

def via(at, net, d, dr):
    v = pcbnew.PCB_VIA(b)
    v.SetPosition(pcbnew.VECTOR2I(MM(at[0]), MM(at[1])))
    v.SetWidth(MM(d)); v.SetDrill(MM(dr)); v.SetNetCode(net)
    v.SetLocked(True); b.Add(v)

seg(xy['6'], xy['1'], pads['6'].GetNetCode(), 0.15)      # I/O1 under the body
seg(xy['4'], xy['3'], pads['4'].GetNetCode(), 0.15)      # I/O2 under the body
seg(xy['5'], VV, pads['5'].GetNetCode(), 0.3)
seg(xy['2'], VG, pads['2'].GetNetCode(), 0.3)
via(VV, pads['5'].GetNetCode(), 0.6, 0.3)
via(VG, pads['2'].GetNetCode(), 0.6, 0.3)
# VBUS_CONN on to the TVS/fuse side: 0.2 mm on In1 between the via rows (the Power-class
# 0.5 mm width Freerouting would use does not fit the In1 corridor), down into the
# VBUS_CONN pour next to D1 at the GND-strip site (180.8, 108.8)
vc = pads['5'].GetNetCode()
d1 = [p for p in b.FindFootprintByReference('D1').Pads() if p.GetNetCode() == vc][0]
VD = (180.8, 108.8)
path = [VV, (VV[0] + 0.8, 106.4), (VD[0] - 0.8, 106.4), (VD[0], 107.2), VD]
for a, c in zip(path, path[1:]):
    seg(a, c, vc, 0.2, pcbnew.In1_Cu)
via(VD, vc, 0.6, 0.3)
seg(VD, (T(d1.GetPosition().x), T(d1.GetPosition().y)), vc, 0.3)
pcbnew.SaveBoard(PCB, b, True)
print('U1 pre-routed: VBUS via', VV, '-> In1 ->', VD, '| GND via', VG)
