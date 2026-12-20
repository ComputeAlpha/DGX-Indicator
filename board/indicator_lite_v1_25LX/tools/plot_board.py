#!/usr/bin/env python3
"""Quick PNG plot of the board (PIL): back copper view (not mirrored), pads, tracks, vias, refs.
usage: plot_board.py board.kicad_pcb out.png [scale px/mm] [x1 x2]"""
import sys, pcbnew
from PIL import Image, ImageDraw
b = pcbnew.LoadBoard(sys.argv[1]); out = sys.argv[2]
S = float(sys.argv[3]) if len(sys.argv) > 3 else 30
bb = b.GetBoardEdgesBoundingBox()
X0, Y0 = pcbnew.ToMM(bb.GetLeft()), pcbnew.ToMM(bb.GetTop())
X1, Y1 = pcbnew.ToMM(bb.GetRight()), pcbnew.ToMM(bb.GetBottom())
if len(sys.argv) > 5: X0, X1 = float(sys.argv[4]), float(sys.argv[5])
img = Image.new('RGB', (int((X1 - X0) * S) + 20, int((Y1 - Y0) * S) + 20), 'white')
d = ImageDraw.Draw(img)
def P(x, y): return (10 + (x - X0) * S, 10 + (y - Y0) * S)
mm = pcbnew.ToMM
d.rectangle([P(X0, Y0), P(X1, Y1)], outline='black')
for t in b.GetTracks():
    if t.GetClass() == 'PCB_VIA':
        x, y = mm(t.GetPosition().x), mm(t.GetPosition().y); r = mm(t.GetWidth(pcbnew.F_Cu)) / 2
        d.ellipse([P(x - r, y - r), P(x + r, y + r)], fill=(0, 150, 0))
    else:
        col = (200, 60, 60) if t.GetLayer() == pcbnew.F_Cu else (60, 60, 220)
        d.line([P(mm(t.GetStart().x), mm(t.GetStart().y)), P(mm(t.GetEnd().x), mm(t.GetEnd().y))], fill=col, width=max(1, int(mm(t.GetWidth()) * S)))
for fp in b.GetFootprints():
    back = fp.IsFlipped()
    for p in fp.Pads():
        pb = p.GetBoundingBox()
        d.rectangle([P(mm(pb.GetLeft()), mm(pb.GetTop())), P(mm(pb.GetRight()), mm(pb.GetBottom()))],
                    fill=(150, 150, 255) if back else (255, 180, 180), outline='black')
    x, y = mm(fp.GetPosition().x), mm(fp.GetPosition().y)
    d.text(P(x - 0.6, y - 0.3), fp.GetReference(), fill='black')
img.save(out); print(out, img.size)
