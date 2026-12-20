#!/usr/bin/env python3
"""Build indicator_lite_v1_25LX.kicad_pcb (2-layer, 90 x 15 mm) from the netlist.

Usage:
  kicad-cli sch export netlist --format kicadsexpr -o /tmp/lite.net indicator_lite_v1_25LX.kicad_sch
  python3 tools/build_board.py /tmp/lite.net
WARNING: regenerates the whole board from scratch - manual PCB edits are lost.

Front (F.Cu): 25 XL-2020 LEDs in one row, pitch 3.0 mm (1.0 mm body gap), rotated 180 deg so
DIN is top-left / DOUT bottom-right. Fully routed on F.Cu: DOUT->DIN diagonals in the gaps,
GND rail above the row, +5V rail below, rail vias to the back. Front otherwise = GND pour.
Back (B.Cu): MCU, power, passives, status LED, wire/test pads; GND pour.
Routing of the back is done afterwards (tools/fr_run.sh, Freerouting).
"""
import re, sys, math, json
import pcbnew
from pcbnew import VECTOR2I, FromMM as MM

PROJ = '/home/sunil/DGX-Indicator/board/indicator_lite_v1_25LX'
NETLIST = sys.argv[1]
import os
OUT = os.environ.get('OUT', PROJ + '/indicator_lite_v1_25LX.kicad_pcb')

W, H = 90.0, 15.0
LEFT, TOP = 100.0, 100.0
RIGHT, BOT = LEFT + W, TOP + H
NLED, P = 25, 3.0
XC, YC = LEFT + W / 2, TOP + H / 2          # LED row centre line
def lx(i): return XC + (i - (NLED - 1) / 2) * P
PX, PY = 0.675, 0.625                       # pad centre offsets of the LED footprint
Y_GND = YC - 1.9                            # GND rail (front, above the row)
Y_5V = YC + 1.9                             # +5V rail (front, below the row)
RAIL_W = 0.8
X_R0, X_R1 = lx(0) - 2.2, lx(NLED - 1) + 2.2   # rail ends (end vias here)
BAND = (lx(0) - 1.35, Y_GND - 0.75, lx(NLED - 1) + 1.35, Y_5V + 0.75)   # front LED band

# ---------------------------------------------------------------- netlist
def sexpr(s):
    toks = re.findall(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()]+', s)
    stack = [[]]
    for t in toks:
        if t == '(':
            stack.append([])
        elif t == ')':
            x = stack.pop(); stack[-1].append(x)
        else:
            stack[-1].append(t[1:-1] if t.startswith('"') else t)
    return stack[0][0]
def find(node, key): return [c for c in node if isinstance(c, list) and c and c[0] == key]
def val(node, key, default=None):
    f = find(node, key); return f[0][1] if f and len(f[0]) > 1 else default

tree = sexpr(open(NETLIST).read())
comps = {}
for c in find(find(tree, 'components')[0], 'comp'):
    ref = val(c, 'ref'); sp = find(c, 'sheetpath')[0]
    comps[ref] = dict(value=val(c, 'value'), fp=val(c, 'footprint'),
                      path=val(sp, 'tstamps') + find(c, 'tstamps')[0][1])
padnet = {}
for n in find(find(tree, 'nets')[0], 'net'):
    for nd in find(n, 'node'):
        padnet[(val(nd, 'ref'), val(nd, 'pin'))] = val(n, 'name')

# ---------------------------------------------------------------- board
open(OUT, 'w').write('(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0"))\n')
board = pcbnew.LoadBoard(OUT)
board.SetCopperLayerCount(2)
board.GetDesignSettings().SetBoardThickness(MM(1.6))
F, B = pcbnew.F_Cu, pcbnew.B_Cu
nets = {}
def net(name):
    if name not in nets:
        ni = pcbnew.NETINFO_ITEM(board, name); board.Add(ni); nets[name] = ni
    return nets[name]
for n in sorted(set(padnet.values())):
    net(n)
board.SynchronizeNetsAndNetClasses(True)

def libpath(lib):
    return PROJ + '/lib/indicator.pretty' if lib == 'indicator' else '/usr/share/kicad/footprints/%s.pretty' % lib
fps = {}
for ref, c in comps.items():
    lib, name = c['fp'].split(':', 1)
    fp = pcbnew.FootprintLoad(libpath(lib), name)
    if fp is None:
        raise SystemExit('missing footprint %s for %s' % (c['fp'], ref))
    fp.SetFPIDAsString(c['fp']); fp.SetReference(ref); fp.SetValue(c['value'])
    fp.SetPath(pcbnew.KIID_PATH(c['path']))
    board.Add(fp)
    for pad in fp.Pads():
        k = (ref, pad.GetNumber())
        if k in padnet:
            pad.SetNet(net(padnet[k]))
    fps[ref] = fp

def track(pts, netname, w=0.2, layer=F):
    for a, b in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(VECTOR2I(MM(a[0]), MM(a[1]))); t.SetEnd(VECTOR2I(MM(b[0]), MM(b[1])))
        t.SetWidth(MM(w)); t.SetLayer(layer); t.SetNet(net(netname)); t.SetLocked(True)
        board.Add(t)
VIAS = []
def via(x, y, netname, d=0.6, drill=0.3):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(VECTOR2I(MM(x), MM(y))); v.SetViaType(pcbnew.VIATYPE_THROUGH)
    v.SetWidth(MM(d)); v.SetDrill(MM(drill)); v.SetNet(net(netname)); v.SetLocked(True)
    board.Add(v); VIAS.append((x, y, d, netname))

# ---------------------------------------------------------------- LED row (front)
leds = sorted([r for r in comps if re.fullmatch(r'LED\d+', r)], key=lambda r: int(r[3:]))
assert len(leds) == NLED
issues = []
for i, r in enumerate(leds):
    fp = fps[r]
    fp.SetPosition(VECTOR2I(MM(lx(i)), MM(YC)))
    fp.SetOrientationDegrees(180)            # DIN top-left, GND top-right, VDD bottom-left, DOUT bottom-right
    fp.Reference().SetVisible(False)
    fp.SetLocked(True)
def padpos(ref, num):
    p = [p for p in fps[ref].Pads() if p.GetNumber() == num][0]
    v = p.GetPosition(); return (pcbnew.ToMM(v.x), pcbnew.ToMM(v.y))
for i, r in enumerate(leds):
    din, gnd, vdd, dout = (padpos(r, n) for n in ('3', '2', '4', '1'))
    ok = din[0] < lx(i) and din[1] < YC and gnd[0] > lx(i) and gnd[1] < YC and vdd[0] < lx(i) and vdd[1] > YC
    if not ok:
        issues.append(('led orientation', r))
    track([gnd, (gnd[0], Y_GND)], 'GND', 0.4)
    track([vdd, (vdd[0], Y_5V)], '+5V', 0.4)
    if i + 1 < NLED:
        nxt = padpos(leds[i + 1], '3')
        assert padnet[(r, '1')] == padnet[(leds[i + 1], '3')]
        track([dout, nxt], padnet[(r, '1')], 0.2)
track([(X_R0, Y_GND), (X_R1, Y_GND)], 'GND', RAIL_W)
track([(X_R0, Y_5V), (X_R1, Y_5V)], '+5V', RAIL_W)
for x in (X_R0, X_R1):
    via(x, Y_GND, 'GND'); via(x, Y_5V, '+5V')
# extra rail vias in the LED gaps, away from the MCU / J1 footprints on the back
RAILVIA_GAPS = (17,)                        # gap k = between LED k and LED k+1 (0-based)
for k in RAILVIA_GAPS:
    x = lx(k) + P / 2
    via(x, Y_GND, 'GND'); via(x, Y_5V, '+5V')
# LED1 data entry: DIN pad -> left -> via
din0 = padpos(leds[0], '3')
DIN_VIA = (lx(0) - 2.2, din0[1] + 0.25)
track([din0, (DIN_VIA[0] + 0.5, din0[1]), DIN_VIA], padnet[(leds[0], '3')], 0.2)
via(DIN_VIA[0], DIN_VIA[1], padnet[(leds[0], '3')])

# ---------------------------------------------------------------- outline
def edge(a, b):
    s = pcbnew.PCB_SHAPE(board); s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(VECTOR2I(MM(a[0]), MM(a[1]))); s.SetEnd(VECTOR2I(MM(b[0]), MM(b[1])))
    s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(MM(0.05)); board.Add(s)
def rect(x1, y1, x2, y2): return [(x1, y1), (x2, y1), (x2, y2), (x1, y2)]
cs = rect(LEFT, TOP, RIGHT, BOT)
for a, b in zip(cs, cs[1:] + cs[:1]):
    edge(a, b)

# ---------------------------------------------------------------- back side placement
exec(open(PROJ + '/tools/place_back.py').read())

# ---------------------------------------------------------------- pours
def zone(layer, netname, poly, clearance=0.2, minw=0.2, prio=0):
    z = pcbnew.ZONE(board); z.SetLayer(layer); z.SetNet(net(netname))
    o = z.Outline(); o.NewOutline()
    for x, y in poly:
        o.Append(MM(x), MM(y))
    z.SetLocalClearance(MM(clearance)); z.SetMinThickness(MM(minw))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THT_THERMAL)
    z.SetThermalReliefGap(MM(0.25)); z.SetThermalReliefSpokeWidth(MM(0.3))
    z.SetAssignedPriority(prio)
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    board.Add(z); return z
zone(F, 'GND', rect(LEFT, TOP, RIGHT, BOT))
zone(B, 'GND', rect(LEFT, TOP, RIGHT, BOT))

filler = pcbnew.ZONE_FILLER(board); filler.Fill(board.Zones())
board.SetFileName(OUT)
pcbnew.SaveBoard(OUT, board, True)
json.dump({'BAND': BAND, 'Y_GND': Y_GND, 'Y_5V': Y_5V, 'LEFT': LEFT, 'TOP': TOP, 'RIGHT': RIGHT, 'BOT': BOT, 'VIAS': VIAS, 'placed': placed},
          open(OUT.replace('.kicad_pcb', '.layout.json'), 'w'), indent=1)
print('footprints', len(fps), 'nets', len(nets), 'board %.1f x %.1f mm' % (W, H))
print('issues', issues)
