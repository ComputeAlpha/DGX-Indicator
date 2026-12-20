# ---------------------------------------------------------------- back side
# Executed inside build_board.py (shares its globals).
#   x 100 .. 112 : LED data entry (R11), bulk C2, crystal side of the MCU
#   x 112 .. 124 : RP2354A + decoupling ring
#   x 124 .. 172 : status LED, debug / boot pads (bottom bezel), free
#   x 172 .. 190 : USB wire pads (J1, bottom edge), LDO + caps above it
others = [r for r in comps if r not in leds]
for r in others:
    fps[r].SetLayerAndFlip(B)

EDGE_M = 0.35                         # courtyard margin to the board edge

def pad(ref, num): return [p for p in fps[ref].Pads() if p.GetNumber() == num][0]
def pxy(ref, num):
    v = pad(ref, num).GetPosition(); return (pcbnew.ToMM(v.x), pcbnew.ToMM(v.y))
def crt(r):
    fp = fps[r]
    c = fp.GetCourtyard(pcbnew.B_CrtYd)
    bb = c.BBox() if c.OutlineCount() else fp.GetBoundingBox(False)
    return (pcbnew.ToMM(bb.GetLeft()), pcbnew.ToMM(bb.GetTop()), pcbnew.ToMM(bb.GetRight()), pcbnew.ToMM(bb.GetBottom()))
def put(r, x, y, ang=None):
    if ang is not None:
        fps[r].SetOrientationDegrees(ang)
    fps[r].SetPosition(VECTOR2I(MM(x), MM(y)))
def put_crt(r, ang, left_=None, right_=None, topy=None, boty=None, cy=None, cxx=None):
    put(r, 150, 107, ang)
    l, t, rr, bb = crt(r); x, y = 150, 107
    if left_ is not None: x += left_ - l
    if right_ is not None: x += right_ - rr
    if cxx is not None: x += cxx - (l + rr) / 2
    if topy is not None: y += topy - t
    if boty is not None: y += boty - bb
    if cy is not None: y += cy - (t + bb) / 2
    put(r, x, y)

placed = {}
def commit(r): placed[r] = crt(r)
# through vias already on the board (rail vias, data entry) are obstacles for back parts
KEEP = [(x - d / 2 - 0.15, y - d / 2 - 0.15, x + d / 2 + 0.15, y + d / 2 + 0.15) for x, y, d, n in VIAS]
def overlaps(bb, others_, gap=0.1):
    return any(bb[0] < o[2] + gap and bb[2] > o[0] - gap and bb[1] < o[3] + gap and bb[3] > o[1] - gap for o in others_)
def inside(bb):
    return bb[0] >= LEFT + EDGE_M and bb[2] <= RIGHT - EDGE_M and bb[1] >= TOP + EDGE_M and bb[3] <= BOT - EDGE_M
def ok_here(r):
    bb = crt(r)
    return inside(bb) and not overlaps(bb, placed.values()) and not overlaps(bb, KEEP, 0.0)

def place_near(r, tx, ty, hint=None, rots=(0, 90, 180, 270), maxr=10.0, step=0.15):
    best = None
    for k in range(int(maxr / step) + 1):
        rad = k * step
        if best is not None and rad > best[0] + 0.8:
            break
        n = max(1, int(2 * math.pi * rad / step))
        for i in range(n):
            a = 2 * math.pi * i / n
            x, y = tx + rad * math.cos(a), ty + rad * math.sin(a)
            for ang in rots:
                put(r, x, y, ang)
                if not ok_here(r):
                    continue
                hx, hy = pxy(r, hint) if hint else (x, y)
                sc = math.hypot(hx - tx, hy - ty) + 0.25 * rad
                if best is None or sc < best[0]:
                    best = (sc, x, y, ang)
    if best is None:
        issues.append(('no room', r)); return False
    put(r, best[1], best[2], best[3]); commit(r); return True

def toward(ref, num, d=1.0):
    """point d mm outward from the centre of ref, beyond pad num"""
    cxm, cym = pcbnew.ToMM(fps[ref].GetPosition().x), pcbnew.ToMM(fps[ref].GetPosition().y)
    px_, py_ = pxy(ref, num)
    vx, vy = px_ - cxm, py_ - cym
    L = math.hypot(vx, vy) or 1
    return px_ + vx / L * d, py_ + vy / L * d

# ------------------------------------------------------------ anchors
import os
U2X, U2Y = float(os.environ.get('U2X', 117.0)), YC
RING_D = float(os.environ.get('RING_D', 1.8))
best = None
for ang in (0, 90, 180, 270):
    put('U2', U2X, U2Y, ang)
    # UART/LED-data pins (2-4) on the right (toward the debug pads), SWD/RUN/XTAL (21-26) at the bottom
    # UART (2,3) right -> debug pads, SWD (24,25) bottom, USB (51,52) top -> J1, LED data/status (36,37) left -> LED1
    sc = pxy('U2', '3')[0] + pxy('U2', '25')[1] - pxy('U2', '51')[1] - pxy('U2', '36')[0]
    if best is None or sc > best[0]:
        best = (sc, ang)
put('U2', U2X, U2Y, best[1]); commit('U2')

# USB wire pads on the top edge right of the MCU: data/CC pads toward the MCU, VBUS/GND at the far end
J1_LEFT = float(os.environ.get('J1L', 130.0))
put_crt('J1', 0, left_=J1_LEFT, topy=TOP + EDGE_M)
if pxy('J1', '1')[0] < pxy('J1', '5')[0]:
    put_crt('J1', 180, left_=J1_LEFT, topy=TOP + EDGE_M)
commit('J1')
# rail vias straight under the J1 power pads; VBUS pad -> +5V rail via on the back
vx_, vy_ = pxy('J1', '1'); gx_, gy_ = pxy('J1', '6')
via(gx_, Y_GND, 'GND'); via(vx_, Y_5V, '+5V')
track([(vx_, vy_), (vx_, Y_5V)], '+5V', 0.8, B)
KEEP.append((vx_ - 0.6, vy_, vx_ + 0.6, Y_5V + 0.6))
KEEP.append((gx_ - 0.6, Y_GND - 0.6, gx_ + 0.6, Y_GND + 0.6))

# ------------------------------------------------------------ MCU ring
RING = [('C14', '49', '1'), ('C19', '46', '1'), ('C15', '50', '1'),
        ('C5', '1', '1'), ('C6', '11', '1'), ('C7', '20', '1'), ('C8', '30', '1'), ('C9', '38', '1'),
        ('C10', '45', '1'), ('C11', '44', '1'), ('C12', '53', '1'), ('C13', '54', '1'),
        ('C16', '6', '1'), ('C17', '23', '1'), ('C18', '39', '1')]
SIGPINS = ('2', '3', '36', '21', '22', '24', '25', '26', '27', '51', '52', '60')
LANES = []
cxu, cyu = pcbnew.ToMM(fps['U2'].GetPosition().x), pcbnew.ToMM(fps['U2'].GetPosition().y)
for sp_ in SIGPINS:
    x_, y_ = pxy('U2', sp_)
    if abs(x_ - cxu) > abs(y_ - cyu):          # left/right side pin: horizontal lane
        x2_ = x_ + (2.6 if x_ > cxu else -2.6)
        LANES.append((min(x_, x2_), y_ - 0.22, max(x_, x2_), y_ + 0.22))
    else:
        y2_ = y_ + (2.6 if y_ > cyu else -2.6)
        LANES.append((x_ - 0.22, min(y_, y2_), x_ + 0.22, max(y_, y2_)))
# signal parts first, right at their pins
# USB series resistors: upright, straight above/below their pins, pre-routed (fixed for the router)
(u1x, u1y), (u2x, u2y) = pxy('U2', '51'), pxy('U2', '52')
up = -1 if u1y < cyu else 1                     # pins on the top (-1) or bottom (+1) side
order = sorted((('R3', u1x), ('R4', u2x)), key=lambda t: t[1])
(p46x, p46y), (p48x, p48y) = pxy('U2', '46'), pxy('U2', '48')
sgn = 1 if p48x > p46x else -1                  # L1 sits beyond pin 46, away from the USB pins
USB_SHIFT = sgn * 0.5
for (r, ux), dx in zip(order, (-0.85, 0.85)):
    xr = (u1x + u2x) / 2 + dx + USB_SHIFT
    put(r, xr, u1y + up * 2.15, 90)
    if (pxy(r, '2')[1] - pxy(r, '1')[1]) * up > 0:        # pad 2 (MCU side) must face the MCU
        put(r, xr, u1y + up * 2.15, 270)
    commit(r)
    p2 = pxy(r, '2')
    track([(ux, u1y), (ux, u1y + up * 0.55), (p2[0], p2[1] - up * 0.0)], padnet[(r, '2')], 0.2, B)
# VREG_AVDD (pin 46) drops to a via right away, so VREG_LX (pin 48) can pass above it to L1
avx, avy = p46x - sgn * 0.55, p46y + up * 0.8
track([(p46x, p46y), (p46x, p46y + up * 0.3), (avx, avy)], padnet[('U2', '46')], 0.2, B)
via(avx, avy, padnet[('U2', '46')])
KEEP.append((avx - 0.5, avy - 0.5, avx + 0.5, avy + 0.5))
# L1 horizontal, pad 2 (LX) toward the MCU, at the height the LX track will run
LXY = p48y + up * 1.45
for ang in (0, 90, 180, 270):
    put('L1', 100, 100, ang)
    a1, a2 = pxy('L1', '1'), pxy('L1', '2')
    if abs(a1[1] - a2[1]) < 0.01 and (a2[0] - a1[0]) * sgn > 0:
        break
c1 = pcbnew.ToMM(fps['L1'].GetPosition().x), pcbnew.ToMM(fps['L1'].GetPosition().y)
off = pxy('L1', '2')[0] - c1[0], pxy('L1', '2')[1] - c1[1]
put('L1', avx - sgn * 1.25 - off[0], LXY + up * 0.25 - off[1])
commit('L1')
# exposed pad: GND vias on the front GND rail line, touching the EP top edge (inside the pin ring)
for dxv in (-1.0, 1.0):
    via(U2X + dxv, Y_GND, 'GND')
    KEEP.append((U2X + dxv - 0.45, Y_GND - 0.45, U2X + dxv + 0.45, Y_GND + 0.45))
for r, upin, own in (('R7', '60', '1'), ('R8', '26', '2'), ('R11', '36', '1'), ('R6', '22', '2')):
    tx, ty = toward('U2', upin, 2.4); place_near(r, tx, ty, own)
KEEP.extend(LANES)
for r, upin, own in RING:
    tx, ty = toward('U2', upin, RING_D)
    place_near(r, tx, ty, own)
tx, ty = pxy('C19', '1'); place_near('R5', tx, ty, '2')
# crystal between XIN/XOUT
(ax, ay), (bx, by) = pxy('U2', '21'), pxy('U2', '22')
tx, ty = toward('U2', '21', 3.2); place_near('Y1', (tx + toward('U2', '22', 3.2)[0]) / 2, (ty + toward('U2', '22', 3.2)[1]) / 2)
tx, ty = pxy('Y1', '1'); place_near('C20', tx, ty, '1')
tx, ty = pxy('Y1', '3'); place_near('C21', tx, ty, '1')
# USB series resistors at the MCU
for l_ in LANES:
    KEEP.remove(l_)
# bulk cap at the left rail end
place_near('C2', X_R0 + 0.2, Y_5V + 2.0, '1')

# ------------------------------------------------------------ power: LDO between MCU and J1
place_near('C1', vx_, Y_5V - 2.0, '1')
place_near('U1', J1_LEFT - 3.0, TOP + 2.5)
tx, ty = pxy('U1', '1'); place_near('C3', tx, ty, '1')
tx, ty = pxy('U1', '5'); place_near('C4', tx, ty, '1')
for r, jp in (('R1', '4'), ('R2', '5')):
    tx, ty = pxy('J1', jp); place_near(r, tx, ty + 3.6, '1')

# ------------------------------------------------------------ status LED (MCU side of GPIO25) + pads
tx, ty = toward('U2', '27', 4.0); place_near('D1', tx, ty)
tx, ty = pxy('D1', '3'); place_near('R9', tx, ty, '2')
tx, ty = pxy('D1', '4'); place_near('R10', tx, ty, '1')
# debug / boot pads in a row along the bottom bezel, MCU-pin order
TPX0 = 128.0
for k, r in enumerate(('TP1', 'TP2', 'TP3', 'TP4', 'TP5', 'TP6', 'TP7')):
    place_near(r, TPX0 + 3.0 * k, BOT - 1.6)

for r in others:
    if r not in placed:
        issues.append(('unplaced', r))
for r in others:
    fps[r].Reference().SetVisible(False) if r.startswith('C') or r.startswith('R') else None
