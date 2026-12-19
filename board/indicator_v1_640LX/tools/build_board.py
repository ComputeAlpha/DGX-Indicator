#!/usr/bin/env python3
"""Build indicator_v1_640LX.kicad_pcb from the exported netlist.

Usage (from anywhere, KiCad 10 python):
  kicad-cli sch export netlist --format kicadsexpr -o /tmp/net.net indicator_v1_640LX.kicad_sch
  python3 tools/build_board.py /tmp/net.net
WARNING: regenerates the whole board from scratch - manual PCB edits are lost.

Front (F.Cu): 640 WS2812B-1010 in a diamond (45 deg) grid, pitch P, zig-zag rows,
fully routed on F.Cu: DO->DI tip links, row wraps, inter-row power strips (zones),
feed vias to In1 (GND) / In2 (+5V) planes.
Back (B.Cu): everything else, coarse cluster placement (not routed).
"""
import re, sys, math, collections
import pcbnew
from pcbnew import VECTOR2I, FromMM as MM

PROJ = '/home/sunil/DGX-Indicator/board/indicator_v1_640LX'
NETLIST = sys.argv[1]
OUT = PROJ + '/indicator_v1_640LX.kicad_pcb'

P = 1.6                    # LED pitch (mm) -> 0.186 mm body vertex gap
X0, Y0 = 100.0, 100.0      # centre of LED col 0 / row 0
NCOL, NROW = 80, 8
EDGE = 1.0                 # left/right board edge distance from outer LED centres
EDGE_TB = EDGE + 2.0       # top/bottom: +2 mm bezel each side as routing room for the back side
TIP = 0.467                # rotated pad-centre offset from LED centre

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

def find(node, key):
    return [c for c in node if isinstance(c, list) and c and c[0] == key]

def val(node, key, default=None):
    f = find(node, key)
    return f[0][1] if f and len(f[0]) > 1 else default

tree = sexpr(open(NETLIST).read())
comps = {}
for c in find(find(tree, 'components')[0], 'comp'):
    ref = val(c, 'ref')
    sp = find(c, 'sheetpath')[0]
    comps[ref] = dict(value=val(c, 'value'), fp=val(c, 'footprint'),
                      path=val(sp, 'tstamps') + find(c, 'tstamps')[0][1],
                      sheetname=val(sp, 'names'))
padnet = {}
for n in find(find(tree, 'nets')[0], 'net'):
    name = val(n, 'name')
    for nd in find(n, 'node'):
        padnet[(val(nd, 'ref'), val(nd, 'pin'))] = name

# ---------------------------------------------------------------- board
# start from an empty board file inside the project so the project's rules
# (.kicad_pro netclasses / constraints) are what the zone filler uses
open(OUT, 'w').write('(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0"))\n')
board = pcbnew.LoadBoard(OUT)
board.SetCopperLayerCount(4)
ds = board.GetDesignSettings()
ds.SetBoardThickness(MM(1.6))

nets = {}
def net(name):
    if name not in nets:
        ni = pcbnew.NETINFO_ITEM(board, name)
        board.Add(ni)
        nets[name] = ni
    return nets[name]
for n in sorted(set(padnet.values())):
    net(n)
board.SynchronizeNetsAndNetClasses(True)
print('edge clearance', pcbnew.ToMM(ds.m_CopperEdgeClearance), 'default nc clearance',
      pcbnew.ToMM(ds.m_NetSettings.GetDefaultNetclass().GetClearance()),
      'GND class', board.FindNet('GND').GetNetClassName())

def libpath(lib):
    if lib == 'indicator':
        return PROJ + '/lib/indicator.pretty'
    return '/usr/share/kicad/footprints/%s.pretty' % lib

fps = {}
for ref, c in comps.items():
    lib, name = c['fp'].split(':', 1)
    fp = pcbnew.FootprintLoad(libpath(lib), name)
    if fp is None:
        raise SystemExit('missing footprint %s for %s' % (c['fp'], ref))
    fp.SetFPIDAsString(c['fp'])
    fp.SetReference(ref)
    fp.SetValue(c['value'])
    fp.SetPath(pcbnew.KIID_PATH(c['path']))
    try:
        fp.SetSheetname(c['sheetname'].strip('/').split('/')[-1] if c['sheetname'] != '/' else '')
    except Exception:
        pass
    board.Add(fp)
    for pad in fp.Pads():
        k = (ref, pad.GetNumber())
        if k in padnet:
            pad.SetNet(net(padnet[k]))
    fps[ref] = fp

# ---------------------------------------------------------------- LED chains
leds = [r for r, c in comps.items() if c['value'].startswith('WS2812')]
di_of = {padnet[(r, '4')]: r for r in leds}
chains = {}
for start_net in ('/LED_L_DIN', '/LED_R_DIN'):
    chain, r = [], di_of[start_net]
    while r is not None:
        chain.append(r)
        r = di_of.get(padnet.get((r, '1')))
    assert len(chain) == 320, (start_net, len(chain))
    chains[start_net] = chain

def cx(c): return X0 + c * P
def ry(r): return Y0 + r * P

grid = {}   # (col,row) -> ref
for start_net, base in (('/LED_L_DIN', 0), ('/LED_R_DIN', 40)):
    for k, ref in enumerate(chains[start_net]):
        row, pos = divmod(k, 40)
        col = base + (pos if row % 2 == 0 else 39 - pos)
        grid[(col, row)] = ref
        fp = fps[ref]
        fp.SetPosition(VECTOR2I(MM(cx(col)), MM(ry(row))))
        # even rows (0-based) run left->right: DO right, DI left (225 deg)
        fp.SetOrientationDegrees(225 if row % 2 == 0 else 45)
        fp.Reference().SetVisible(False)

# sanity: facing pads share nets
for (c, r), ref in grid.items():
    fp = fps[ref]
    for p in fp.Pads():
        pass

def padpos(ref, num):
    p = [p for p in fps[ref].Pads() if p.GetNumber() == num][0]
    v = p.GetPosition(); return (pcbnew.ToMM(v.x), pcbnew.ToMM(v.y))

F, B, IN1, IN2 = pcbnew.F_Cu, pcbnew.B_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu

def track(pts, netname, w=0.15, layer=F):
    for a, b in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(VECTOR2I(MM(a[0]), MM(a[1]))); t.SetEnd(VECTOR2I(MM(b[0]), MM(b[1])))
        t.SetWidth(MM(w)); t.SetLayer(layer); t.SetNet(net(netname))
        board.Add(t)

def via(x, y, netname, d=0.6, drill=0.3):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(VECTOR2I(MM(x), MM(y)))
    v.SetViaType(pcbnew.VIATYPE_THROUGH)
    v.SetWidth(MM(d)); v.SetDrill(MM(drill)); v.SetNet(net(netname))
    board.Add(v)

# DO -> DI links (row-internal) and wraps
issues = []
for (c, r), ref in grid.items():
    do_net = padnet[(ref, '1')]
    nxt = di_of.get(do_net)
    if nxt is None:
        continue
    (c2, r2) = [k for k, v in grid.items() if v == nxt][0]
    a, b = padpos(ref, '1'), padpos(nxt, '4')
    if r2 == r:                       # neighbour in row: straight tip-to-tip
        track([a, b], do_net, 0.2)
    else:                             # wrap: hug the outside of the column
        side = 1 if a[0] > cx(c) else -1
        xw = cx(c) + side * 0.60
        track([a, (xw, a[1] + 0.133), (xw, b[1] - 0.133), b], do_net, 0.15)

# data entry vias (DIN from back side), in the free half-hole below-left of row 0
for start_net, col in (('/LED_L_DIN', 0), ('/LED_R_DIN', 40)):
    ref = grid[(col, 0)]
    a = padpos(ref, '4')
    vx, vy = cx(col) - 0.55, ry(0) + 0.90
    track([a, (vx, a[1] + 0.083), (vx, vy)], start_net, 0.15)
    via(vx, vy, start_net, 0.45, 0.2)

# ---------------------------------------------------------------- power strips
GND, V5 = 'GND', '+5V'
left, right = cx(0) - EDGE, cx(NCOL - 1) + EDGE
top, bot = ry(0) - EDGE_TB, ry(NROW - 1) + EDGE_TB

def zone(layer, netname, poly, clearance=0.12, minw=0.1, prio=0):
    z = pcbnew.ZONE(board)
    z.SetLayer(layer); z.SetNet(net(netname))
    o = z.Outline(); o.NewOutline()
    for x, y in poly:
        o.Append(MM(x), MM(y))
    z.SetLocalClearance(MM(clearance))
    z.SetMinThickness(MM(minw))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
    z.SetAssignedPriority(prio)
    if layer == F:
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    board.Add(z)
    return z

def rect(x1, y1, x2, y2):
    return [(x1, y1), (x2, y1), (x2, y2), (x1, y2)]

# strip k sits between row k-1 and row k (k=0: top edge, k=NROW: bottom edge)
strip_net = {}
for k in range(NROW + 1):
    # row0 (225deg) has GND on top, VDD at bottom; rows alternate
    strip_net[k] = GND if k % 2 == 0 else V5
    if k == 0:
        y1, y2 = ry(0) - 0.78, ry(0) - 0.20
    elif k == NROW:
        y1, y2 = ry(NROW - 1) + 0.20, ry(NROW - 1) + 0.78
    else:
        y1, y2 = ry(k - 1) + 0.20, ry(k) - 0.20
    zone(F, strip_net[k], rect(cx(0) - 0.35, y1, cx(NCOL - 1) + 0.35, y2))

# verify facing tips really share a net
for k in range(1, NROW):
    for c in range(NCOL):
        up, dn = grid[(c, k - 1)], grid[(c, k)]
        n_up = padnet[(up, '2')] if (k - 1) % 2 else padnet[(up, '2')]
        # pad at bottom of upper LED / top of lower LED: find by geometry
        pu = min(fps[up].Pads(), key=lambda p: -p.GetPosition().y)
        pd = min(fps[dn].Pads(), key=lambda p: p.GetPosition().y)
        if pu.GetNetname() != pd.GetNetname() or pu.GetNetname() != strip_net[k]:
            issues.append(('facing', c, k, pu.GetNetname(), pd.GetNetname()))
for c in range(NCOL):
    pt = min(fps[grid[(c, 0)]].Pads(), key=lambda p: p.GetPosition().y)
    pb = min(fps[grid[(c, NROW - 1)]].Pads(), key=lambda p: -p.GetPosition().y)
    if pt.GetNetname() != GND or pb.GetNetname() != GND:
        issues.append(('edge', c, pt.GetNetname(), pb.GetNetname()))

# inner planes
zone(IN1, GND, rect(left, top, right, bot), 0.2, 0.2)
zone(IN2, V5, rect(left, top, right, bot), 0.2, 0.2, prio=0)

# ---------------------------------------------------------------- outline
def edge(a, b):
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(VECTOR2I(MM(a[0]), MM(a[1]))); s.SetEnd(VECTOR2I(MM(b[0]), MM(b[1])))
    s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(MM(0.05))
    board.Add(s)
corners = rect(left, top, right, bot)
for a, b in zip(corners, corners[1:] + corners[:1]):
    edge(a, b)

exec(open(__file__.rsplit('/',1)[0] + '/place_back.py').read())

# ---------------------------------------------------------------- fill + save
filler = pcbnew.ZONE_FILLER(board)
filler.Fill(board.Zones())
board.SetFileName(OUT)
pcbnew.SaveBoard(OUT, board, True)
print('LEDs', len(leds), 'footprints', len(fps), 'nets', len(nets))
print('board', round(right - left, 2), 'x', round(bot - top, 2), 'mm')
import json
json.dump({'ISLAND': ISLAND, 'CHANNEL': CHANNEL, 'CORR': CORR, 'U4': [U4X, U4Y], 'placed': placed, 'top': top, 'bot': bot, 'left': left, 'right': right, 'X0': X0, 'Y0': Y0, 'P': P, 'NCOL': NCOL, 'NROW': NROW}, open(OUT.replace('.kicad_pcb', '.layout.json'), 'w'), indent=1)
print('issues', issues[:10], len(issues))
