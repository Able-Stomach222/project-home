#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""check_registry.py: fails if the registry (elements.json) and the rest have drifted apart. Run it before a release; it needs no device.
 1. every sprite/panel in the registry is requested by the player (ui2.c) and every one the player requests is in the registry
 2. the registry's limits equal the macros in ui2_themes.h
 3. the designer page's layout equals u2layout.py's
 4. ELEMENTS.md is regenerated from the registry
 5. ui/ui2_slots.h (every slot's size and fill role, used by the player) is what the registry generates"""
import re, os, sys, json, subprocess
from u2layout import registry, layout, HERE
from u2tpl import elements_md
reg = registry(); bad = []
def label_overlaps():
    """no label may reach into any box (or the colour squares, or another label): measured with the real font"""
    from u2tpl import font, label_l1, label_l2
    from u2layout import bleed_px
    fs = font(15); out = []
    for sheet in ('parts', 'screens'):
        L = layout(reg, sheet); S = L['S']; byid = {e['id']: e for e in reg['elements']}
        boxes = [('box ' + k, v) for k, v in L['cells'].items()] + [('colour ' + k, v) for k, v in L['swatches'].items()]; labs = []
        for eid in L['order']:
            e = byid[eid]; lx, ly = L['labels'][eid]; wd = max(fs.getlength(label_l1(e)), fs.getlength(label_l2(e, S)))
            labs.append((eid, (lx, ly + 2, wd, 40)))
        def hit(a, b): return a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]
        for eid, r in labs:
            for nm, b in boxes:
                if hit(r, b): out.append('%s sheet: the label of %s runs into %s' % (sheet, eid, nm))
            for e2, r2 in labs:
                if e2 < eid and hit(r, r2): out.append('%s sheet: labels of %s and %s overlap' % (sheet, eid, e2))
        # boxes must not overlap each other, and must sit inside the sheet
        bl = [(k, v) for k, v in boxes if k.startswith('box')]
        for i, (k, v) in enumerate(bl):
            if v[0] < 0 or v[1] < 0 or v[0] + v[2] > L['W'] or v[1] + v[3] > L['H']: out.append('%s sheet: %s leaves the sheet' % (sheet, k))
            for k2, v2 in bl[:i]:
                if hit(v, v2): out.append('%s sheet: %s overlaps %s' % (sheet, k, k2))
    return out
bad += label_overlaps()
ui = os.path.normpath(os.path.join(HERE, '..', '..', 'ui')); c = open(os.path.join(ui, 'ui2.c')).read() + open(os.path.join(ui, 'ui2_skin.c')).read(); h = open(os.path.join(ui, 'ui2_themes.h')).read()
ids = {e['id']: e for e in reg['elements']}
for e in reg['elements']:
    if e.get('status', 'live') == 'live' and e['kind'] in ('sprite', 'nine') and not re.search(r'"%s"' % re.escape(e['id']), c): bad.append('registry piece "%s" is never requested by ui2.c' % e['id'])
used = set(re.findall(r'u2_(?:sprite|nine)\("([a-z]+)"', c))
for t in re.findall(r'u2_sprite\(\s*\w+\s*\?\s*"([a-z]+)"\s*:\s*"([a-z]+)"', c): used |= set(t)   # on ? "usbon" : "usboff"
used |= {'play', 'pause', 'prev', 'next'}   # the transport glyphs reach u2_sprite through one variable (cbtn)
for u in used:
    if u not in ids: bad.append('ui2.c requests "%s" but the registry has no such piece' % u)

order = ['BG', 'ROW', 'SURF', 'LINE', 'TEXT', 'MUTE', 'A1', 'A2']
from gen_slots import text as slots_text
sp = os.path.join(ui, 'ui2_slots.h')
if not os.path.exists(sp) or open(sp).read() != slots_text(reg): bad.append('ui2_slots.h is stale (sizes and roles are generated from elements.json): run tools/theme/gen_slots.py')
if [r.upper() for r in reg['roles_order']] != order: bad.append('roles_order is not the u2_roles order')
def macro(n):
    m = re.search(r'#define %s \(?([0-9* ]+)\)?' % n, h); return eval(m.group(1)) if m else None
L = reg['limits']
for k, n in (('root_entries', 'U2T_ROOT_ENTRIES'), ('icon_entries', 'U2T_ICON_ENTRIES'), ('file_bytes', 'U2T_FILE_CAP'), ('atlas_bytes', 'U2T_ATLAS_CAP'), ('backdrop_bytes', 'U2T_BACKDROP_CAP'), ('total_bytes', 'U2T_TOTAL_CAP'), ('json_bytes', 'U2T_FILE_MAX')):
    if macro(n) != L[k]: bad.append('limit %s: registry %s, ui2_themes.h %s' % (k, L[k], macro(n)))
if macro('U2T_FORMAT') != reg['format_version']: bad.append('format_version: registry %s, ui2_themes.h %s' % (reg['format_version'], macro('U2T_FORMAT')))
src = open(os.path.join(HERE, 'designer.src.html')).read(); fn = re.search(r'function sheetLayout\(\) \{.*?\n\}\n', src, re.S).group(0)
out = subprocess.run(['node', '-e', 'const REG=%s;\n%s\nconsole.log(JSON.stringify(sheetLayout()));' % (json.dumps(reg), fn)], capture_output=True, text=True)
if out.returncode: bad.append('node not available or the designer layout failed: ' + out.stderr[:120])
else:
    j = json.loads(out.stdout); P = layout(reg)
    if not (j['W'] == P['W'] and j['H'] == P['H'] and all(j['cells'][k] == list(v) for k, v in P['cells'].items()) and all(j['swatches'][k] == list(v) for k, v in P['swatches'].items()) and j['marks'] == [list(m) for m in P['marks']]): bad.append('designer layout differs from u2layout.py')
for sheet in ('parts', 'screens'):
    LL = layout(reg, sheet); rects = [(k, v[0], v[1] - reg['sheet']['label_h'], max(v[2], 210), v[3] + reg['sheet']['label_h']) for k, v in LL['cells'].items()]
    for i, a in enumerate(rects):
        if a[1] < 0 or a[2] < 0 or a[1] + a[3] > LL['W'] or a[2] + a[4] > LL['H']: bad.append('%s sheet: %s is outside the sheet (run pack_layout.py)' % (sheet, a[0]))
        for b2 in rects[i + 1:]:
            if a[1] < b2[1] + b2[3] and b2[1] < a[1] + a[3] and a[2] < b2[2] + b2[4] and b2[2] < a[2] + a[4]: bad.append('%s sheet: %s overlaps %s (run pack_layout.py)' % (sheet, a[0], b2[0]))
from u2layout import REG_2X   # 6. the 2x variant (elements_2x.json) is derived from elements.json by make_2x.py: same pieces, scales doubled
if os.path.exists(REG_2X):
    r2 = registry(REG_2X)
    if [e['id'] for e in r2['elements']] != [e['id'] for e in reg['elements']] or r2['sheet']['scale'] != 2 * reg['sheet']['scale'] or any((e.get('scale') or 0) != 2 * (f.get('scale') or 0) for e, f in zip(r2['elements'], reg['elements'])): bad.append('elements_2x.json is stale: run make_2x.py')
    L2 = layout(r2); r2c = {k: v[2:] for k, v in L2['cells'].items()}
    if any(k not in L2['cells'] for k in layout(reg)['cells']): bad.append('elements_2x.json is missing pieces: run make_2x.py')
open(os.path.join(HERE, 'ELEMENTS.md'), 'w').write(elements_md(reg))
print('registry check:', 'FAILED' if bad else 'ok'); [print(' -', b) for b in bad]; sys.exit(1 if bad else 0)
