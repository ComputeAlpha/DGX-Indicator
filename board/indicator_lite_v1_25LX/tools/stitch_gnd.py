#!/usr/bin/env python3
"""Add GND stitching vias (front pour <-> back pour) on a grid wherever both layers are free,
outside the front LED band; then refill the pours.
usage: stitch_gnd.py board.kicad_pcb [pitch_mm]"""
import sys, json, math, pcbnew
PCB = sys.argv[1]
PITCH = float(sys.argv[2]) if len(sys.argv) > 2 else 2.5
LAY = json.load(open(PCB.replace('.kicad_pcb', '.layout.json')))
b = pcbnew.LoadBoard(PCB)
mm, MM = pcbnew.ToMM, pcbnew.FromMM
gnd = b.GetNetsByName()['GND']
gcode = gnd.GetNetCode()
D, DR, CLR, EDGE = 0.6, 0.3, 0.2, 0.6
segs, circles, boxes = [], [], []          # obstacles of other nets / any via
for t in b.GetTracks():
    if t.GetClass() == 'PCB_VIA':
        circles.append((mm(t.GetPosition().x), mm(t.GetPosition().y), mm(t.GetWidth(pcbnew.F_Cu)) / 2, t.GetNetCode()))
    elif t.GetNetCode() != gcode:
        segs.append((mm(t.GetStart().x), mm(t.GetStart().y), mm(t.GetEnd().x), mm(t.GetEnd().y), mm(t.GetWidth()) / 2))
for fp in b.GetFootprints():
    for p in fp.Pads():
        bb = p.GetBoundingBox()
        boxes.append((mm(bb.GetLeft()), mm(bb.GetTop()), mm(bb.GetRight()), mm(bb.GetBottom()), p.GetNetCode()))
def dseg(px, py, x1, y1, x2, y2):
    dx, dy = x2 - x1, y2 - y1; L2 = dx * dx + dy * dy
    u = 0 if L2 == 0 else max(0, min(1, ((px - x1) * dx + (py - y1) * dy) / L2))
    return math.hypot(px - x1 - u * dx, py - y1 - u * dy)
bx1, by1, bx2, by2 = LAY['BAND']
def ok(x, y):
    if bx1 - 0.6 < x < bx2 + 0.6 and by1 - 0.4 < y < by2 + 0.4:
        return False
    if not (LAY['LEFT'] + EDGE <= x <= LAY['RIGHT'] - EDGE and LAY['TOP'] + EDGE <= y <= LAY['BOT'] - EDGE):
        return False
    r = D / 2
    for x1, y1, x2, y2, w in segs:
        if dseg(x, y, x1, y1, x2, y2) < r + w + CLR:
            return False
    for cx, cy, cr, n in circles:
        if math.hypot(x - cx, y - cy) < r + cr + (CLR if n != gcode else 0.25) + (PITCH - 0.8 if n == gcode else 0):
            return False
    for l, t, rr, bt, n in boxes:
        m = r + (CLR if n != gcode else 0.25)
        if l - m < x < rr + m and t - m < y < bt + m:
            return False
    return True
added = 0
y = LAY['TOP'] + EDGE
while y <= LAY['BOT'] - EDGE:
    x = LAY['LEFT'] + EDGE
    while x <= LAY['RIGHT'] - EDGE:
        if ok(x, y):
            v = pcbnew.PCB_VIA(b); v.SetPosition(pcbnew.VECTOR2I(MM(x), MM(y)))
            v.SetViaType(pcbnew.VIATYPE_THROUGH); v.SetWidth(MM(D)); v.SetDrill(MM(DR)); v.SetNet(gnd)
            b.Add(v); circles.append((x, y, D / 2, gcode)); added += 1
        x += 0.25
    y += 0.25
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard(PCB, b, True)
print('stitching vias added', added)
