#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""build_artifact.py: writes theme_builder.html, one self-contained page (no server): slices the artist's sheet in the browser using the same registry/layout as u2pack.py and previews the cutout on a simulated Disc screen."""
import os
SIM = os.environ.get('SIM_DIR', 'sim')
import json, sys, os
from u2layout import registry, layout, bleed_px
reg = registry(); L = {s: layout(reg, s) for s in ('parts', 'screens')}
els = []
for e in reg['elements']:
    bx, by = bleed_px(e)
    els.append(dict(sc=e.get('scale'), file=e['file'],id=e['id'], label=e['label'], kind=e['kind'], w=e['w'], h=e['h'], slice=e.get('slice', 0), role=e.get('role'), bx=bx, by=by, sheet=e.get('sheet', 'parts'), soon=e.get('status') == 'soon', group=e['group']))
lay = {s: dict(W=l['W'], H=l['H'], S=l['S'], mark=l['mark'], marks=l['marks'], cells=l['cells'], swatches=l['swatches']) for s, l in L.items()}
data = dict(limits=reg['limits'], elements=els, layouts=lay, roles=reg['roles'], format=reg['format_version'])
from u2layout import REG_2X
if os.path.exists(REG_2X):   # the 2x variant: a sheet painted at twice the size is recognised by its pixel size
    r2 = registry(REG_2X); L2 = {s: layout(r2, s) for s in ('parts', 'screens')}
    data['v2'] = dict(layouts={s: dict(W=l['W'], H=l['H'], S=l['S'], mark=l['mark'], marks=l['marks'], cells=l['cells'], swatches=l['swatches'], v=2) for s, l in L2.items()}, sc={e['id']: e.get('scale') for e in r2['elements']})
import gzip, base64, os
tpl = open('artifact_tpl.html', encoding='utf-8').read()
wasm = base64.b64encode(gzip.compress(open(SIM + '/wasm/sim.wasm', 'rb').read(), 9)).decode()
shim = open(SIM + '/wasm/wasi_shim.js').read().replace("if(typeof module!=='undefined')module.exports={makeVfs,makeWasi};", '')
pack = open('pack.js').read()
import re
hdr = open(next(p for p in ('ui/ui2_font.h', '../../ui/ui2_font.h') if os.path.exists(p))).read()
fc = {k: int(re.search(r'#define U2F_%s\s+(\d+)' % k, hdr).group(1)) for k in ('SMALL_W', 'SMALL_H', 'LARGE_W', 'LARGE_H', 'COLS', 'ROWS')}
fontjs = open('font.js').read().replace('/*LABELS*/[]', open('labels.json').read()).replace('/*FONTCONST*/null', json.dumps(dict(cols=fc['COLS'], rows=fc['ROWS'], small=[fc['SMALL_W'], fc['SMALL_H']], large=[fc['LARGE_W'], fc['LARGE_H']])))
pack = pack + '\n' + fontjs
import subprocess, tempfile, glob
td = tempfile.mkdtemp(); subprocess.check_call([sys.executable, 'u2tpl.py', td], stdout=subprocess.DEVNULL)
tj = {os.path.basename(p): base64.b64encode(gzip.compress(open(p, 'rb').read(), 9)).decode() for p in sorted(glob.glob(td + '/*')) if os.path.basename(p) != 'a4-1.png'}
if 'v2' in data:   # 2x templates (the PSD would need 2 GB of RAM to write, so the 2x layers are plain PNGs)
    t2 = tempfile.mkdtemp(); subprocess.check_call([sys.executable, 'u2tpl.py', t2], stdout=subprocess.DEVNULL, env=dict(os.environ, U2_REG=REG_2X))
    for src, dst in (('ui2_template_marks.png', '2x_ui2_template_marks.png'), ('ui2_template_guide.png', '2x_ui2_template_guide.png'), ('ui2_screens_marks.png', '2x_ui2_screens_marks.png'), ('ui2_screens_guide.png', '2x_ui2_screens_guide.png')) + tuple(('layers/' + os.path.basename(p), '2x_layers_' + os.path.basename(p)[len('ui2_template_'):]) for p in sorted(glob.glob(t2 + '/layers/*.png'))):
        tj[dst] = base64.b64encode(gzip.compress(open(os.path.join(t2, src), 'rb').read(), 9)).decode()
tpl = tpl.replace('/*TPLS*/', json.dumps(tj)).replace('/*WASM*/', wasm).replace('/*WASI*/', shim).replace('/*PACK*/', pack)
open(sys.argv[1] if len(sys.argv) > 1 else 'theme_builder.html', 'w', encoding='utf-8').write(tpl.replace('/*DATA*/null', json.dumps(data)))
