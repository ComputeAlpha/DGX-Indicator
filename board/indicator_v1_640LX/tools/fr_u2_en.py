#!/usr/bin/env python3
"""Pre-route the TPS22965 (U2) ON pin before Freerouting.

ON (pin 3) sits between VIN (1, 2) and VBIAS (4, also VBUS), all on one side of the
package and covered by the VBUS pour.  On a single layer any ON escape cuts VBIAS off,
so:
  - ON leaves pin 3 to the left and runs up the gap between F1 and U2 to R3 (pull-down)
  - VBIAS (microamps) is bridged under it: pin 4 -> VBUS via on a GND-strip lattice site
    -> short In1 track -> VBUS via on the next site, on F1's VBUS pad side
The 3 A path F1 -> pins 1/2 stays untouched below the ON track.
usage: fr_u2_en.py board.kicad_pcb
"""
import sys, pcbnew
PCB = sys.argv[1]
b = pcbnew.LoadBoard(PCB)
MM, T = pcbnew.FromMM, pcbnew.ToMM
fps = {f.GetReference(): f for f in b.GetFootprints()}

def pad(ref, num):
    p = [p for p in fps[ref].Pads() if p.GetNumber() == num][0]
    return p, T(p.GetPosition().x), T(p.GetPosition().y)

p3, x3, y3 = pad('U2', '3')
p4, x4, y4 = pad('U2', '4')
pf, _, _ = pad('F1', '2')
en = p3.GetNetCode()
vbus = p4.GetNetCode()
assert p3.GetNetname() == '/LED_PWR_EN' and p4.GetNetname() == 'VBUS' and pf.GetNetname() == 'VBUS'
r3 = [p for p in fps['R3'].Pads() if p.GetNetCode() == en][0]
xr, yr = T(r3.GetPosition().x), T(r3.GetPosition().y)
f1r = T(pf.GetBoundingBox().GetRight())
f1t = T(pf.GetBoundingBox().GetTop())

xe = f1r + 0.12 + 0.075 + 0.04                 # ON track: Power-class clearance to F1's pad
VA, VB = (187.2, 108.8), (185.6, 108.8)          # GND-strip lattice sites (between 4 LEDs)
assert abs(x3 - 187.575) < 0.05 and abs(y3 - 110.355) < 0.05, (x3, y3)   # placement as designed

def seg(layer, net, a, c, w):
    t = pcbnew.PCB_TRACK(b)
    t.SetLayer(layer); t.SetNetCode(net); t.SetWidth(MM(w))
    t.SetStart(pcbnew.VECTOR2I(MM(a[0]), MM(a[1]))); t.SetEnd(pcbnew.VECTOR2I(MM(c[0]), MM(c[1])))
    t.SetLocked(True)
    b.Add(t)

def via(net, xy, d=0.5, drill=0.25):
    v = pcbnew.PCB_VIA(b)
    v.SetPosition(pcbnew.VECTOR2I(MM(xy[0]), MM(xy[1])))
    v.SetWidth(MM(d)); v.SetDrill(MM(drill)); v.SetNetCode(net)
    v.SetLocked(True)
    b.Add(v)

ON = [(x3, y3), (xe, y3), (xe, f1t - 0.3), (xr, yr)]
for a, c in zip(ON, ON[1:]):
    seg(pcbnew.B_Cu, en, a, c, 0.15)
via(vbus, VA); via(vbus, VB)
seg(pcbnew.B_Cu, vbus, (x4, y4), VA, 0.15)
seg(pcbnew.In1_Cu, vbus, VA, VB, 0.2)
seg(pcbnew.B_Cu, vbus, VB, (VB[0] + 0.3, f1t + 0.2), 0.3)     # into F1's VBUS pad
pcbnew.SaveBoard(PCB, b, True)
print('U2 ON pre-routed: x', round(xe, 2), '| VBIAS bridge vias', VA, VB)
