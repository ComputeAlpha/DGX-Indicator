#!/usr/bin/env python3
"""Pads the DRC reports as starved_thermal (too few spokes reach them through a crowded
pour) get a solid zone connection instead of a thermal relief; zones are refilled.
usage: fr_fix_thermals.py board.kicad_pcb drc.json"""
import sys, json, re, pcbnew
PCB, DRC = sys.argv[1], sys.argv[2]
want = set()
for v in json.load(open(DRC))['violations']:
    if v['type'] != 'starved_thermal':
        continue
    for it in v['items']:
        m = re.match(r'Pad (\S+) \[.*\] of (\S+) on', it['description'])
        if m:
            want.add((m.group(2), m.group(1)))
b = pcbnew.LoadBoard(PCB)
done = []
for fp in b.GetFootprints():
    for p in fp.Pads():
        if (fp.GetReference(), p.GetNumber()) in want:
            p.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
            done.append(fp.GetReference() + '.' + p.GetNumber())
if done:
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    pcbnew.SaveBoard(PCB, b, True)
print('solid zone connection for', done)
