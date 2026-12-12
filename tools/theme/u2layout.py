#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""u2layout.py: the one place that decides where every piece sits on the artist's template sheet.
The template generator (u2tpl.py) draws from it and the slicer (u2pack.py) cuts from it, so they cannot disagree.
Everything comes from elements.json (the registry): add an element there and both follow."""
import json, os, math
HERE = os.path.dirname(os.path.abspath(__file__))
def registry(path=None):
    return json.load(open(path or os.environ.get('U2_REG') or os.path.join(HERE, 'elements.json')))   # U2_REG: the 2x variant's registry (elements_2x.json)
def bleed_px(e):
    """how far an artist may draw outside a piece's own box, in device px (bx, by): a sprite may grow to 2.5x its size (0.75x on every side); a stretchy panel gets 1.5x of its short side on every side, at most 48 px (the stretched picture is a RAM buffer)."""
    k = e.get('bleed')
    if not k: return (0, 0)
    m = (k - 1) / 2
    if e['kind'] == 'nine': b = min(int(math.floor(m * min(e['w'], e['h']) + .5)), 48); return (b, b)
    return (int(math.floor(m * e['w'] + .5)), int(math.floor(m * e['h'] + .5)))
def layout(reg=None, sheet='parts'):
    """-> dict(W,H,S,marks=[(cx,cy)x4], cells={id:(x,y,w,h)}, labels={id:(x,y)}, swatches={role:(x,y,w,h)}, order=[ids])"""
    reg = reg or registry(); sh = reg['sheet']; els = [e for e in reg['elements'] if e.get('sheet', 'parts') == sheet]; S, W, M, G, LH, MK = sh['scale'], sh['width'], sh['margin'], sh['gap'], sh['label_h'], sh['mark']
    cells, labels, order = {}, {}, []
    sw, swatches = 84, {}
    dims = sh['dims'][sheet]; W, H = dims
    if sheet == 'parts':   # the colour squares: a strip in the top-left corner (positions come from pack_layout.py along with everything else)
        labels['_palette'] = (M, M)
        for i, r in enumerate(reg['roles']): swatches[r[0]] = (M + G + i * (sw + G), M + LH, sw, sw)
    for e in els:
        if 'pos' not in e: raise SystemExit('elements.json has no position for %s: run pack_layout.py' % e['id'])
        bx, by = bleed_px(e); Se = e.get('scale', S); w, h = (e['w'] + 2 * bx) * Se, (e['h'] + 2 * by) * Se; px, py = e['pos']
        labels[e['id']] = (px, py); cells[e['id']] = (px, py + LH, w, h); order.append(e['id'])
    marks = [(MK // 2 + 8, MK // 2 + 8), (W - MK // 2 - 8, MK // 2 + 8), (MK // 2 + 8, H - MK // 2 - 8), (W - MK // 2 - 8, H - MK // 2 - 8)]
    return dict(W=W, H=H, S=S, marks=marks, mark=MK, cells=cells, labels=labels, swatches=swatches, order=order, groups=sh.get('groups', {}).get(sheet, []))
if __name__ == '__main__':
    L = layout(); print(L['W'], L['H']); [print(k, v) for k, v in L['cells'].items()]

REG_2X = os.path.join(HERE, 'elements_2x.json')
def registry_for_size(w, h, sheet='parts', base=None):
    """the registry whose parts sheet is this size: the normal one, or the 2x variant (a sheet painted at twice the size). None if neither."""
    for p in ([base] if base else []) + [os.path.join(HERE, 'elements.json'), REG_2X]:
        if not os.path.exists(p): continue
        r = registry(p); W, H = r['sheet']['dims'][sheet]
        if abs(w - W) <= max(2, W // 400) and abs(h - H) <= max(2, H // 400): return r
    return None
