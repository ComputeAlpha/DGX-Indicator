#!/usr/bin/env python3
"""Write the board's design rules / net classes into indicator_v1_640LX.kicad_pro.
Run with KiCad closed (an open KiCad project manager rewrites the .kicad_pro)."""
import json, os, copy
PRO = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'indicator_v1_640LX.kicad_pro')
d = json.load(open(PRO))
r = d['board']['design_settings']['rules']
r.update(min_clearance=0.1, min_track_width=0.1, min_via_diameter=0.45, min_through_hole_diameter=0.2,
         min_via_annular_width=0.1, min_hole_to_hole=0.25, min_hole_clearance=0.2,
         min_copper_edge_clearance=0.2, min_text_height=0.8, min_text_thickness=0.12)
ns = d['net_settings']
dflt = [c for c in ns['classes'] if c['name'] == 'Default'][0]
dflt.update(clearance=0.1, track_width=0.15, via_diameter=0.5, via_drill=0.25)
pw = copy.deepcopy(dflt)
pw.update(name='Power', priority=0, clearance=0.12, track_width=0.5, via_diameter=0.6, via_drill=0.3)
# logic supplies: wide enough for the MCU, narrow enough to enter 0.4 mm-pitch QFN pins
sp = copy.deepcopy(dflt)
sp.update(name='Supply', priority=1, clearance=0.12, track_width=0.3, via_diameter=0.5, via_drill=0.25)
ns['classes'] = [c for c in ns['classes'] if c['name'] not in ('Power', 'Supply')] + [pw, sp]
ns['netclass_patterns'] = [{'netclass': 'Power', 'pattern': n} for n in
                           ('GND', '+5V', 'VBUS', '/Power_USB/VBUS_CONN')] + \
                          [{'netclass': 'Supply', 'pattern': n} for n in ('+3V3', '+1V1', 'Net-(U4-VREG_LX)')]
json.dump(d, open(PRO, 'w'), indent=2)
print('rules written to', os.path.normpath(PRO))
