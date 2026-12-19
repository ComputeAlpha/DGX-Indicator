# ---------------------------------------------------------------- back side
# Executed inside build_board.py (shares its globals).
# Functional placement on B.Cu:
#   x  99 ..140  : LED field only (LED_L_DIN runs through to the col-0 via)
#   x 141 ..162  : EXT1/EXT2 solder pads + 74AHCT125 driver
#   x 164 ..199  : USB wire pads (J1), fuse, load switch, 470 uF, LDO, ESD, CC
#   x 199 ..211  : RP2354B (centred on a via-lattice site) + decoupling
#   x 211 ..227  : crystal, buttons, status LED, SWD/UART solder pads
others = [r for r in comps if r not in leds]
for r in others:
    fps[r].SetLayerAndFlip(B)

ymid = (top + bot) / 2
EDGE_M = 0.25                       # courtyard margin to the board edge

def pad(ref, num):
    return [p for p in fps[ref].Pads() if p.GetNumber() == num][0]

def pxy(ref, num):
    v = pad(ref, num).GetPosition(); return (pcbnew.ToMM(v.x), pcbnew.ToMM(v.y))

def crt(r):
    fp = fps[r]
    c = fp.GetCourtyard(B)
    bb = c.BBox() if not c.IsEmpty() else fp.GetBoundingBox(False, False)
    return (pcbnew.ToMM(bb.GetLeft()), pcbnew.ToMM(bb.GetTop()),
            pcbnew.ToMM(bb.GetRight()), pcbnew.ToMM(bb.GetBottom()))

def put(r, x, y, ang=None):
    fp = fps[r]
    if ang is not None:
        fp.SetOrientationDegrees(ang)
    fp.SetPosition(VECTOR2I(MM(x), MM(y)))

def put_crt(r, ang, left=None, right=None, topy=None, boty=None, cy=None, cxx=None):
    """place r with orientation ang so its courtyard edge lands where asked"""
    put(r, 150, 105, ang)
    l, t, rr, bb = crt(r)
    x, y = 150, 105
    if left is not None:  x += left - l
    if right is not None: x += right - rr
    if cxx is not None:   x += cxx - (l + rr) / 2
    if topy is not None:  y += topy - t
    if boty is not None:  y += boty - bb
    if cy is not None:    y += cy - (t + bb) / 2
    put(r, x, y)

placed = {}
def commit(r):
    placed[r] = crt(r)

KEEP = []                                           # (x1,y1,x2,y2) part keep-outs
for col in (0, 40):                                 # DIN entry vias
    vx = cx(col) - 0.55
    KEEP.append((vx - 0.8, top, vx + 0.8, ry(0) + 1.6))
CHANNEL = (162.0, top, 200.6, ry(0) + 0.95)         # free lane for driver signals over the power block
KEEP.append(CHANNEL)
# routing corridors kept free of parts (escape lanes around the MCU)
CORR = [(197.9, top, 200.9, 102.7),      # driver lines leave the MCU's top-left corner
        (185.5, 104.85, 199.4, 106.3),   # PWR_EN, VBUS_SENSE lane (the USB lines use In1 over the power block)
        (196.8, 106.75, 200.9, 107.65),  # USB D+/D- exit
        (198.6, 103.55, 200.9, 104.05),  # QSPI_SS exit
        (212.0, 106.35, 221.8, 108.15)]  # SWD/RUN/UART lane to the debug pads
KEEP.extend(CORR)

def overlaps(bb, others_, gap=0.15):
    for o in others_:
        if bb[0] < o[2] + gap and bb[2] > o[0] - gap and bb[1] < o[3] + gap and bb[3] > o[1] - gap:
            return True
    return False

def inside(bb):
    return (bb[0] >= left + EDGE_M and bb[2] <= right - EDGE_M and
            bb[1] >= top + EDGE_M and bb[3] <= bot - EDGE_M)

def ok_here(r):
    bb = crt(r)
    return inside(bb) and not overlaps(bb, placed.values()) and not overlaps(bb, KEEP, 0.0)

# ------------------------------------------------------------ anchors
# RP2354B: centre on a via-lattice site so the 5x5 site grid lands inside the
# pad ring (EP GND vias + an inner ring of power vias)
U4X, U4Y = cx(66) + P / 2, ry(3) + P / 2          # (206.4, 105.6)
best = None
for ang in (0, 90, 180, 270):
    put('U4', U4X, U4Y, ang)
    side61 = sum(pxy('U4', str(n))[0] for n in range(61, 81)) / 20
    side1 = sum(pxy('U4', str(n))[1] for n in range(1, 21)) / 20
    if side61 < U4X - 3:                            # USB/LED-data side faces the power block
        best = ang
        break
put('U4', U4X, U4Y, best)
commit('U4')

# USB wire pads: bottom-left of the power block, VBUS pad on the right end
put_crt('J1', 0, left=164.5, boty=bot - EDGE_M)
if pxy('J1', '1')[0] < pxy('J1', '5')[0]:
    put_crt('J1', 180, left=164.5, boty=bot - EDGE_M)
commit('J1')
jv = pxy('J1', '1')
# PTC fuse right of the VBUS pad, same height
put_crt('F1', 0, left=placed['J1'][2] + 0.25, cy=jv[1])
commit('F1')
# load switch: VIN pins (1,2) towards the fuse
for ang in (0, 180, 90, 270):
    put_crt('U2', ang, left=placed['F1'][2] + 0.2, cy=jv[1])
    if pxy('U2', '1')[0] < fps['U2'].GetPosition().x / 1e6 - 0.3:
        break
commit('U2')
# bulk 470 uF: LED-supply reservoir on the +5V/GND planes, out in the empty LED-field back
put('C3', 125.6, ymid, 0)
commit('C3')

# driver + extension pads
put_crt('U5', 0, cxx=155.5, cy=ymid)
commit('U5')
EXT_X = (143.4, 148.2)
EXT = [('TP7', EXT_X[0], ry(0) + 0.9, 'EXT1'), ('TP8', EXT_X[0], ry(4) - 0.4, 'GND'),
       ('TP9', EXT_X[1], ry(0) + 0.9, 'EXT2'), ('TP10', EXT_X[1], ry(4) - 0.4, 'GND')]
# debug pads at the right end: Pico-probe order SWCLK/GND/SWDIO and TX/RX + RUN
# order follows the MCU pins (SWCLK, SWDIO, RUN, TX, RX) so the five lines fan out without crossing
DBG = [('TP1', 226.0, 100.9, 'SWCLK'), ('TP3', 226.0, 105.6, 'GND'), ('TP5', 226.0, 110.3, 'TX'),
       ('TP2', 222.6, 100.9, 'SWDIO'), ('TP4', 222.6, 105.6, 'RUN'), ('TP6', 222.6, 110.3, 'RX')]
PAD_LABELS = []
for r, x, y, lab in EXT + DBG:
    put(r, x, y, 0)
    commit(r)
    PAD_LABELS.append((r, x, y, lab))
# reserve label areas: under the EXT pads, left of the debug pads (vertical text)
LBL = {}
for r, x, y, lab in PAD_LABELS:
    if r in ('TP7', 'TP8', 'TP9', 'TP10'):
        LBL[r] = (x, y + 1.55, 0)
        KEEP.append((x - 1.9, y + 0.8, x + 1.9, y + 2.1))
    else:
        LBL[r] = (x - 1.6, y, 90)
        KEEP.append((x - 2.1, y - 2.0, x - 1.0, y + 2.0))

# ------------------------------------------------------------ satellites
FIXT = {'U3': (186.0, 102.6), 'C1': (183.0, 102.6), 'R4': (189.0, 102.6), 'SW1': (176.0, 102.6), 'SW2': (216.0, 110.1),
        'Y1': (215.8, 103.6), 'D2': (215.4, 100.4), 'L1': (199.7, 108.6), 'R14': (196.6, 101.7), 'R12': (218.2, 100.4), 'R13': (213.2, 101.6),
        'C4': (108.0, 105.6), 'C5': (114.4, 105.6), 'C6': (134.0, 102.4), 'C7': (134.0, 108.8),
        'R9': (193.2, 101.9), 'R6': (195.4, 110.6),
        'D1': (181.6, 107.4), 'R3': (186.31, 107.94)}
# L1: pad 1 (LX) faces pin 63; R6/R9 out of the MCU's left flank; D1 (TVS) on the connector side of F1,
# clear of the U2 ON escape
# USBLC6 (U1): middle pin row on a GND lattice row, so VBUS (pin 5) and GND (pin 2) each reach a
# lattice via with a short stub (pin 5 sits between the two I/O pairs: no single-layer escape)
FIXC = {'U1': (171.8, 105.6, 180)}
FIXKEEP = {'U1': [(169.0, 105.0, 170.0, 106.2), (173.8, 105.0, 174.95, 106.2)]}   # its two lattice vias
def place_near(r, tx, ty, hint=None, rots=(0, 90, 180, 270), maxr=9.0, step=0.1, quiet=False):
    """first-fit spiral search; score = distance of the hint pad to (tx,ty)"""
    best = None
    fp = fps[r]
    rings = int(maxr / step)
    for k in range(rings + 1):
        rad = k * step
        if best is not None and rad > best[0] + 0.6:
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
        if not quiet:
            issues.append(('no room', r))
        return False
    put(r, best[1], best[2], best[3])
    commit(r)
    return True

def toward(ref, num, d=1.2):
    """a point d mm outside pad (ref,num), away from the part centre"""
    px, py = pxy(ref, num)
    c = fps[ref].GetPosition(); cxp, cyp = pcbnew.ToMM(c.x), pcbnew.ToMM(c.y)
    vx, vy = px - cxp, py - cyp
    if abs(vx) > abs(vy):
        return (px + math.copysign(d, vx), py)
    if ref == 'U4':                       # no room above/below the QFN: go to the nearer flank
        return (cxp + math.copysign(6.6, vx if abs(vx) > 0.1 else -1), cyp + math.copysign(3.3, vy))
    return (px, py + math.copysign(d, vy))

SAT = [
    # MCU core supply first (shortest loops matter most)
    ('L1', ('U4', '63'), '1'), ('C24', ('L1', '2'), '1'), ('C23', ('U4', '61'), '1'),
    ('R6', ('U4', '61'), '2'),
    ('Y1', ('U4', '30'), '1'), ('C28', ('Y1', '1'), '1'), ('C29', ('Y1', '3'), '1'),
    ('R11', ('U4', '31'), '2'),
    ('SW2', ('U4', '35'), '2'), ('D2', ('U4', '26'), '4'),
    ('C11', ('U4', '64'), '1'), ('C12', ('U4', '68'), '1'), ('C13', ('U4', '76'), '1'),
    ('C14', ('U4', '24'), '1'), ('C15', ('U4', '29'), '1'),
    ('C25', ('L1', '2'), '1'), ('C26', ('L1', '2'), '1'),
    ('R9', ('U4', '75'), '1'), ('R14', ('U4', '3'), '2'),
    ('R10', ('U4', '35'), '2'), ('R13', ('U4', '26'), '1'),
    ('C16', ('U4', '5'), '1'), ('C17', ('U4', '15'), '1'), ('C18', ('U4', '41'), '1'),
    ('C19', ('U4', '50'), '1'), ('C20', ('U4', '59'), '1'), ('C27', ('L1', '2'), '1'),
    ('C27', None, None),
    ('C21', ('U4', '10'), '1'), ('C22', ('U4', '64'), '1'),
    ('D2', ('R13', '2'), '4'), ('R12', ('D2', '3'), '2'),
    # power block: USB protection first, right at the pads
    ('D1', ('J1', '1'), '1'),
    ('U1', ('J1', '2'), '3'), ('R1', ('J1', '4'), '1'), ('R2', ('J1', '5'), '1'),
    ('R7', ('U1', '4'), '1'), ('R8', ('U1', '6'), '1'),
    ('U3', ('U4', '64'), '5'), ('C10', ('U3', '5'), '1'), ('C1', ('U3', '1'), '1'),
    ('C9', ('U2', '1'), '1'), ('C2', ('U2', '6'), '1'),
    ('R3', ('U2', '3'), '1'),
    ('C4', ('U2', '8'), '1'), ('C5', ('U2', '8'), '1'), ('C6', ('U2', '8'), '1'), ('C7', ('U2', '8'), '1'),
    ('R4', ('U4', '53'), '2'), ('R5', ('R4', '2'), '1'), ('C8', ('R4', '2'), '1'),
    ('SW1', ('R9', '2'), '2'),
    # driver
    ('C30', ('U5', '14'), '1'),
    ('R15', ('U5', '3'), '1'), ('R16', ('U5', '6'), '1'), ('R17', ('U5', '8'), '1'), ('R18', ('U5', '11'), '1'),
    ('R19', ('R15', '1'), '1'), ('R20', ('R16', '1'), '1'), ('R21', ('R17', '1'), '1'), ('R22', ('R18', '1'), '1'),
    ('D3', ('TP7', '1'), '2'), ('D4', ('TP9', '1'), '2'),
]
done = set(placed)
for r, tgt, hint in SAT:
    if r in done or tgt is None:
        continue
    if r in FIXC:                                   # exact spot: see FIXC
        put(r, *FIXC[r])
        assert ok_here(r), r
        commit(r); done.add(r)
        KEEP.extend(FIXKEEP.get(r, []))
        continue
    tx, ty = toward(*tgt) if tgt[0] == 'U4' else pxy(*tgt)
    if r in FIXT:
        tx, ty = FIXT[r]
    if not place_near(r, tx, ty, hint, quiet=True):
        place_near(r, tx, ty, hint, maxr=30.0, step=0.25)
    done.add(r)
missing = [r for r in others if r not in placed]
if missing:
    issues.append(('unplaced', missing))
print('placement issues', [i for i in issues if i[0] in ('no room', 'unplaced', 'C3 overlaps U4')])

# ------------------------------------------------------------ +3V3 island (In2)
# covers the RP2354B and its decoupling; +5V keeps >=2 mm bands above/below
mcu_parts = ['U4', 'L1', 'C11', 'C12', 'C13', 'C14', 'C15', 'C16', 'C17', 'C18', 'C19', 'C20', 'C21',
             'C22', 'C23', 'C24', 'C25', 'C26', 'C27', 'R6']
mcu_parts = [r for r in mcu_parts if r in placed]
ix1 = min(placed[r][0] for r in mcu_parts) - 0.3
ix2 = max(placed[r][2] for r in mcu_parts) + 0.3
ISLAND = (ix1, U4Y - 3.75, ix2, U4Y + 3.75)
# (no +3V3 island: a foreign-net via would sever the LED supply strips on F.Cu)

# ------------------------------------------------------------ silkscreen
# small passives: reference only on B.Fab; ICs/connectors/buttons keep a 0.8 mm
# reference; every solder pad gets a function label
SHOW = {'U1', 'U2', 'U3', 'U4', 'U5', 'J1', 'F1', 'C3', 'SW1', 'SW2', 'D2', 'Y1', 'L1'}
for r in others:
    fp = fps[r]
    ref = fp.Reference()
    ref.SetTextSize(VECTOR2I(MM(0.8), MM(0.8)))
    ref.SetTextThickness(MM(0.15))
    fp.Value().SetVisible(False)
    if r in SHOW:
        ref.SetLayer(pcbnew.B_SilkS)
        ref.SetVisible(True)
    else:
        ref.SetLayer(pcbnew.B_Fab)
        ref.SetVisible(True)
    if r.startswith('TP'):
        ref.SetLayer(pcbnew.B_Fab)
    ref.SetPosition(fp.GetPosition())
    ref.SetTextAngleDegrees(0)
    ref.SetMirrored(True)

def silk(text, x, y, size=0.8, ang=0):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(text)
    t.SetLayer(pcbnew.B_SilkS)
    t.SetTextSize(VECTOR2I(MM(size), MM(size)))
    t.SetTextThickness(MM(0.15))
    t.SetPosition(VECTOR2I(MM(x), MM(y)))
    t.SetTextAngleDegrees(ang)
    t.SetMirrored(True)
    board.Add(t)
    return t

for r, x, y, lab in PAD_LABELS:
    lx, ly, la = LBL[r]
    silk(lab, lx, ly, 0.8, la)
SILK_FUNC = {'SW1': 'BOOT', 'SW2': 'RESET', 'D2': 'STAT'}
for r, lab in SILK_FUNC.items():
    if r not in placed:
        continue
    fps[r].Reference().SetVisible(False)
    l, t_, rr, bb = placed[r]
    silk(lab, (l + rr) / 2, (t_ + bb) / 2, 0.8)
