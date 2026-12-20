#!/usr/bin/env python3
"""Post-route cleanup: widen sub-minimum tracks, drop dangling vias (given as x,y list),
debug-pad labels on B.SilkS, hide crowded refs."""
import sys, json, pcbnew
PCB = sys.argv[1]; DANGLING = json.loads(sys.argv[2]) if len(sys.argv) > 2 else []
b = pcbnew.LoadBoard(PCB); MM, mm = pcbnew.FromMM, pcbnew.ToMM
rm = []
nw = 0
for t in b.GetTracks():
    if t.GetClass() == 'PCB_TRACK' and t.GetWidth() < MM(0.127):
        t.SetWidth(MM(0.127)); nw += 1
    if t.GetClass() == 'PCB_VIA':
        x, y = mm(t.GetPosition().x), mm(t.GetPosition().y)
        if any(abs(x - a) < 0.01 and abs(y - c) < 0.01 for a, c in DANGLING):
            rm.append(t)
LBL = {'TP1': 'CLK', 'TP2': 'DIO', 'TP3': 'RUN', 'TP4': 'BOOT', 'TP5': 'TX', 'TP6': 'RX', 'TP7': 'GND'}
for fp in b.GetFootprints():
    ref = fp.GetReference()
    if ref in LBL:
        fp.SetValue(LBL[ref])
        fp.Reference().SetVisible(False)
        v = fp.Value(); v.SetVisible(True); v.SetLayer(pcbnew.B_SilkS)
        v.SetTextAngleDegrees(90); v.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_RIGHT)
        v.SetTextSize(pcbnew.VECTOR2I(MM(0.8), MM(0.8))); v.SetTextThickness(MM(0.12))
        p = fp.GetPosition(); v.SetPosition(pcbnew.VECTOR2I(p.x, p.y - MM(1.3)))
    elif fp.IsFlipped() and ref[0] in 'CRL':
        fp.Reference().SetVisible(False)
for t in rm:
    b.Remove(t)
pcbnew.SaveBoard(PCB, b, True)
print('widened', nw, 'removed vias', len(rm))
