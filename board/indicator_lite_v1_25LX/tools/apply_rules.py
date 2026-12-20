#!/usr/bin/env python3
"""Write 2-layer design rules / net classes into indicator_lite_v1_25LX.kicad_pro
(template: the v1 project file). Run with KiCad closed: an open KiCad project
manager rewrites the .kicad_pro."""
import json, os, copy
HERE = os.path.dirname(os.path.abspath(__file__))
PRO = os.path.join(HERE, '..', 'indicator_lite_v1_25LX.kicad_pro')
TPL = os.path.join(HERE, '..', '..', 'indicator_v1_640LX', 'indicator_v1_640LX.kicad_pro')
d = json.load(open(TPL))
d['meta']['filename'] = 'indicator_lite_v1_25LX.kicad_pro'
d['sheets'] = [['7604e67d-7b0d-4e9f-a388-ecb2910482a8', 'Root']]
d['boards'] = []
d['erc']['erc_exclusions'] = []
r = d['board']['design_settings']['rules']
# cheap 2-layer process (JLC/PCBWay standard): 0.127 min, 0.3 mm drill
r.update(min_clearance=0.127, min_track_width=0.127, min_via_diameter=0.5, min_through_hole_diameter=0.3,
         min_via_annular_width=0.1, min_hole_to_hole=0.25, min_hole_clearance=0.2,
         min_copper_edge_clearance=0.3, min_text_height=0.8, min_text_thickness=0.12)
ns = d['net_settings']
dflt = [c for c in ns['classes'] if c['name'] == 'Default'][0]
dflt.update(clearance=0.15, track_width=0.2, via_diameter=0.6, via_drill=0.3)
pw = copy.deepcopy(dflt); pw.update(name='Power', priority=0, clearance=0.15, track_width=0.6, via_diameter=0.6, via_drill=0.3)
sp = copy.deepcopy(dflt); sp.update(name='Supply', priority=1, clearance=0.15, track_width=0.3, via_diameter=0.6, via_drill=0.3)
ns['classes'] = [c for c in ns['classes'] if c['name'] not in ('Power', 'Supply')] + [pw, sp]
ns['netclass_patterns'] = [{'netclass': 'Power', 'pattern': n} for n in ('GND', '+5V')] + \
                          [{'netclass': 'Supply', 'pattern': n} for n in ('+3V3', '+1V1', '/VREG_LX', '/VREG_AVDD')]
ns['netclass_assignments'] = None
json.dump(d, open(PRO, 'w'), indent=2)
print('rules written to', os.path.normpath(PRO))
