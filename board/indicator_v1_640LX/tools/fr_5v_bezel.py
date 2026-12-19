#!/usr/bin/env python3
"""Widen the U2 VOUT (+5V) pour on B.Cu down into the bottom bezel and stitch it to the
In2 +5V plane with 0.6/0.3 vias placed in the bezel (front copper is empty there)."""
import sys, json, math, pcbnew
PCB = sys.argv[1]
LAY = json.load(open(PCB.replace('.kicad_pcb', '.layout.json')))
b = pcbnew.LoadBoard(PCB)
MM, TO = pcbnew.FromMM, pcbnew.ToMM
bot = LAY['bot']; Y0, P, NR = LAY['Y0'], LAY['P'], LAY['NROW']
v5 = b.GetNetsByName()['+5V'].GetNetCode()
CLR, VD, EDGE = 0.2, 0.6, 0.25
field_bot = Y0 + (NR - 1) * P + 0.78          # bottom GND edge strip on F.Cu ends here
z5 = [z for z in b.Zones() if not z.GetIsRuleArea() and z.GetLayer() == pcbnew.B_Cu
      and z.GetNetCode() == v5 and z.GetAssignedPriority() == 10][0]
bb = z5.GetBoundingBox()
x1, y1, x2, y2 = TO(bb.GetLeft()), TO(bb.GetTop()), TO(bb.GetRight()), TO(bb.GetBottom())
ny2 = bot - EDGE
# obstacles of other nets: (kind, geometry, half-width)
obs = []
for t in b.GetTracks():
    if t.GetNetCode() == v5:
        continue
    if t.GetClass() == 'PCB_VIA':
        c = t.GetPosition(); obs.append(('c', TO(c.x), TO(c.y), TO(t.GetWidth(pcbnew.F_Cu)) / 2, None))
    elif t.GetLayer() in (pcbnew.B_Cu, pcbnew.In1_Cu, pcbnew.F_Cu):
        s, e = t.GetStart(), t.GetEnd(); obs.append(('s', TO(s.x), TO(s.y), TO(t.GetWidth()) / 2, (TO(e.x), TO(e.y))))
padobs = []
for fp in b.GetFootprints():
    for p in fp.Pads():
        if p.GetNetCode() != v5:
            q = p.GetBoundingBox(); padobs.append((TO(q.GetLeft()), TO(q.GetTop()), TO(q.GetRight()), TO(q.GetBottom())))
def segd(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay; L = dx * dx + dy * dy
    u = 0 if L == 0 else max(0, min(1, ((px - ax) * dx + (py - ay) * dy) / L))
    return math.hypot(px - ax - u * dx, py - ay - u * dy)
def clear(x, y, r, margin):
    for k, ax, ay, h, e in obs:
        d = math.hypot(x - ax, y - ay) if k == 'c' else segd(x, y, ax, ay, *e)
        if d < r + h + margin:
            return False
    for a, c, d_, e in padobs:
        dx = max(a - x, 0, x - d_); dy = max(c - y, 0, y - e)
        if math.hypot(dx, dy) < r + margin:
            return False
    return True
# bezel extension of the pour (a separate zone of the same net; the fill clears foreign copper)
ok_ext = ny2 - y2 > 0.5
if ok_ext:
    newz = pcbnew.ZONE(b); newz.SetLayer(pcbnew.B_Cu); newz.SetNetCode(v5)
    oo = newz.Outline(); oo.NewOutline()
    for x, y in ((x1, y2), (x2, y2), (x2, ny2), (x1, ny2)):
        oo.Append(MM(x), MM(y))
    newz.SetLocalClearance(MM(0.15)); newz.SetMinThickness(MM(0.2)); newz.SetAssignedPriority(11)  # above the VOUT pour it overlaps by a hair
    newz.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL); b.Add(newz)
nv = 0
ymin = field_bot + 0.12 + VD / 2 + 0.05
for y in (ymin, ymin + 0.9):
    if y + VD / 2 > ny2:
        continue
    x = x1 + VD / 2 + 0.05
    while x <= x2 - VD / 2:
        if clear(x, y, VD / 2, CLR):
            v = pcbnew.PCB_VIA(b); v.SetPosition(pcbnew.VECTOR2I(MM(x), MM(y)))
            v.SetWidth(MM(VD)); v.SetDrill(MM(0.3)); v.SetNetCode(v5); b.Add(v)
            obs.append(('c', x, y, VD / 2, None)); nv += 1
        x += 0.85
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard(PCB, b, True)
print('+5V pour extended into bezel:', ok_ext, '| bezel vias', nv, '| pour', [round(v, 2) for v in (x1, y1, x2, ny2 if ok_ext else y2)])
