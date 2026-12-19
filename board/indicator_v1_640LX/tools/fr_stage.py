#!/usr/bin/env python3
"""Stages of route_back.py used around Freerouting.
  fr_stage.py pre  BOARD : 3 A pours, via-in-pad, GND/+5V pad stubs to lattice vias, save
  fr_stage.py post BOARD : after the SES import: feed vias, strip integrity, back GND pour, fill
"""
import sys, os
STAGE, BOARD = sys.argv[1], sys.argv[2]
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'route_back.py')).read()
M1 = '# ------------------------------------------------------------------ 1. high-current pours'
M2 = '# ------------------------------------------------------------------ 2. MCU power fanout (planned)'
M6 = '# ------------------------------------------------------------------ 6. feed vias + back GND pour'
head, rest = src.split(M1)
pours, rest = rest.split(M2)
tail = rest.split(M6)[1]
sys.argv = ['route_back.py', BOARD]
g = {'__name__': 'route_back'}
exec(compile(head, 'route_back:head', 'exec'), g)
if STAGE == 'pre':
    exec(compile(pours, 'route_back:pours', 'exec'), g)
    exec(compile('''
# GND / +5V pads: a short stub to a via on a matching lattice site (planes do the rest)
for net, w in ((GND, 0.3), (V5, 0.4)):
    for p in sorted(pads_by_net[net], key=lambda q: (q['ref'], q['num'])):
        if p['ref'] == 'U4' or (p['ref'], p['num']) in (('J1', '6'), ('U2', '7'), ('U2', '8')):
            continue
        if any(vn == net and p['bb'][0] - d / 2 <= vx <= p['bb'][2] + d / 2 and p['bb'][1] - d / 2 <= vy <= p['bb'][3] + d / 2
               for vx, vy, d, vn in vias):
            continue
        if not route_pad_to_via(p, w, maxd=2.6):
            fails.append((name_of[net], p['ref'], p['num']))
# every F.Cu supply strip piece (row x half) gets 3 own-net feed vias now, spread along it, so
# Freerouting routes around them (a long lane along a row can otherwise take every site)
import collections as _c
seam = cx(NCOL // 2) - 0.1
rows = _c.defaultdict(list)
for k_, s_ in enumerate(sites):
    rows[(round(s_['y'], 2), s_['x'] > seam)].append(k_)
npre = 0
for key, ks in sorted(rows.items()):
    ks.sort(key=lambda k_: sites[k_]['x'])
    net = sites[ks[0]]['strip']
    have = [k_ for k_ in ks if any(vn == net and abs(vx - sites[k_]['x']) < 0.3 and abs(vy - sites[k_]['y']) < 0.3
                                   for vx, vy, d, vn in vias)]
    for f in (1 / 6, 1 / 2, 5 / 6):
        if len(have) >= 3:
            break
        tx = sites[ks[0]]['x'] + f * (sites[ks[-1]]['x'] - sites[ks[0]]['x'])
        if any(abs(sites[h]['x'] - tx) < 8 for h in have):
            continue
        for k_ in sorted(ks, key=lambda k_: abs(sites[k_]['x'] - tx)):
            s_ = sites[k_]
            d, dr = via_size(net, s_)
            if k_ not in site_used and via_clear(net, s_, d):
                add_via(s_['x'], s_['y'], net, d, dr); site_used.add(k_); have.append(k_); npre += 1
                break
print('pre: strip feed vias', npre)
pcbnew.SaveBoard(PCB, board, True)
print('pre: tracks', len(new_tracks), 'vias', len(new_vias), dict(log))
print('pre: pads left for Freerouting', len(fails))
''', 'pre', 'exec'), g)
else:
    exec(compile(tail, 'route_back:tail', 'exec'), g)
