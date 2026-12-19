import os
#!/usr/bin/env python3
"""Route the back side of indicator_v1_640LX.kicad_pcb (after build_board.py).

Grid A* router (0.05 mm).  Rules specific to this board:
  * signals on B.Cu only; +1V1 may also use In2 inside the +3V3 island
  * every via sits on the LED-lattice site between four LEDs (the only places a
    through-hole can pass the LED-covered front); GND/+5V prefer sites whose
    front strip already carries the same net
  * GND / +5V / +3V3(MCU island) pads drop to a via (planes do the rest)
  * the 3 A path J1 -> F1 -> U2 -> +5V uses B.Cu pours, not tracks
"""
import sys, os, json, math, heapq, collections
import numpy as np
from scipy import ndimage
import pcbnew

PCB = sys.argv[1]
LAY = json.load(open(PCB.replace('.kicad_pcb', '.layout.json')))
board = pcbnew.LoadBoard(PCB)
MM, TOMM = pcbnew.FromMM, pcbnew.ToMM
V = lambda x, y: pcbnew.VECTOR2I(MM(x), MM(y))
B, IN1, IN2, F = pcbnew.B_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.F_Cu

left, right, top, bot = LAY['left'], LAY['right'], LAY['top'], LAY['bot']
X0, Y0, P, NCOL, NROW = LAY['X0'], LAY['Y0'], LAY['P'], LAY['NCOL'], LAY['NROW']
ISL = LAY['ISLAND']; CHAN = LAY['CHANNEL']; CORR = LAY.get('CORR', [])
U4C = None
cx = lambda c: X0 + c * P
ry = lambda r: Y0 + r * P

G = 0.05
NX = int(round((right - left) / G)) + 1
NY = int(round((bot - top) / G)) + 1
def ix(x): return int(round((x - left) / G))
def iy(y): return int(round((y - top) / G))
def X(i): return left + i * G
def Y(j): return top + j * G

CLR = 0.12          # routing clearance (rules: 0.10 default / 0.12 power)
MARG = 0.04         # raster error margin
EDGE_CLR = 0.20

nets = {}
for n in board.GetNetsByName().values():
    nets[n.GetNetname()] = n
code = lambda name: nets[name].GetNetCode()
name_of = {n.GetNetCode(): k for k, n in nets.items()}

# ------------------------------------------------------------------ copper raster
# owner[layer][iy, ix] = net code (0 free, -1 non-net keepout)
LAYERS = {'B': B, 'I1': IN1, 'I2': IN2}
owner = {k: np.zeros((NY, NX), np.int32) for k in LAYERS}

def stamp_rect(lay, x1, y1, x2, y2, net):
    a, b = max(0, ix(x1)), min(NX - 1, ix(x2))
    c, d = max(0, iy(y1)), min(NY - 1, iy(y2))
    if a <= b and c <= d:
        owner[lay][c:d + 1, a:b + 1] = net

def stamp_disk(lay, x, y, r, net):
    a, b = max(0, ix(x - r)), min(NX - 1, ix(x + r))
    c, d = max(0, iy(y - r)), min(NY - 1, iy(y + r))
    if a > b or c > d:
        return
    yy, xx = np.mgrid[c:d + 1, a:b + 1]
    m = (X(xx) - x) ** 2 + (Y(yy) - y) ** 2 <= r * r
    sub = owner[lay][c:d + 1, a:b + 1]
    sub[m] = net

def stamp_seg(lay, x1, y1, x2, y2, w, net):
    r = w / 2
    a, b = max(0, ix(min(x1, x2) - r)), min(NX - 1, ix(max(x1, x2) + r))
    c, d = max(0, iy(min(y1, y2) - r)), min(NY - 1, iy(max(y1, y2) + r))
    yy, xx = np.mgrid[c:d + 1, a:b + 1]
    px, py = X(xx), Y(yy)
    dx, dy = x2 - x1, y2 - y1
    L2 = dx * dx + dy * dy
    t = np.clip(((px - x1) * dx + (py - y1) * dy) / L2, 0, 1) if L2 > 0 else 0
    m = (px - (x1 + t * dx)) ** 2 + (py - (y1 + t * dy)) ** 2 <= r * r
    sub = owner[lay][c:d + 1, a:b + 1]
    sub[m] = net

pads_by_net = collections.defaultdict(list)
padinfo = {}
for fp in board.GetFootprints():
    if not fp.IsFlipped():
        continue
    for p in fp.Pads():
        if not p.IsOnLayer(B):
            continue
        n = p.GetNetCode()
        bb = p.GetBoundingBox()
        x1, y1, x2, y2 = TOMM(bb.GetLeft()), TOMM(bb.GetTop()), TOMM(bb.GetRight()), TOMM(bb.GetBottom())
        c = p.GetPosition()
        info = dict(ref=fp.GetReference(), num=p.GetNumber(), x=TOMM(c.x), y=TOMM(c.y),
                    bb=(x1, y1, x2, y2), round=p.GetShape() == pcbnew.PAD_SHAPE_CIRCLE, net=n)
        key = (fp.GetReference(), p.GetNumber(), round(info['x'], 3), round(info['y'], 3))
        padinfo[key] = info
        if info['round']:
            stamp_disk('B', info['x'], info['y'], (x2 - x1) / 2, n if n else -1)
        else:
            stamp_rect('B', x1, y1, x2, y2, n if n else -1)
        if n:
            pads_by_net[n].append(info)

vias = []          # (x, y, d, net)
for t in board.GetTracks():
    if t.GetClass() == 'PCB_VIA':
        c = t.GetPosition()
        vias.append((TOMM(c.x), TOMM(c.y), TOMM(t.GetWidth(F)), t.GetNetCode()))
        for k in LAYERS:
            stamp_disk(k, TOMM(c.x), TOMM(c.y), TOMM(t.GetWidth(F)) / 2, t.GetNetCode())
    else:
        for k_, lid in LAYERS.items():
            if t.GetLayer() == lid:
                s, e = t.GetStart(), t.GetEnd()
                stamp_seg(k_, TOMM(s.x), TOMM(s.y), TOMM(e.x), TOMM(e.y), TOMM(t.GetWidth()), t.GetNetCode())

# ------------------------------------------------------------------ via lattice
GND, V5, V33, V11 = code('GND'), code('+5V'), code('+3V3'), code('+1V1')
PLANE_NETS = {GND, V5}
I2_X0 = 140.0
PWR_ENTRY = (0, 0, 0, 0)
DETOUR_OK = {'/LED_L_DIN', '/LED_R_DIN', '/LED_DATA_L', '/LED_DATA_R', '/EXT1_DATA', '/EXT2_DATA', '/LED_OE_N'}
def in_island(x, y, m=0.0):
    return ISL[0] + m <= x <= ISL[2] - m and ISL[1] + m <= y <= ISL[3] - m
sites = []         # dict(x, y, strip, edge)
for c in range(NCOL - 1):
    if c == NCOL // 2 - 1:                         # centre wrap column
        continue
    hx = cx(c) + P / 2
    for k in range(NROW + 1):
        if k == 0:
            sites.append(dict(x=hx, y=ry(0) - 0.50, strip=GND, edge=True))
        elif k == NROW:
            sites.append(dict(x=hx, y=ry(NROW - 1) + 0.50, strip=GND, edge=True))
        else:
            sites.append(dict(x=hx, y=ry(k - 1) + P / 2, strip=GND if k % 2 == 0 else V5, edge=False))
def site_ok_area(s):
    if CHAN[0] <= s['x'] <= CHAN[2] and s['y'] <= CHAN[3] + 0.4:
        return False
    for c_ in CORR:
        if c_[0] - 0.35 <= s['x'] <= c_[2] + 0.35 and c_[1] - 0.35 <= s['y'] <= c_[3] + 0.35:
            return False
    for vx, vy in ((cx(0) - 0.55, ry(0) + 0.90), (cx(NCOL // 2) - 0.55, ry(0) + 0.90)):
        if math.hypot(s['x'] - vx, s['y'] - vy) < 1.2:
            return False
    return True
sites = [s for s in sites if site_ok_area(s)]
site_used = set()
for vx_, vy_, d_, vn_ in vias:                    # sites already holding a via
    for k_, s_ in enumerate(sites):
        if abs(s_['x'] - vx_) < 0.3 and abs(s_['y'] - vy_) < 0.3:
            site_used.add(k_)

def site_at(x, y):
    for k, s_ in enumerate(sites):
        if abs(s_['x'] - x) < 0.01 and abs(s_['y'] - y) < 0.01:
            return k
    return None

def via_size(net, s):
    if s['edge']:
        return 0.5, 0.25
    return (0.6, 0.3) if net in (GND, V5) else (0.5, 0.25)

def site_allowed(net, s):
    """+5V strips only ever carry +5V vias; GND strips also take signal vias (the cut
    GND strip pieces are re-fed afterwards - In1/B.Cu carry GND everywhere)"""
    return net == s['strip'] or (s['strip'] == GND and net != V5)

def via_clear(net, s, d, dists=None):
    """via of diameter d at site s keeps clearance on every routed layer"""
    j, i = iy(s['y']), ix(s['x'])
    for l in LAYERS:
        dd = dists[l] if dists is not None else dist_foreign(l, net)
        if dd[j, i] < d / 2 + CLR + MARG:
            return False
    return True

# ------------------------------------------------------------------ board items
new_tracks, new_vias = [], []
def add_track(pts, net, w, lay='B'):
    for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
        if abs(x1 - x2) < 1e-6 and abs(y1 - y2) < 1e-6:
            continue
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(V(x1, y1)); t.SetEnd(V(x2, y2)); t.SetWidth(MM(w))
        t.SetLayer(LAYERS[lay]); t.SetNetCode(net)
        board.Add(t); new_tracks.append(t)
        stamp_seg(lay, x1, y1, x2, y2, w, net)

def add_via(x, y, net, d, drill):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(V(x, y)); v.SetViaType(pcbnew.VIATYPE_THROUGH)
    v.SetWidth(MM(d)); v.SetDrill(MM(drill)); v.SetNetCode(net)
    board.Add(v); new_vias.append(v)
    vias.append((x, y, d, net))
    for k in LAYERS:
        stamp_disk(k, x, y, d / 2, net)

def add_zone(lay, net, x1, y1, x2, y2, prio, clr=0.15, minw=0.2, thermal=False):
    z = pcbnew.ZONE(board)
    z.SetLayer(lay); z.SetNetCode(net)
    o = z.Outline(); o.NewOutline()
    for x, y in ((x1, y1), (x2, y1), (x2, y2), (x1, y2)):
        o.Append(MM(x), MM(y))
    z.SetLocalClearance(MM(clr)); z.SetMinThickness(MM(minw))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL if thermal else pcbnew.ZONE_CONNECTION_FULL)
    z.SetThermalReliefGap(MM(0.2)); z.SetThermalReliefSpokeWidth(MM(0.3))
    z.SetAssignedPriority(prio)
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    board.Add(z)
    return z

# ------------------------------------------------------------------ cost maps
EDGE_MASK = np.zeros((NY, NX), bool)
def edge_mask(h):
    m = np.zeros((NY, NX), bool)
    k = int(math.ceil((EDGE_CLR + h + MARG) / G))
    m[:k, :] = m[-k:, :] = True
    m[:, :k] = m[:, -k:] = True
    return m

def dist_foreign(lay, net):
    """distance (mm) from each cell to the nearest copper of another net"""
    own = owner[lay]
    foreign = (own != 0) & (own != net)
    return ndimage.distance_transform_edt(~foreign) * G

def blocked_map(lay, net, h, extra=None):
    d = dist_foreign(lay, net)
    blk = d < (h + CLR + MARG)
    blk |= edge_mask(h)
    if lay == 'I1':
        m = np.ones((NY, NX), bool)
        m[iy(top + 0.6):iy(bot - 0.6) + 1, ix(I2_X0):ix(right - 0.6) + 1] = False
        px1, py1, px2, py2 = PWR_ENTRY
        m[iy(py1):iy(py2) + 1, ix(px1):ix(px2) + 1] = True
        blk |= m
    if lay == 'I2':
        m = np.ones((NY, NX), bool)
        if net == V11:
            a, b = ix(U4X_ - 4.0), ix(U4X_ + 4.0)
            c, e = iy(U4Y_ - 4.0), iy(U4Y_ + 4.0)
            m[c:e + 1, a:b + 1] = False
        else:
            m[iy(top + 0.6):iy(bot - 0.6) + 1, ix(I2_X0):ix(right - 0.6) + 1] = False
            px1, py1, px2, py2 = PWR_ENTRY
            m[iy(py1):iy(py2) + 1, ix(px1):ix(px2) + 1] = True
            # stay out of the +3V3 island (its own copper) by a margin
            m[iy(ISL[1] - 0.3):iy(ISL[3] + 0.3) + 1, ix(ISL[0] - 0.3):ix(ISL[2] + 0.3) + 1] = True
        blk |= m
    if extra is not None:
        blk |= extra
    return blk, d

# ------------------------------------------------------------------ A*
VIACOST = 16
LCOST = {'B': 1.0, 'I1': 0.9, 'I2': 1.6}
DIRS = [(1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1), (0, -1), (1, -1)]
SQ2 = math.sqrt(2)
def astar(starts, goal_fn, blk, hfun, layers=("B",), via_cells=None, bend=0.6, maxexp=3000000):
    """starts: list of (lay, j, i); goal_fn(lay, j, i) -> bool; blk[lay] -> bool array.
    via_cells: set of (j,i) where a layer change is allowed."""
    openh = []
    gbest = {}
    parent = {}
    for s in starts:
        st = (s[0], s[1], s[2], -1)
        gbest[st] = 0.0
        heapq.heappush(openh, (hfun(s[1], s[2]), 0.0, st))
    n = 0
    while openh:
        f, gc, st = heapq.heappop(openh)
        if gbest.get(st, 1e18) < gc - 1e-9:
            continue
        lay, j, i, d = st
        if goal_fn(lay, j, i):
            path = [st]
            while path[-1] in parent:
                path.append(parent[path[-1]])
            return path[::-1]
        n += 1
        if n > maxexp:
            log['astar-cap'] += 1
            return None
        for k, (di, dj) in enumerate(DIRS):
            ni, nj = i + di, j + dj
            if ni < 0 or nj < 0 or ni >= NX or nj >= NY or blk[lay][nj, ni]:
                continue
            if di and dj and (blk[lay][j, ni] or blk[lay][nj, i]):
                continue
            step = (SQ2 if di and dj else 1.0) * LCOST.get(lay, 1.0)
            if d >= 0 and d != k:
                turn = min((k - d) % 8, (d - k) % 8)
                if turn > 2:
                    continue            # no sharper than 90 deg
                step += bend * turn
            ns = (lay, nj, ni, k)
            ng = gc + step
            if ng < gbest.get(ns, 1e18):
                gbest[ns] = ng; parent[ns] = st
                heapq.heappush(openh, (ng + hfun(nj, ni), ng, ns))
        if via_cells and (j, i) in via_cells:
            for l2 in layers:
                if l2 != lay and not blk[l2][j, i]:
                    ns = (l2, j, i, -1)
                    ng = gc + VIACOST
                    if ng < gbest.get(ns, 1e18):
                        gbest[ns] = ng; parent[ns] = st
                        heapq.heappush(openh, (ng + hfun(j, i), ng, ns))
    log['astar-exhausted'] += 1
    return None

def octile(tj, ti):
    def h(j, i):
        dx, dy = abs(i - ti), abs(j - tj)
        return 1.15 * ((dx + dy) + (SQ2 - 2) * min(dx, dy))
    return h

def path_to_segments(path):
    """[(lay, pts)] with collinear points merged; layer changes split runs"""
    runs, cur, lay = [], [], None
    for (l, j, i, d) in path:
        if l != lay:
            if cur:
                runs.append((lay, cur))
            cur, lay = [], l
        cur.append((X(i), Y(j)))
    if cur:
        runs.append((lay, cur))
    out = []
    for lay, pts in runs:
        s = [pts[0]]
        for k in range(1, len(pts) - 1):
            ax, ay = pts[k][0] - s[-1][0], pts[k][1] - s[-1][1]
            bx, by = pts[k + 1][0] - pts[k][0], pts[k + 1][1] - pts[k][1]
            if abs(ax * by - ay * bx) > 1e-9:
                s.append(pts[k])
        if len(pts) > 1:
            s.append(pts[-1])
        out.append((lay, s))
    return out

# ------------------------------------------------------------------ helpers
def pad_of(ref, num):
    r = [p for p in padinfo.values() if p['ref'] == ref and p['num'] == num]
    return r

log = collections.Counter()
fails = []

def pad_cells(p):
    x1, y1, x2, y2 = p['bb']
    return (iy(y1 + 0.03), iy(y2 - 0.03), ix(x1 + 0.03), ix(x2 - 0.03))

def route_pad_to_via(p, w, maxd=6.0, viapad=False, penal_mismatch=25, box=None):
    """connect pad p to a new via on a free, allowed lattice site"""
    net = p['net']
    blk, dist = blocked_map('B', net, w / 2)
    dists_o = {l: dist_foreign(l, net) for l in LAYERS if l != 'B'}
    cands = {}
    for k, s in enumerate(sites):
        if k in site_used or not site_allowed(net, s):
            continue
        if math.hypot(s['x'] - p['x'], s['y'] - p['y']) > maxd:
            continue
        if box is not None and not (box[0] <= s['x'] <= box[2] and box[1] <= s['y'] <= box[3]):
            continue
        d, dr = via_size(net, s)
        j, i = iy(s['y']), ix(s['x'])
        if dist[j, i] < d / 2 + CLR + MARG:
            continue
        if not all(dists_o[l][j, i] >= d / 2 + CLR + MARG for l in dists_o):
            continue
        x1, y1, x2, y2 = p['bb']
        inpad = x1 - d / 2 < s['x'] < x2 + d / 2 and y1 - d / 2 < s['y'] < y2 + d / 2
        if inpad and not viapad:
            continue
        # via must stay clear of the edge
        if s['y'] - d / 2 < top + EDGE_CLR or s['y'] + d / 2 > bot - EDGE_CLR:
            continue
        cost = 0 if s['strip'] == net or net not in (GND, V5) else penal_mismatch
        cands[(j, i)] = (k, cost)
    if not cands:
        return False
    j0, j1, i0, i1 = pad_cells(p)
    starts = [('B', iy(p['y']), ix(p['x']))]
    # allow via cells themselves (blocked map may block the via centre for the track: unblock)
    for (j, i) in cands:
        blk[j, i] = False
    # bias toward cheap sites through a per-goal penalty: run Dijkstra-ish search
    best = None
    goal = lambda l, j, i: (j, i) in cands
    path = astar(starts, goal, {'B': blk}, lambda j, i: 0.0, maxexp=200000)
    if path is None:
        return False
    j, i = path[-1][1], path[-1][2]
    k, cost = cands[(j, i)]
    if cost:
        # look for a matching-strip site that is not much further
        alt = {c: v for c, v in cands.items() if v[1] == 0}
        if alt:
            p2 = astar(starts, lambda l, j, i: (j, i) in alt, {'B': blk}, lambda j, i: 0.0, maxexp=200000)
            if p2 is not None and len(p2) < len(path) + penal_mismatch:
                path = p2; j, i = path[-1][1], path[-1][2]; k, cost = cands[(j, i)]
    s = sites[k]
    d, dr = via_size(net, s)
    segs = path_to_segments(path)
    pts = [(p['x'], p['y'])] + segs[0][1][1:-1] + [(s['x'], s['y'])] if len(segs[0][1]) > 1 else [(p['x'], p['y']), (s['x'], s['y'])]
    add_via(s['x'], s['y'], net, d, dr)
    site_used.add(k)
    add_track(pts, net, w)
    log['fanout'] += 1
    return True


def tree_masks(net, layers, seed_pad):
    """per-layer masks of the copper already connected to the net's tree.
    Components are linked through vias of the net; plane nets seed from their vias."""
    labs, nl = {}, {}
    for l in layers:
        labs[l], nl[l] = ndimage.label(owner[l] == net, structure=np.ones((3, 3)))
    parent = {}
    def f(a):
        while parent.get(a, a) != a:
            a = parent[a]
        return a
    def u(a, b):
        parent[f(a)] = f(b)
    myvias = [(vx, vy) for vx, vy, d, vn in vias if vn == net]
    seeds = set()
    for vx, vy in myvias:
        j, i = iy(vy), ix(vx)
        ids = [(l, labs[l][j, i]) for l in layers if labs[l][j, i]]
        for a_, b_ in zip(ids, ids[1:]):
            u(a_, b_)
        if net in PLANE_NETS and ids:
            if net != V33 or in_island(vx, vy, 0.3):
                seeds.add(ids[0])
    if seed_pad is not None:
        j, i = iy(seed_pad['y']), ix(seed_pad['x'])
        if labs['B'][j, i]:
            seeds.add(('B', labs['B'][j, i]))
    roots = {f(s_) for s_ in seeds}
    masks = {}
    for l in layers:
        good = [k for k in range(1, nl[l] + 1) if f((l, k)) in roots]
        masks[l] = np.isin(labs[l], good) if good else np.zeros((NY, NX), bool)
    return masks

def route_net_tree(net, w, layers=('B',), extra_block=None, bend=0.6, fanout_island=False):
    """connect every pad of net to the tree (planes count as connected)"""
    pads = list(pads_by_net[net])
    conn_layers = ('B', 'I1', 'I2') if net == V11 else layers
    if not pads:
        return True
    blk = {}
    for l in layers:
        blk[l], _ = blocked_map(l, net, w / 2, extra_block if l == 'B' else None)
    if not any(q['ref'] == 'U4' for q in pads):
        blk['B'] = blk['B'] | CHIP_INT     # only U4's own nets may use the area inside its pad ring
    seed = None if net in PLANE_NETS and any(vn == net for _, _, _, vn in vias) else \
        next((q for q in pads if q['ref'] == 'U4'), pads[0])
    via_cells = None
    if len(layers) > 1:
        via_cells = {}
        dists = {l: dist_foreign(l, net) for l in LAYERS}
        for k, s in enumerate(sites):
            if k in site_used or not site_allowed(net, s):
                continue
            j, i = iy(s['y']), ix(s['x'])
            if all(not blk[l][j, i] for l in layers) and via_clear(net, s, via_size(net, s)[0], dists):
                via_cells[(j, i)] = k
    ok = True
    for _round in range(len(pads) + 1):
        tm = tree_masks(net, conn_layers, seed)
        todo = []
        for p in pads:
            j0, j1, i0, i1 = pad_cells(p)
            if not tm['B'][j0:j1 + 1, i0:i1 + 1].any():
                todo.append(p)
        if not todo:
            break
        if not any(tm[l].any() for l in conn_layers):
            seed = todo[0]
            continue
        # island pads of the plane net: a via is the shortest way in
        if fanout_island:
            done_any = False
            for p in todo:
                if in_island(p['x'], p['y'], -1.0) and route_pad_to_via(p, w, maxd=3.0):
                    done_any = True
            if done_any:
                continue
        tj, ti = np.nonzero(tm['B'])
        best = None
        for p in todo:
            dd = np.min(np.abs(tj * G + top - p['y']) + np.abs(ti * G + left - p['x'])) if len(tj) else 1e9
            if best is None or dd < best[0]:
                best = (dd, p)
        p = best[1]
        # heuristic target: nearest tree cell
        k = np.argmin(np.abs(tj * G + top - p['y']) + np.abs(ti * G + left - p['x'])) if len(tj) else None
        h = octile(tj[k], ti[k]) if k is not None else (lambda j, i: 0.0)
        bj0, bj1, bi0, bi1 = pad_cells(p)
        for l in layers:
            blk[l][bj0:bj1 + 1, bi0:bi1 + 1] = False
        path = astar([('B', iy(p['y']), ix(p['x']))], lambda l, j, i: tm[l][j, i],
                     blk, h, layers, via_cells, bend)
        if path is not None:
            plen = sum(math.hypot(a_[1] - b_[1], a_[2] - b_[2]) for a_, b_ in zip(path, path[1:])) * G
            direct = abs(X(path[-1][2]) - p['x']) + abs(Y(path[-1][1]) - p['y'])
            if plen > 2.2 * direct + 6.0 and name_of[net] not in DETOUR_OK:
                log['detour-rejected'] += 1
                path = None
        if path is None and name_of[net] in os.environ.get('DBG', '').split(','):
            from PIL import Image
            for l in layers:
                im = np.full((NY, NX, 3), 255, np.uint8)
                im[blk[l]] = (200, 200, 200)
                im[tm[l]] = (0, 160, 0)
                im[bj0:bj1 + 1, bi0:bi1 + 1] = (255, 0, 0)
                for (vj, vi) in (via_cells or {}):
                    im[max(0, vj - 2):vj + 3, max(0, vi - 2):vi + 3] = (0, 0, 255)
                Image.fromarray(im[::-1] if False else im).save('dbg_%s_%s_%s.png' % (name_of[net].strip('/').replace('/', '_'), p['ref'] + p['num'], l))
            print('DBG', name_of[net], p['ref'], p['num'], 'via_cells', len(via_cells or {}))
        if path is None:
            fails.append((name_of[net], p['ref'], p['num']))
            pads.remove(p)
            ok = False
            continue
        segs = path_to_segments(path)
        for n_, (lay, pts) in enumerate(segs):
            if n_ == 0:
                pts = [(p['x'], p['y'])] + pts[1:]
            add_track(pts, net, w, lay)
        for a_, b_ in zip(path, path[1:]):
            if a_[0] != b_[0]:
                kk = via_cells.pop((a_[1], a_[2]))
                s_ = sites[kk]
                d, dr = via_size(net, s_)
                add_via(s_['x'], s_['y'], net, d, dr)
                site_used.add(kk)
        log['conn'] += 1
    return ok

# ------------------------------------------------------------------ 1. high-current pours
def P1(ref, num):
    return [p for p in padinfo.values() if p['ref'] == ref and p['num'] == num]
def bbu(ps, m=0.0):
    return (min(p['bb'][0] for p in ps) - m, min(p['bb'][1] for p in ps) - m,
            max(p['bb'][2] for p in ps) + m, max(p['bb'][3] for p in ps) + m)
VBC, VB = code('/Power_USB/VBUS_CONN'), code('VBUS')
j1v, f1a, f1b = P1('J1', '1')[0], P1('F1', '1')[0], P1('F1', '2')[0]
u2in = P1('U2', '1') + P1('U2', '2')
u2out = P1('U2', '7') + P1('U2', '8')
ZONES = []
# VBUS_CONN: J1 VBUS pad -> F1 pad 1
a = bbu([j1v, f1a])
zy1, zy2 = max(j1v['bb'][1], f1a['bb'][1]), min(j1v['bb'][3], f1a['bb'][3])
ZONES.append(('B', VBC, j1v['bb'][0], zy1, f1a['bb'][2], zy2, 10))
# VBUS: F1 pad 2 -> U2 VIN pins
uy1, uy2 = min(p['bb'][1] for p in u2in) - 0.05, max(p['bb'][3] for p in u2in) + 0.05
ZONES.append(('B', VB, f1b['bb'][0], max(f1b['bb'][1], uy1 - 1.0), max(p['bb'][2] for p in u2in), min(f1b['bb'][3], uy2 + 1.0), 10))
# +5V: U2 VOUT -> a pad of copper with plane vias
oy1, oy2 = min(p['bb'][1] for p in u2out) - 0.05, max(p['bb'][3] for p in u2out) + 0.05
ox1 = min(p['bb'][0] for p in u2out)
ZONES.append(('B', V5, ox1, oy1 - 0.0, ox1 + 4.0, oy2, 10))
for lay, net, x1, y1, x2, y2, pr in ZONES:
    add_zone(B, net, x1, y1, x2, y2, pr, clr=0.15, minw=0.2)
    stamp_rect('B', x1, y1, x2, y2, net)
# pours must not erase other nets' pads from the raster: re-stamp every foreign pad they cover
for lay, net, x1, y1, x2, y2, pr in ZONES:
    for p in padinfo.values():
        if p['net'] != net and p['bb'][0] < x2 and p['bb'][2] > x1 and p['bb'][1] < y2 and p['bb'][3] > y1:
            if p['round']:
                stamp_disk('B', p['x'], p['y'], (p['bb'][2] - p['bb'][0]) / 2, p['net'] or -1)
            else:
                stamp_rect('B', *p['bb'], p['net'] or -1)
print('pours', [(name_of[z[1]], [round(v, 2) for v in z[2:6]]) for z in ZONES])

# vias into the +5V pour (all free lattice sites inside it, any strip)
n5 = 0
for k, s in enumerate(sites):
    x1, y1, x2, y2 = ZONES[2][2:6]
    if x1 + 0.3 <= s['x'] <= x2 + 1.0 and y1 - 1.0 <= s['y'] <= y2 + 1.0 and site_allowed(V5, s) and k not in site_used:
        d, dr = via_size(V5, s)
        dist = dist_foreign('B', V5)
        if dist[iy(s['y']), ix(s['x'])] >= d / 2 + CLR + MARG:
            add_via(s['x'], s['y'], V5, d, dr); site_used.add(k); n5 += 1
            if not (x1 <= s['x'] <= x2 and y1 <= s['y'] <= y2):
                add_track([(min(max(s['x'], x1), x2), min(max(s['y'], y1), y2)), (s['x'], s['y'])], V5, 0.6)
print('+5V pour vias', n5)
PWR_ENTRY = (ZONES[0][2] - 1.0, top, ZONES[2][4] + 2.5, bot)

# GND vias inside the big J1 GND pad and the U4 exposed pad (via-in-pad)
for ref, num in (('J1', '6'), ('U4', '81')):
    p = P1(ref, num)[0]
    x1, y1, x2, y2 = p['bb']
    for k, s in enumerate(sites):
        if k in site_used:
            continue
        d, dr = via_size(GND, s)
        if not site_allowed(GND, s):
            continue
        if x1 + d / 2 <= s['x'] <= x2 - d / 2 and y1 + d / 2 <= s['y'] <= y2 - d / 2:
            add_via(s['x'], s['y'], GND, d, dr); site_used.add(k); log['via-in-pad'] += 1

# ------------------------------------------------------------------ 2. MCU power fanout (planned)
# U4 sits on a lattice site, so a 5x5 site grid lies under it: the centre 3x3 are the
# exposed-pad GND vias, the outer ring of 16 takes the supply pins (one site per pin group,
# assigned monotonically per side so the inward stubs never cross).
U4X_, U4Y_ = LAY['U4']
FAN = [  # (pins, (dx, dy) site offset)
    (('5',), (-1.6, -3.2)), (('10',), (0.0, -3.2)), (('15',), (1.6, -3.2)),
    (('24',), (3.2, -1.6)), (('29',), (3.2, 0.0)), (('32',), (3.2, 1.6)),
    (('41',), (3.2, 3.2)), (('50',), (1.6, 3.2)), (('51',), (0.0, 3.2)), (('60', '59'), (-1.6, 3.2)),
    (('64',), (-3.2, 3.2)), (('65',), (-3.2, 1.6)), (('69', '68'), (-3.2, 0.0)), (('76',), (-3.2, -1.6)),
]
def route_to_cell(p, net, w, tx, ty, extra_goal=None):
    blk, _ = blocked_map('B', net, w / 2)
    j0, j1, i0, i1 = pad_cells(p)
    blk[j0:j1 + 1, i0:i1 + 1] = False
    tj, ti = iy(ty), ix(tx)
    blk[tj - 3:tj + 4, ti - 3:ti + 4] = False
    goal = (lambda l, j, i: (j, i) == (tj, ti)) if extra_goal is None else extra_goal
    path = astar([('B', iy(p['y']), ix(p['x']))], goal, {'B': blk}, octile(tj, ti), bend=0.3)
    if path is None:
        return False
    segs = path_to_segments(path)
    pts = [(p['x'], p['y'])] + segs[0][1][1:]
    if extra_goal is None:
        pts[-1] = (tx, ty)
    add_track(pts, net, w)
    return True
u4pad = {p['num']: p for p in padinfo.values() if p['ref'] == 'U4'}
U4VIA = {}
# +1V1: four planned vias (two in GND rows flanked by EP vias / ring rows, one per side),
# tied together on In2; In2 is otherwise solid +5V.
V11_PLAN = {'10': (0.0, -3.2), '51': (0.0, 3.2), '32': (3.2, 0.0), '65': (-3.2, 1.6)}
for pn, (dx, dy) in V11_PLAN.items():
    x, y = U4X_ + dx, U4Y_ + dy
    k = site_at(x, y)
    add_via(x, y, V11, 0.5, 0.25); site_used.add(k)
    U4VIA[pn] = (x, y)
    if not route_to_cell(u4pad[pn], V11, 0.2, x, y):
        fails.append(('fanout', 'U4', pn))
# +3V3: square ring on B.Cu between the exposed pad and the pin ring
RR = 2.3
ring = [(U4X_ - RR, U4Y_ - RR), (U4X_ + RR, U4Y_ - RR), (U4X_ + RR, U4Y_ + RR), (U4X_ - RR, U4Y_ + RR), (U4X_ - RR, U4Y_ - RR)]
_before = owner['B'] == V33
add_track(ring, V33, 0.3)
ringmask = (owner['B'] == V33) & ~_before
for p in sorted(u4pad.values(), key=lambda q: int(q['num'])):
    if p['net'] == V33:
        if not route_to_cell(p, V33, 0.25, U4X_, U4Y_, extra_goal=lambda l, j, i: ringmask[j, i]):
            fails.append(('fanout', 'U4', p['num']))
        log['fanout'] += 1
# PGND pin 62: straight to the nearest GND copper later (normal GND handling)

# nothing else may tunnel under the MCU (between its pad ring and the exposed pad)
CHIP_INT = np.zeros((NY, NX), bool)
CHIP_INT[iy(U4Y_ - 4.45):iy(U4Y_ + 4.45) + 1, ix(U4X_ - 4.45):ix(U4X_ + 4.45) + 1] = True

# ------------------------------------------------------------------ 3..5 nets in priority order
SIGW = {'/LED_L_DIN': 0.2, '/LED_R_DIN': 0.2, 'VBUS': 0.4, '/Power_USB/VBUS_CONN': 0.4,
        'Net-(U4-VREG_LX)': 0.25, 'Net-(U4-VREG_AVDD)': 0.25, '+3V3': 0.3, '+1V1': 0.25}
CHANNEL_NETS = {'/LED_DATA_L', '/LED_DATA_R', '/EXT1_DATA', '/EXT2_DATA', '/LED_OE_N'}
EARLY = ['Net-(U4-VREG_LX)', 'Net-(U4-VREG_AVDD)', 'Net-(U4-XIN)', 'Net-(U4-XOUT)', 'Net-(C29-Pad1)', '+1V1']
def net_span(n):
    ps = pads_by_net[n]
    return (max(p['x'] for p in ps) - min(p['x'] for p in ps)) + (max(p['y'] for p in ps) - min(p['y'] for p in ps))
for nm in ('/LED_L_DIN', '/LED_R_DIN'):      # DIN entry vias act as pads of their nets
    n = code(nm)
    for (vx, vy, d, vn) in list(vias):
        if vn == n:
            pads_by_net[n].append(dict(ref='VIA', num='', x=vx, y=vy, bb=(vx - d / 2, vy - d / 2, vx + d / 2, vy + d / 2), round=True, net=n))
sig = [n for n in pads_by_net if n not in (GND, V5, V33, 0) and len(pads_by_net[n]) > 1]
PRIO = json.load(open(PCB + '.prio.json')) if os.path.exists(PCB + '.prio.json') else []
def rank(n):
    nm = name_of[n]
    if nm in PRIO:
        return (0, PRIO.index(nm), 0)
    if nm in EARLY:
        return (1, EARLY.index(nm), 0)
    return (3, 0, net_span(n))
sig.sort(key=rank)
# power block (outside the top lane) is off-limits to the channel nets
chan_block = np.zeros((NY, NX), bool)
chan_block[iy(CHAN[3]) + 1:, ix(CHAN[0]):ix(CHAN[2])] = True
for n in sig:
    nm = name_of[n]
    if nm == '+1V1':
        route_net_tree(n, SIGW[nm])            # pads join the planned DVDD vias / pins on B.Cu
    elif nm in CHANNEL_NETS:
        route_net_tree(n, SIGW.get(nm, 0.15), layers=('B', 'I1'), extra_block=chan_block)
    else:
        route_net_tree(n, SIGW.get(nm, 0.15), layers=('B', 'I1'))
route_net_tree(V33, 0.3, layers=('B', 'I1'))

# GND / +5V pads: a local via if one fits, otherwise the nearest net copper
for net, w in ((GND, 0.3), (V5, 0.4)):
    for p in sorted(pads_by_net[net], key=lambda q: (q['ref'], q['num'])):
        if p['ref'] == 'U4' or (p['ref'], p['num']) in (('J1', '6'), ('U2', '7'), ('U2', '8')):
            continue
        if any(vn == net and p['bb'][0] - d / 2 <= vx <= p['bb'][2] + d / 2 and p['bb'][1] - d / 2 <= vy <= p['bb'][3] + d / 2
               for vx, vy, d, vn in vias):
            continue
        route_pad_to_via(p, w, maxd=2.6)
    route_net_tree(net, w)

# ------------------------------------------------------------------ 6. feed vias + back GND pour
nfeed = collections.Counter()
for k, s in enumerate(sites):
    if k in site_used:
        continue
    c = int(round((s['x'] - P / 2 - X0) / P))
    if c % 2:
        continue
    net = s['strip']
    if not site_allowed(net, s):
        continue
    d, dr = via_size(net, s)
    j, i = iy(s['y']), ix(s['x'])
    a, b = max(0, i - 20), min(NX, i + 21); cc, e = max(0, j - 20), min(NY, j + 21)
    sub = owner['B'][cc:e, a:b]
    foreign = (sub != 0) & (sub != net)
    if foreign.any():
        dd = ndimage.distance_transform_edt(~foreign) * G
        if dd[j - cc, i - a] < d / 2 + CLR + MARG:
            continue
    bad = False
    for l in ('I1', 'I2'):
        sub = owner[l][cc:e, a:b]
        foreign = (sub != 0) & (sub != net)
        if foreign.any() and (ndimage.distance_transform_edt(~foreign) * G)[j - cc, i - a] < d / 2 + CLR + MARG:
            bad = True
    if bad:
        continue
    add_via(s['x'], s['y'], net, d, dr); site_used.add(k)
    nfeed[name_of[net]] += 1
print('feed vias', dict(nfeed))
# strip integrity: every piece of an F.Cu supply strip (between foreign vias / the centre
# seam) must keep at least one same-net via, or the LED pads on it lose supply
def strip_pieces():
    rows = collections.defaultdict(list)
    for k_, s_ in enumerate(sites):
        rows[round(s_['y'], 2)].append(k_)
    via_at = {}
    for vx, vy, d, vn in vias:
        k_ = site_at(vx, vy)
        if k_ is not None:
            via_at[k_] = vn
    out = []
    for y_, ks in rows.items():
        ks.sort(key=lambda k_: sites[k_]['x'])
        piece = []
        for k_ in ks + [None]:
            if k_ is None or (k_ in via_at and via_at[k_] != sites[k_]['strip']) or \
               (piece and sites[k_]['x'] > cx(NCOL // 2) - 0.1 > sites[piece[-1]]['x']):
                if piece:
                    out.append(piece)
                piece = []
                if k_ is not None and not (k_ in via_at and via_at[k_] != sites[k_]['strip']):
                    piece = [k_]
                continue
            piece.append(k_)
        # (sites removed by site_ok_area are simply absent: the strip is continuous there)
    return out, via_at
pieces, via_at = strip_pieces()
added = orphan = 0
for pc in pieces:
    net = sites[pc[0]]['strip']
    if any(via_at.get(k_) == net for k_ in pc):
        continue
    ok_ = False
    dist = dist_foreign('B', net)
    for k_ in pc:
        s_ = sites[k_]
        if k_ in site_used:
            continue
        for d, dr in (via_size(net, s_), (0.45, 0.2)):      # smallest via (board minimum) as fallback
            if via_clear(net, s_, d):
                add_via(s_['x'], s_['y'], net, d, dr); site_used.add(k_); added += 1; ok_ = True
                break
        if ok_:
            break
    if not ok_:
        orphan += 1
        fails.append(('strip', name_of[net], '%.1f,%.1f' % (sites[pc[0]]['x'], sites[pc[0]]['y'])))
print('strip pieces', len(pieces), 'vias added', added, 'orphaned', orphan)

# final connectivity check (planes count as connected)
fails = []
for n, ps in pads_by_net.items():
    if n == 0 or len(ps) < 2 and n not in PLANE_NETS:
        continue
    lays = ('B', 'I1', 'I2')
    best_open = None
    for seed in ([None] if n in PLANE_NETS else ps):
        tm = tree_masks(n, lays, seed)
        open_ = []
        for p in ps:
            j0, j1, i0, i1 = pad_cells(p)
            if not tm['B'][j0:j1 + 1, i0:i1 + 1].any():
                open_.append((name_of[n], p['ref'], p['num']))
        if best_open is None or len(open_) < len(best_open):
            best_open = open_
    fails.extend(best_open)
if not os.environ.get('NOPOUR'):
    add_zone(B, GND, left, top, right, bot, 0, clr=0.2, minw=0.25, thermal=True)

pcbnew.ZONE_FILLER(board).Fill(board.Zones())
pcbnew.SaveBoard(PCB, board, True)
print('tracks', len(new_tracks), 'vias', len(new_vias), dict(log))
print('FAILS', len(fails), fails[:60])
json.dump([list(map(str, f)) + [str(round(q['x'], 2)) + ',' + str(round(q['y'], 2)) for q in padinfo.values() if len(f) > 2 and q['ref'] == f[-2 if f[0] != 'fanout' else 1] and q['num'] == f[-1 if f[0] != 'fanout' else 2]][:1] for f in fails], open(PCB + '.fails.json', 'w'))
