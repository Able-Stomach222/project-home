#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""make_2x.py: derives elements_2x.json, the 2x variant of the template (a sheet painted at twice the size: 7400 px wide, every piece at 4x its device size, the
small ones at 8x). Same pieces, same order, same slots; only the sheet scale changes. The builder and u2pack.py pick the variant from the sheet's pixel size,
so a 1x sheet and a 2x sheet both work. Run after any change to elements.json (check_registry.py complains if elements_2x.json is stale)."""
import json, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.join(HERE, 'elements_2x.json')
reg = json.load(open(os.path.join(HERE, 'elements.json'))); sh = reg['sheet']
sh['scale'] *= 2; sh['sheet_w'] = sh['width'] = sh['sheet_w'] * 2 if 'sheet_w' in sh else sh['width'] * 2
for e in reg['elements']:
    if e.get('scale'): e['scale'] *= 2
    e.pop('pos', None)
json.dump(reg, open(OUT, 'w'), indent=1, ensure_ascii=False)
env = dict(os.environ, U2_REG=OUT, U2_W=str(sh['sheet_w']))
subprocess.check_call([sys.executable, os.path.join(HERE, 'pack_layout.py')], env=env, stdout=subprocess.DEVNULL)
r = json.load(open(OUT)); print('2x variant:', r['sheet']['dims'])
