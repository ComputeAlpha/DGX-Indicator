#!/usr/bin/env python3
"""Report GND pour fragments per layer: which GND pads / vias each contains (islands = no via)."""
import sys, pcbnew
b = pcbnew.LoadBoard(sys.argv[1]); mm = pcbnew.ToMM
g = b.GetNetsByName()['GND'].GetNetCode()
vias = [t for t in b.GetTracks() if t.GetClass() == 'PCB_VIA' and t.GetNetCode() == g]
pads = [(fp.GetReference(), p) for fp in b.GetFootprints() for p in fp.Pads() if p.GetNetCode() == g]
for z in b.Zones():
    if z.GetIsRuleArea() or z.GetNetCode() != g: continue
    lay = z.GetLayer(); ps = z.GetFilledPolysList(lay)
    for i in range(ps.OutlineCount()):
        o = ps.Outline(i)
        inside = lambda pt: o.PointInside(pt)
        vs = [v for v in vias if inside(v.GetPosition())]
        pd = [r + '.' + p.GetNumber() for r, p in pads if p.IsOnLayer(lay) and inside(p.GetPosition())]
        bb = o.BBox()
        if not vs:
            print(b.GetLayerName(lay), 'fragment', i, 'NO VIA', 'bbox', round(mm(bb.GetLeft()), 1), round(mm(bb.GetTop()), 1), round(mm(bb.GetRight()), 1), round(mm(bb.GetBottom()), 1), 'pads', pd)
        else:
            print(b.GetLayerName(lay), 'fragment', i, 'vias', len(vs), 'pads', len(pd))
