#!/usr/bin/env python3
"""Import the Freerouting session and undo fr_prep.py's temporary changes:
remove the FR_TMP rule areas, re-add the full In1 GND / In2 +5V planes, unlock tracks."""
import sys, json, pcbnew
PCB, SES = sys.argv[1], sys.argv[2]
LAY = json.load(open(PCB.replace('.kicad_pcb', '.layout.json')))
b = pcbnew.LoadBoard(PCB)
MM = pcbnew.FromMM
left, right, top, bot = LAY['left'], LAY['right'], LAY['top'], LAY['bot']
n0 = sum(1 for _ in b.GetTracks())
ok = pcbnew.ImportSpecctraSES(b, SES)
nw = 0
for t in b.GetTracks():
    t.SetLocked(False)
    if t.GetClass() == 'PCB_TRACK' and t.GetWidth() < pcbnew.FromMM(0.1):
        t.SetWidth(pcbnew.FromMM(0.1)); nw += 1
gnd, v5 = b.GetNetsByName()['GND'].GetNetCode(), b.GetNetsByName()['+5V'].GetNetCode()
tmp = [z for z in b.Zones() if z.GetZoneName().startswith('FR_TMP')]
for lay, net in ((pcbnew.In1_Cu, gnd), (pcbnew.In2_Cu, v5)):
    z = pcbnew.ZONE(b); z.SetLayer(lay); z.SetNetCode(net)
    o = z.Outline(); o.NewOutline()
    for x, y in ((left, top), (right, top), (right, bot), (left, bot)):
        o.Append(MM(x), MM(y))
    z.SetLocalClearance(MM(0.2)); z.SetMinThickness(MM(0.2)); z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    b.Add(z)
n1 = sum(1 for _ in b.GetTracks())
for z in tmp:
    b.Remove(z)
pcbnew.SaveBoard(PCB, b, True)
print('SES import', ok, '| items before', n0, 'after', n1, '| temp areas removed', len(tmp), '| widened to 0.1', nw)
