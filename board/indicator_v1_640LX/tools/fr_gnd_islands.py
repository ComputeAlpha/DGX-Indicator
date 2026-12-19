#!/usr/bin/env python3
"""Give every piece of a GND pour that has no via of its own one GND via (0.5/0.25):
in the top/bottom bezel (front copper free) or on a GND-strip lattice site."""
import sys, json, math, pcbnew
PCB = sys.argv[1]
LAY = json.load(open(PCB.replace('.kicad_pcb', '.layout.json')))
b = pcbnew.LoadBoard(PCB)
MM, TO = pcbnew.FromMM, pcbnew.ToMM
X0, Y0, P, NC, NR = LAY['X0'], LAY['Y0'], LAY['P'], LAY['NCOL'], LAY['NROW']
top, bot = LAY['top'], LAY['bot']
gnd = b.GetNetsByName()['GND'].GetNetCode()
fy1, fy2 = Y0 - 0.78 - 0.12, Y0 + (NR - 1) * P + 0.78 + 0.12     # front strips' outer edges + clearance
VD, CLR = 0.5, 0.2
lattice = set()
for c in range(NC - 1):
    if c == NC // 2 - 1:
        continue
    for k in range(2, NR, 2):
        lattice.add((round(X0 + c * P + P / 2, 3), round(Y0 + (k - 1) * P + P / 2, 3)))
obs = []
for t in b.GetTracks():
    if t.GetNetCode() == gnd:
        continue
    if t.GetClass() == 'PCB_VIA':
        c = t.GetPosition(); obs.append(('c', TO(c.x), TO(c.y), TO(t.GetWidth(pcbnew.F_Cu)) / 2, None))
    else:
        s, e = t.GetStart(), t.GetEnd(); obs.append(('s', TO(s.x), TO(s.y), TO(t.GetWidth()) / 2, (TO(e.x), TO(e.y))))
for fp in b.GetFootprints():
    for p in fp.Pads():
        if p.GetNetCode() != gnd:
            q = p.GetBoundingBox(); obs.append(('r', TO(q.GetLeft()), TO(q.GetTop()), 0, (TO(q.GetRight()), TO(q.GetBottom()))))
def segd(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay; L = dx * dx + dy * dy
    u = 0 if L == 0 else max(0, min(1, ((px - ax) * dx + (py - ay) * dy) / L))
    return math.hypot(px - ax - u * dx, py - ay - u * dy)
def clear(x, y):
    if y - VD / 2 < top + 0.25 or y + VD / 2 > bot - 0.25:
        return False
    for k, ax, ay, h, e in obs:
        if k == 'c':
            d = math.hypot(x - ax, y - ay)
        elif k == 's':
            d = segd(x, y, ax, ay, *e)
        else:
            d = math.hypot(max(ax - x, 0, x - e[0]), max(ay - y, 0, y - e[1]))
        if d < VD / 2 + h + CLR:
            return False
    return True
vias = [t.GetPosition() for t in b.GetTracks() if t.GetClass() == 'PCB_VIA' and t.GetNetCode() == gnd]
added = left_open = 0
for z in b.Zones():
    if z.GetNetCode() != gnd or z.GetIsRuleArea() or not z.IsOnLayer(pcbnew.B_Cu):
        continue
    fp = z.GetFilledPolysList(pcbnew.B_Cu)
    for i in range(fp.OutlineCount()):
        ol = fp.Outline(i)
        if any(ol.PointInside(v) for v in vias):
            continue
        bb = ol.BBox()
        x1, y1, x2, y2 = TO(bb.GetLeft()), TO(bb.GetTop()), TO(bb.GetRight()), TO(bb.GetBottom())
        cands = [(lx, ly) for lx, ly in lattice if x1 <= lx <= x2 and y1 <= ly <= y2]
        yy = y1
        while yy <= y2:
            if yy + VD / 2 + 0.12 < fy1 or yy - VD / 2 - 0.12 > fy2:
                xx = x1
                while xx <= x2:
                    cands.append((xx, yy)); xx += 0.1
            yy += 0.1
        done = False
        for x, y in cands:
            # the via must sit inside the piece with its whole pad
            if not all(ol.PointInside(pcbnew.VECTOR2I(MM(x + dx), MM(y + dy))) for dx, dy in
                       ((0, 0), (VD / 2, 0), (-VD / 2, 0), (0, VD / 2), (0, -VD / 2))):
                continue
            if clear(x, y):
                v = pcbnew.PCB_VIA(b); v.SetPosition(pcbnew.VECTOR2I(MM(x), MM(y)))
                v.SetWidth(MM(VD)); v.SetDrill(MM(0.25)); v.SetNetCode(gnd); b.Add(v)
                obs.append(('c', x, y, -1e9, None))    # placeholder: same net, no clearance needed
                vias.append(v.GetPosition()); added += 1; done = True
                break
        if not done:
            left_open += 1
            print('no room for a GND via in piece', [round(v, 2) for v in (x1, y1, x2, y2)])
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard(PCB, b, True)
print('GND pour pieces stitched:', added, '| left without via:', left_open)
