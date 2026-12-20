#!/usr/bin/env python3
"""BOM + CPL for indicator_lite_v1_25LX (run from the project dir after
kicad-cli bom/pos exports). Usage: make_fab.py bom_raw.csv pos_raw.csv
Writes fab/indicator_lite_v1_25LX_BOM.csv and _CPL.csv (JLC column format).
Pad-only items (J1 wire pads, TP test pads) are kept in the BOM as 'PCB pad, no part'
and left out of the CPL."""
import csv, sys
N = 'indicator_lite_v1_25LX'
# value|footprint-suffix -> (MPN / spec, LCSC). LCSC numbers are JLC basic/extended parts;
# check stock before ordering.
PARTS = {
    ('22uF', '0805'): ('22uF 10V X5R 0805', 'C45783'),
    ('10uF', '0603'): ('10uF 10V X5R 0603', 'C19702'),
    ('4.7uF', '0603'): ('4.7uF 10V X5R 0603', 'C19666'),
    ('1uF', '0603'): ('1uF 16V X7R 0603', 'C15849'),
    ('100nF', '0603'): ('100nF 50V X7R 0603', 'C14663'),
    ('15pF', '0603'): ('15pF 50V C0G 0603', 'C1644'),
    ('5.1k', '0603'): ('5.1k 1% 0603 thick film', 'C23186'),
    ('27', '0603'): ('27R 1% 0603 thick film', 'C25190'),
    ('33', '0603'): ('33R 1% 0603 thick film', 'C23140'),
    ('1k', '0603'): ('1k 1% 0603 thick film', 'C21190'),
    ('10k', '0603'): ('10k 1% 0603 thick film', 'C25804'),
    ('330', '0603'): ('330R 1% 0603 thick film', 'C23138'),
    ('AP2112K-3.3', ''): ('Diodes AP2112K-3.3TRG1', 'C51118'),
    ('XL-2020RGBC-WS2812B', ''): ('XINGLIGHT XL-2020RGBC-WS2812B', 'C5349955'),
    ('RP2354A', ''): ('Raspberry Pi RP2354A (QFN-60, 2 MB flash)', ''),
    ('3.3uH', ''): ('Abracon AOTA-B201610S3R3-101-T', ''),
    ('ABM8-272-T3 12MHz', ''): ('Abracon ABM8-272-T3 (12 MHz, 10 pF)', ''),
    ('19-22/R6G6C-A01/2T', ''): ('Everlight 19-22/R6G6C-A01/2T (red/green)', ''),
}
def part(val, fp):
    for (v, f), r in PARTS.items():
        if v == val and f in fp:
            return r
    return None
bom_in, pos_in = sys.argv[1], sys.argv[2]
rows = []
for r in csv.DictReader(open(bom_in)):
    refs = r['Refs']
    if refs.startswith('TP') or refs.startswith('J'):
        mpn, lcsc = 'PCB pad, no part (' + r['Value'] + ')', ''
    else:
        p = part(r['Value'], r['Footprint'])
        if p is None:
            sys.exit('no part mapping for %s %s' % (r['Value'], r['Footprint']))
        mpn, lcsc = p
    side = 'Front' if refs.startswith('LED') else 'Back'
    rows.append([refs, r['Qty'], r['Value'], r['Footprint'].split(':')[1], mpn, lcsc, side])
with open('fab/%s_BOM.csv' % N, 'w', newline='') as f:
    w = csv.writer(f)
    w.writerow(['Designator', 'Qty', 'Value', 'Footprint', 'Part / MPN', 'LCSC Part #', 'Side'])
    w.writerows(rows)
n = 0
with open('fab/%s_CPL.csv' % N, 'w', newline='') as f:
    w = csv.writer(f)
    w.writerow(['Designator', 'Mid X', 'Mid Y', 'Layer', 'Rotation'])
    for r in csv.DictReader(open(pos_in)):
        if r['Ref'].startswith(('TP', 'J')):
            continue
        w.writerow([r['Ref'], '%.3fmm' % float(r['PosX']), '%.3fmm' % float(r['PosY']),
                    'Top' if r['Side'] == 'top' else 'Bottom', '%g' % (float(r['Rot']) % 360)])
        n += 1
print('BOM lines', len(rows), 'placed parts', n)
