#!/usr/bin/env python3
"""Prepare the board for Freerouting and export the Specctra DSN.

 - existing tracks/vias (LED field, power stubs) are locked -> fixed in Freerouting
 - the 3 A pours get a fixed full-width spine track, so nothing cuts through them
 - In1/In2 planes are removed while routing (Freerouting treats a foreign plane as a
   via obstacle); In1 keep-outs where it must stay solid GND; fr_finish.py restores both
 - no new vias over the LED field: every new via lands in the top/bottom bezels
 - DSN post-processing: route only on In1/B.Cu (use_layer), +5V not routed (its pads
   already have lattice vias), LED pins taken out of GND (they use the front strips)
"""
import sys, os, json, re, pcbnew
PCB, DSN = sys.argv[1], sys.argv[2]
LAY = json.load(open(PCB.replace('.kicad_pcb', '.layout.json')))
b = pcbnew.LoadBoard(PCB)
MM = pcbnew.FromMM
X0, Y0, P, NR = LAY['X0'], LAY['Y0'], LAY['P'], LAY['NROW']
left, right, top, bot = LAY['left'], LAY['right'], LAY['top'], LAY['bot']
I1_X0 = 140.0

def rect(x1, y1, x2, y2):
    return [(x1, y1), (x2, y1), (x2, y2), (x1, y2)]

# everything that is read from the board comes first (SWIG wrappers misbehave after Remove)
pe = [fp for fp in b.GetFootprints() if fp.GetReference() in ('J1', 'F1', 'U2')]   # the 3 A path (D1, the TVS, carries no current)
px1 = min(pcbnew.ToMM(fp.GetBoundingBox(False).GetLeft()) for fp in pe) - 0.5
px2 = max(pcbnew.ToMM(fp.GetBoundingBox(False).GetRight()) for fp in pe) + 0.5
py1 = min(pcbnew.ToMM(fp.GetBoundingBox(False).GetTop()) for fp in pe) - 0.5   # In1 stays solid only under the power parts
leds = {fp.GetReference() for fp in b.GetFootprints() if not fp.IsFlipped()}
planes = [z for z in b.Zones() if not z.GetIsRuleArea() and z.GetLayer() in (pcbnew.In1_Cu, pcbnew.In2_Cu)]
pours = []
for z in b.Zones():
    if not z.GetIsRuleArea() and z.GetLayer() == pcbnew.B_Cu and z.GetAssignedPriority() >= 10:
        bb = z.GetBoundingBox()
        pours.append((z.GetNetCode(), *(pcbnew.ToMM(v) for v in (bb.GetLeft(), bb.GetTop(), bb.GetRight(), bb.GetBottom()))))
padboxes = []      # (net, x1, y1, x2, y2) of every back pad
for fp in b.GetFootprints():
    if fp.IsFlipped():
        for p in fp.Pads():
            bb = p.GetBoundingBox()
            padboxes.append((p.GetNetCode(), *(pcbnew.ToMM(v) for v in (bb.GetLeft(), bb.GetTop(), bb.GetRight(), bb.GetBottom()))))
via_xy = []
for t in b.GetTracks():
    t.SetLocked(True)
    if t.GetClass() != 'PCB_VIA' and t.GetLayer() == pcbnew.B_Cu:      # pre-routed tracks: spines keep off them too
        bb = t.GetBoundingBox()
        padboxes.append((t.GetNetCode(), *(pcbnew.ToMM(v) for v in (bb.GetLeft(), bb.GetTop(), bb.GetRight(), bb.GetBottom()))))
    if t.GetClass() == 'PCB_VIA':
        via_xy.append((pcbnew.ToMM(t.GetPosition().x), pcbnew.ToMM(t.GetPosition().y)))

SP_CLR = 0.2
def spine(net, zx1, zy1, zx2, zy2):
    """tracks along the pour's long axis, split around / narrowed by foreign pads"""
    horiz = zx2 - zx1 >= zy2 - zy1
    a1, a2, c1, c2 = (zx1, zx2, zy1, zy2) if horiz else (zy1, zy2, zx1, zx2)
    cm, half = (c1 + c2) / 2, (c2 - c1) / 2
    cuts = []
    for pn, x1, y1, x2, y2 in padboxes:
        if pn == net:
            continue
        pa1, pa2, pc1, pc2 = (x1, x2, y1, y2) if horiz else (y1, y2, x1, x2)
        if pa2 < a1 - SP_CLR or pa1 > a2 + SP_CLR or pc2 < c1 - SP_CLR or pc1 > c2 + SP_CLR:
            continue
        room = max(pc1 - cm, cm - pc2) - SP_CLR        # distance from the centre line to the pad
        if room >= 0.15:
            half = min(half, room)
        else:
            cuts.append((pa1 - SP_CLR, pa2 + SP_CLR))
    segs, s0 = [], a1
    for u1, u2 in sorted(cuts):
        if u1 > s0:
            segs.append((s0, u1))
        s0 = max(s0, u2)
    if s0 < a2:
        segs.append((s0, a2))
    w = 2 * half
    n = 0
    for u1, u2 in segs:
        if u2 - u1 < w:
            continue
        t = pcbnew.PCB_TRACK(b); t.SetLayer(pcbnew.B_Cu); t.SetNetCode(net); t.SetWidth(MM(w))
        p1, p2 = ((u1 + w / 2, cm), (u2 - w / 2, cm)) if horiz else ((cm, u1 + w / 2), (cm, u2 - w / 2))
        t.SetStart(pcbnew.VECTOR2I(MM(p1[0]), MM(p1[1]))); t.SetEnd(pcbnew.VECTOR2I(MM(p2[0]), MM(p2[1])))
        t.SetLocked(True); b.Add(t); n += 1
    return n

nspine = 0 if os.environ.get('FR_PASS2') else sum(spine(*p_) for p_ in pours)   # pass 2: spines already on the board

def rule_area(layers, pts, tracks, vias, name):
    r = pcbnew.ZONE(b)
    r.SetIsRuleArea(True)
    ls = pcbnew.LSET()
    for l in layers:
        ls.AddLayer(l)
    r.SetLayerSet(ls)
    o = r.Outline(); o.NewOutline()
    for x, y in pts:
        o.Append(MM(x), MM(y))
    r.SetDoNotAllowTracks(not tracks); r.SetDoNotAllowVias(not vias)
    r.SetDoNotAllowPads(False); r.SetDoNotAllowFootprints(False); r.SetDoNotAllowZoneFills(False)
    r.SetZoneName(name)
    b.Add(r)

rule_area([pcbnew.In1_Cu], rect(left, top, I1_X0, bot), tracks=False, vias=True, name='FR_TMP_I1A')
rule_area([pcbnew.In1_Cu], rect(px1, py1, px2, bot), tracks=False, vias=True, name='FR_TMP_I1B')
fy1, fy2 = Y0 - 0.95, Y0 + (NR - 1) * P + 0.95
FLD = [pcbnew.F_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.B_Cu]
# signal vias may only land on free GND-strip lattice sites (between 4 LEDs; the cut GND strip
# pieces are re-fed by the post stage).  The field keep-out is tiled around 0.56 mm windows there,
# so a 0.5 mm via fits only centred on a site.
NC = LAY.get('NCOL', 80)
HW = 0.40   # window 0.8: 0.5 via + 0.12 keep-out clearance each side
srows = [Y0 + (k - 1) * P + P / 2 for k in (2, 4, 6)]    # interior GND strips only: a via would sever the thin edge strips
def win_ok(x, y):
    if x < I1_X0 + 0.5 or (px1 - 0.3 <= x <= px2 + 0.3 and y > py1 - 0.4):
        return False
    return all(abs(vx - x) > 0.3 or abs(vy - y) > 0.3 for vx, vy in via_xy)
nwin, ycur = 0, fy1
for sy in srows:
    xs = [X0 + c * P + P / 2 for c in range(NC - 1) if c != NC // 2 - 1]
    xs = [x for x in xs if win_ok(x, sy)]
    if not xs:
        continue
    rule_area(FLD, rect(left, ycur, right, sy - HW), tracks=True, vias=False, name='FR_TMP_FIELD')
    xc = left
    for x in xs:
        rule_area(FLD, rect(xc, sy - HW, x - HW, sy + HW), tracks=True, vias=False, name='FR_TMP_FIELD')
        xc = x + HW
    rule_area(FLD, rect(xc, sy - HW, right, sy + HW), tracks=True, vias=False, name='FR_TMP_FIELD')
    ycur, nwin = sy + HW, nwin + len(xs)
rule_area(FLD, rect(left, ycur, right, fy2), tracks=True, vias=False, name='FR_TMP_FIELD')

for z in planes:
    b.Remove(z)
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard(PCB, b, True)
ok = pcbnew.ExportSpecctraDSN(b, DSN)

txt = open(DSN).read()
def strip_leds(m):
    keep = [p for p in m.group(2).split() if p.rsplit('-', 1)[0] not in leds]
    return m.group(1) + '\n        '.join(' '.join(keep[i:i + 10]) for i in range(0, len(keep), 10)) + m.group(3)
txt = re.sub(r'(\(net GND\s*\(pins )([^)]*)(\))', strip_leds, txt)
txt = re.sub(r'\(net \+5V\s*\(pins [^)]*\)\s*\)', '', txt, count=1)
txt = txt.replace('(clearance 100)', '(clearance 120)')     # KiCad power class needs 0.12 to +5V pads
txt = txt.replace('      (circuit\n', '      (circuit\n        (use_layer In1.Cu B.Cu)\n')
open(DSN, 'w').write(txt)
print('DSN', DSN, ok, '| pour spine tracks', nspine, '| site via windows', nwin, '| field y', round(fy1, 2), '..', round(fy2, 2),
      '| In1 kept clear x <', I1_X0, 'and', round(px1, 1), '..', round(px2, 1), 'below y', round(py1, 2))
