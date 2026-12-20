#!/usr/bin/env python3
"""Import the Freerouting session, drop FR_TMP rule areas, re-add the GND pours, fill."""
import sys, json, pcbnew
PCB, SES = sys.argv[1], sys.argv[2]
LAY = json.load(open(PCB.replace('.kicad_pcb', '.layout.json')))
b = pcbnew.LoadBoard(PCB)
MM = pcbnew.FromMM
ok = pcbnew.ImportSpecctraSES(b, SES)
gnd = b.GetNetsByName()['GND'].GetNetCode()
tmp = [z for z in b.Zones() if z.GetZoneName().startswith('FR_TMP')]
L, T, R, B_ = LAY['LEFT'], LAY['TOP'], LAY['RIGHT'], LAY['BOT']
for lay in (pcbnew.F_Cu, pcbnew.B_Cu):
    z = pcbnew.ZONE(b); z.SetLayer(lay); z.SetNetCode(gnd)
    o = z.Outline(); o.NewOutline()
    for x, y in ((L, T), (R, T), (R, B_), (L, B_)):
        o.Append(MM(x), MM(y))
    z.SetLocalClearance(MM(0.2)); z.SetMinThickness(MM(0.2))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THT_THERMAL)   # SMD pads solid, THT thermal
    z.SetThermalReliefGap(MM(0.25)); z.SetThermalReliefSpokeWidth(MM(0.3))
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    b.Add(z)
for z in tmp:   # remove after all reads/adds: SWIG wrappers misbehave after Remove
    b.Remove(z)
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard(PCB, b, True)
print('SES import', ok, 'tracks', sum(1 for _ in b.GetTracks()))
