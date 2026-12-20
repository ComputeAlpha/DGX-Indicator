#!/usr/bin/env python3
"""DSN post-processing: GND is not autorouted (both copper layers are GND pours + stitching vias)."""
import sys, re
p = sys.argv[1]; s = open(p).read()
s, n = re.subn(r'(\(net GND\s*\n\s*\(pins)[^)]*\)', r'\1)', s)
open(p, 'w').write(s); print('GND pins dropped from routing:', n)
