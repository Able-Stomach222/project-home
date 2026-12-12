#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""pack_layout.py: decides where every piece sits on the template sheet and writes it into elements.json ("pos" per element, "sheet_dims" per sheet), so the Python
layout, the designer and the checks all READ the same positions instead of each re-running a packer. Run it whenever a size changes (check_registry.py fails until you do).
The packing is a MaxRects search (several free-space rules x several orderings, pieces never rotated), growing the SQUARE side until everything fits; the smallest square wins.
usage: pack_layout.py [--scale 2]"""
import json, math, os, sys
HERE = os.path.dirname(os.path.abspath(__file__)); P = os.environ.get('U2_REG') or os.path.join(HERE, 'elements.json')
sys.path.insert(0, HERE)
from u2layout import bleed_px

def maxrects(items, W, H, rule, pre):
    """items: [(id, w, h)]; pre: [(x,y,w,h)] already used. -> {id:(x,y)} or None"""
    free = [(0, 0, W, H)]
    def cut(fr, u):
        out = []
        for (x, y, w, h) in fr:
            ux, uy, uw, uh = u
            if ux >= x + w or ux + uw <= x or uy >= y + h or uy + uh <= y: out.append((x, y, w, h)); continue
            if ux > x: out.append((x, y, ux - x, h))
            if ux + uw < x + w: out.append((ux + uw, y, x + w - ux - uw, h))
            if uy > y: out.append((x, y, w, uy - y))
            if uy + uh < y + h: out.append((x, uy + uh, w, y + h - uy - uh))
        keep = []
        for i, a in enumerate(out):
            if not any(j != i and b[0] <= a[0] and b[1] <= a[1] and b[0] + b[2] >= a[0] + a[2] and b[1] + b[3] >= a[1] + a[3] and (b != a or j < i) for j, b in enumerate(out)): keep.append(a)
        return keep
    for u in pre: free = cut(free, u)
    pos = {}
    for iid, w, h in items:
        best = None
        for (x, y, fw, fh) in free:
            if w <= fw and h <= fh:
                if rule == 'bssf': k = (min(fw - w, fh - h), max(fw - w, fh - h))
                elif rule == 'baf': k = (fw * fh - w * h, min(fw - w, fh - h))
                else: k = (y + h, x)   # bottom-left
                if best is None or k < best[0]: best = (k, x, y)
        if best is None: return None
        _, x, y = best; pos[iid] = (x, y); free = cut(free, (x, y, w, h))
    return pos

def pack_sheet(reg, sheet, S, M, G, LH):
    els = [e for e in reg['elements'] if e.get('sheet', 'parts') == sheet]
    items = []
    for e in els:
        bx, by = bleed_px(e); w, h = (e['w'] + 2 * bx) * S, (e['h'] + 2 * by) * S
        items.append((e['id'], max(w, 250) + G, h + LH + G, w, h))
    pre = []; swatch_blk = None
    if sheet == 'parts':   # the eight colour squares: a fixed strip in the top-left corner
        sw = 84; swatch_blk = (0, 0, len(reg['roles']) * (sw + G) + G, LH + sw + G + 12); pre.append(swatch_blk)
    orders = {'area': lambda t: -t[1] * t[2], 'height': lambda t: (-t[2], -t[1]), 'width': lambda t: (-t[1], -t[2]), 'side': lambda t: (-max(t[1], t[2]), -t[1] * t[2])}
    tot = sum(t[1] * t[2] for t in items) + (swatch_blk[2] * swatch_blk[3] if swatch_blk else 0)
    side = int(math.sqrt(tot)); best = None
    while best is None:
        for rule in ('bssf', 'baf', 'bl'):
            for oname, key in orders.items():
                its = sorted(items, key=key); r = maxrects([(i, w, h) for i, w, h, _, _ in its], side, side, rule, pre)
                if r: best = (side, r, rule, oname); break
            if best: break
        side += 4
    side, r, rule, oname = best
    return side, r, rule, oname, swatch_blk, items

HEAD = 74      # a group's header band (title + rule)
GROUP_GAP = 44 # space between groups
COLS = int(os.environ.get('U2_COLS', 2))       # the groups sit in this many columns (each group goes to the shorter column), so no band is mostly empty
def pack_groups(reg, sheet, S, M, G, LH, W, y0):
    """the organised sheet: a header per group (in registry order) over a tight MaxRects packing of its pieces; groups fill COLS columns, each new group going to the shorter one.
    sheet.adjacent: lists of ids kept side by side as one block; sheet.swaps: pairs whose places are exchanged after packing.
    -> (positions {id:(x,y)} (label corner, sheet px), groups [{name,pos,w}], y after the tallest column)"""
    els = [e for e in reg['elements'] if e.get('sheet', 'parts') == sheet]; groups = []; order = []
    for e in els:
        if e['group'] not in order: order.append(e['group'])
    cols = COLS if sheet == 'parts' else 1; CG = 60; CW = (W - 2 * M - (cols - 1) * CG) // cols
    cy = [y0] * cols; pos = {}; MINW = 280; adj = reg['sheet'].get('adjacent', []); swaps = reg['sheet'].get('swaps', [])
    orders = {'area': lambda t: -t[1] * t[2], 'height': lambda t: (-t[2], -t[1]), 'width': lambda t: (-t[1], -t[2]), 'side': lambda t: (-max(t[1], t[2]), -t[1] * t[2])}
    def fit_in(items, UW, pre, H0):
        H = H0
        while True:
            for rule in ('bssf', 'baf', 'bl'):
                for key in orders.values():
                    r = maxrects([(i, w, h) for i, w, h in sorted(items, key=key)], UW + G, H, rule, pre)
                    if r is not None: return r
            H += 10
    for gname in order:
        mem = [z for z in els if z['group'] == gname]; ids = [z['id'] for z in mem]; byid = {z['id']: z for z in mem}
        def size(e):
            bx, by = bleed_px(e); Se = e.get('scale', S); return max((e['w'] + 2 * bx) * Se, MINW) + G, (e['h'] + 2 * by) * Se + LH + G
        blocks = []; used = set()   # an adjacent list becomes ONE block: its pieces left to right, tops aligned
        for lst in adj:
            lst = [i for i in lst if i in byid]
            if len(lst) > 1:
                offs = {}; x = 0; hh = 0
                for i in lst: w, h = size(byid[i]); offs[i] = x; x += w; hh = max(hh, h)
                blocks.append(('+'.join(lst), x, hh, offs)); used.update(lst)
        items = [(i, *size(byid[i])) for i in ids if i not in used] + [(k, w, h) for k, w, h, _ in blocks]
        UW = CW; area = sum(t[1] * t[2] for t in items); H0 = max(max(t[2] for t in items), int(area / UW))
        best = fit_in(items, UW, [], H0)
        for a_, b_ in swaps:   # exchange two pieces' places; everything else is packed again around them
            if a_ in best and b_ in best:
                sa, sb = [t for t in items if t[0] == a_][0], [t for t in items if t[0] == b_][0]
                pa, pb = best[b_], best[a_]   # a takes b's old corner, b takes a's
                ra, rb = (pa[0], pa[1], sa[1], sa[2]), (pb[0], pb[1], sb[1], sb[2])
                if ra[0] + ra[2] <= rb[0] or rb[0] + rb[2] <= ra[0] or ra[1] + ra[3] <= rb[1] or rb[1] + rb[3] <= ra[1]:
                    rest = [t for t in items if t[0] not in (a_, b_)]; r = fit_in(rest, UW, [ra, rb], H0); r[a_] = pa; r[b_] = pb; best = r
        for k, w, h, offs in blocks:
            bx0, by0 = best.pop(k)
            for i, o in offs.items(): best[i] = (bx0 + o, by0)
        sizes = {i: size(byid[i]) for i in ids}
        gh = max(py + sizes[iid][1] for iid, (px, py) in best.items())
        c = min(range(cols), key=lambda k: cy[k]); x0 = M + c * (CW + CG); y = cy[c]
        groups.append(dict(name=gname, pos=[x0, y], w=CW))
        for iid, (px, py) in best.items(): pos[iid] = (x0 + px, y + HEAD + py)
        cy[c] = y + HEAD + gh + GROUP_GAP
    return pos, groups, max(cy)

def main():
    scale = int(sys.argv[sys.argv.index('--scale') + 1]) if '--scale' in sys.argv else None
    reg = json.load(open(P)); sh = reg['sheet']
    if scale: sh['scale'] = scale
    S, M, G, LH = sh['scale'], sh['margin'], sh['gap'], sh['label_h']
    W = int(os.environ.get('U2_W', sh.get('sheet_w', 2800))); dims = {}; allg = {}
    for sheet in ('parts', 'screens'):
        y0 = M + (len(reg['roles']) and 190 if sheet == 'parts' else 0) + (0 if sheet == 'parts' else 0)
        pos, groups, yend = pack_groups(reg, sheet, S, M, G, LH, W, y0)
        for e in reg['elements']:
            if e['id'] in pos: e['pos'] = list(pos[e['id']])
        dims[sheet] = [W, yend - GROUP_GAP + M]; allg[sheet] = groups
        print('%-8s %d x %d px, %d groups' % (sheet, dims[sheet][0], dims[sheet][1], len(groups)))
    sh['dims'] = dims; sh['width'] = W; sh['groups'] = allg; sh['sheet_w'] = W
    json.dump(reg, open(P, 'w'), indent=1)
if __name__ == '__main__': main()
