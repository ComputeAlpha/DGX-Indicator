#!/usr/bin/env python3
"""Prepare the board for Freerouting and export the Specctra DSN.
 - existing tracks/vias (front LED row, rails, rail vias) are locked -> fixed in Freerouting
 - copper pours are removed while routing (fr_finish.py re-adds them)
 - temporary rule area FR_TMP over the front LED band: no tracks on F.Cu, no vias
"""
import sys, json, pcbnew
PCB, DSN = sys.argv[1], sys.argv[2]
LAY = json.load(open(PCB.replace('.kicad_pcb', '.layout.json')))
b = pcbnew.LoadBoard(PCB)
MM = pcbnew.FromMM
for t in b.GetTracks():
    t.SetLocked(True)
pours = [z for z in b.Zones() if not z.GetIsRuleArea()]
x1, y1, x2, y2 = LAY['BAND']
YG, Y5 = LAY['Y_GND'], LAY['Y_5V']
def area(name, rect, tracks, vias):
    z = pcbnew.ZONE(b); z.SetIsRuleArea(True); z.SetZoneName(name)
    z.SetLayer(pcbnew.F_Cu)
    z.SetDoNotAllowTracks(tracks); z.SetDoNotAllowVias(vias)
    z.SetDoNotAllowPads(False); z.SetDoNotAllowFootprints(False); z.SetDoNotAllowZoneFills(False)
    o = z.Outline(); o.NewOutline()
    for x, y in ((rect[0], rect[1]), (rect[2], rect[1]), (rect[2], rect[3]), (rect[0], rect[3])):
        o.Append(MM(x), MM(y))
    b.Add(z)
# no new front tracks anywhere in the LED band (rails included)
area('FR_TMP_BAND', (x1, y1, x2, y2), True, False)
# no vias between the rails; vias ON a rail are fine (a foreign-net via would hit the fixed rail track)
area('FR_TMP_BANDV', (x1, YG + 0.42, x2, Y5 - 0.42), False, True)
# board-edge strips (Freerouting does not apply KiCad's copper-to-edge clearance)
E = 0.45
L, T, R, B_ = LAY['LEFT'], LAY['TOP'], LAY['RIGHT'], LAY['BOT']
for k, (ax, ay, bx, by) in enumerate(((L, T, R, T + E), (L, B_ - E, R, B_), (L, T, L + E, B_), (R - E, T, R, B_))):
    for lay in (pcbnew.F_Cu, pcbnew.B_Cu):
        z = pcbnew.ZONE(b); z.SetIsRuleArea(True); z.SetZoneName('FR_TMP_EDGE%d' % k)
        z.SetLayer(lay); z.SetDoNotAllowTracks(True); z.SetDoNotAllowVias(True)
        z.SetDoNotAllowPads(False); z.SetDoNotAllowFootprints(False); z.SetDoNotAllowZoneFills(False)
        o = z.Outline(); o.NewOutline()
        for x, y in ((ax, ay), (bx, ay), (bx, by), (ax, by)):
            o.Append(MM(x), MM(y))
        b.Add(z)
for zz in pours:   # remove last: SWIG wrappers misbehave after Remove
    b.Remove(zz)
pcbnew.SaveBoard(PCB, b, True)
ok = pcbnew.ExportSpecctraDSN(b, DSN)
print('DSN export', ok, DSN)
