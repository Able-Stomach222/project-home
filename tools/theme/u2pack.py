#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""u2pack.py: artist sheet  ->  validated theme folder + zip.
usage: u2pack.py SHEET.(psd|png) --id MyTheme [--name "My Theme"] [--author you] [--mode fixed|adaptive] [--out DIR] [--no-atlas] [--check-only]
SHEET follows ui2_template.psd. For a PSD the PAPER and GUIDE layers are dropped for you; for a PNG export them hidden (the sheet must have transparency).
Steps: find the registration marks -> cut every piece out of the sheet from the registry -> build atlas + masks + background + preview + theme.json -> run the
player's own validator (u2t_check) -> zip. Pieces you left empty are skipped and show the stock look on the Disc."""
PAPER = [False]
import sys, os, io, json, struct, subprocess, zipfile, argparse, shutil
from PIL import Image
import numpy as np
from u2layout import registry, layout, HERE, bleed_px, registry_for_size

def load_sheet(path, L=None):
    if path.lower().endswith(('.jpg', '.jpeg')) or PAPER[0]:
        from u2paper import paper_sheet
        return paper_sheet(path, L or layout()), 'paper'
    if path.lower().endswith('.psd'):
        from psd_tools import PSDImage
        psd = PSDImage.open(path)
        def walk(ls):
            for l in ls:
                if l.name.upper().startswith(('PAPER', 'GUIDE')): l.visible = False
                if l.is_group(): walk(l)
        walk(psd)
        im = psd.composite(force=True)
        return im.convert('RGBA'), True
    return Image.open(path).convert('RGBA'), False

def find_marks(im, L, thr=70):
    """marks if they are visible; if not, a sheet that is exactly the template's pixel size is taken as it is (identity), so hiding the MARKS layer does no harm"""
    m, err = _find_marks(im, L, thr)
    if err and abs(im.size[0] - L['W']) <= 2 and abs(im.size[1] - L['H']) <= 2 and thr <= 70: return [tuple(p) for p in L['marks']], None
    return m, err
def _find_marks(im, L, thr=70):
    """The four black squares in the sheet's corners. Each is the biggest solid dark blob near its corner (art near the edge cannot fool it)."""
    from scipy import ndimage
    a = np.asarray(im); W, H = im.size; dark = (a[..., 3] > 128) & (a[..., :3].max(axis=2) < thr)
    ww, wh = max(80, int(W * .09)), max(80, int(H * .09)); out = []
    for i, (qx, qy) in enumerate(((0, 0), (1, 0), (0, 1), (1, 1))):
        x0, y0 = (W - ww if qx else 0), (H - wh if qy else 0); lab, n = ndimage.label(dark[y0:y0 + wh, x0:x0 + ww])
        if n == 0: return None, 'registration mark %d (%s) not found: keep the MARKS layer visible and do not crop the sheet' % (i + 1, ['top left', 'top right', 'bottom left', 'bottom right'][i])
        want = L['mark'] * W / L['W']; best = None
        for k, sl in enumerate(ndimage.find_objects(lab), 1):
            bh, bw = sl[0].stop - sl[0].start, sl[1].stop - sl[1].start
            if not (.6 * want <= bw <= 1.4 * want and .6 * want <= bh <= 1.4 * want): continue
            ys, xs = np.nonzero(lab == k)
            if len(xs) < .85 * bw * bh: continue   # a solid square, not a drawing
            d = (xs.mean() if not qx else ww - xs.mean()) ** 2 + (ys.mean() if not qy else wh - ys.mean()) ** 2
            if best is None or d < best[0]: best = (d, ys, xs)
        if best is None: return None, 'registration mark %d (%s) not found or covered: keep the MARKS layer visible and do not crop the sheet' % (i + 1, ['top left', 'top right', 'bottom left', 'bottom right'][i])
        _, ys, xs = best
        out.append(((xs.min() + xs.max()) / 2 + x0, (ys.min() + ys.max()) / 2 + y0))
    return out, None

def transform(marks, L):
    (ax, ay), (bx, by), (cx, cy), (dx, dy) = marks; (ex, ey), (fx, fy), (gx, gy), (hx, hy) = L['marks']
    sx = ((bx - ax) + (dx - cx)) / 2 / ((fx - ex) + (hx - gx)) * 2; sy = ((cy - ay) + (dy - by)) / 2 / ((gy - ey) + (hy - fy)) * 2
    tilt = abs(by - ay) / max(1, bx - ax)
    return sx, sy, ax - ex * sx, ay - ey * sy, tilt

def crop(im, rect, T):
    sx, sy, ox, oy, _ = T; x, y, w, h = rect
    return im.crop((round(ox + x * sx), round(oy + y * sy), round(ox + (x + w) * sx), round(oy + (y + h) * sy)))

def fit(im, size):
    """resize: a reduction averages the pixels it covers (BOX: no ringing on a hard edge, which LANCZOS puts a halo on); an enlargement is smoothed"""
    return im.resize(size, Image.BOX if im.size[0] >= size[0] and im.size[1] >= size[1] else Image.LANCZOS)
def key_weight(a):
    """the FILL KEY (magenta family) per pixel, same as u2_cut_key in the player: weight 0..1 and brightness (the shading). a: HxWx3+ array"""
    r, g, b = [a[..., i].astype(float) for i in range(3)]; mx = np.maximum(r, b); mn = np.minimum(r, b); safe = np.maximum(mx, 1)
    wk = np.clip(((mn - g) / safe - .3) / .5, 0, 1); wb = np.clip((mn / safe - .6) / .3, 0, 1)
    return np.where(mx < 8, 0, wk * wb), mx / 255.
def empty(c): return np.asarray(c)[..., 3].max() < 8

def mid_varies(a, s):
    """does the stretchable middle carry texture? (axis 0: along x, axis 1: along y). A flat middle is stored squeezed to 2 px at no loss; a textured one is kept at its drawn size so it is never smeared."""
    h, w = a.shape[:2]; out = []
    for ax in (0, 1):
        m = a[:, s:w - s].astype(int) if ax == 0 else a[s:h - s, :].astype(int)
        if m.shape[ax ^ 1] == 0 or m.shape[ax] < 2: out.append(False); continue
        ref = m[:, :1] if ax == 0 else m[:1]; d = np.abs(m - ref).max(axis=2); both_clear = (m[..., 3] < 4) & (ref[..., 3] < 4)
        out.append(bool(np.any((d > 6) & ~both_clear)))
    return out
MIDSCALE = [1.0]
def build_nine(art, e, reg):
    """The artist drew the panel at its real size; keep the corners; the middle is squeezed to a few px when it is flat and kept as drawn when it has texture (the player stretches it back)."""
    w, h, s = e['w'], e['h'], e['slice']; mid = reg['sheet']['mid_store']; art = fit(art, (w, h)); vx, vy = mid_varies(np.asarray(art.convert('RGBA')), s)
    if w - 2 * s < 1 or h - 2 * s < 1: raise SystemExit('%s: corner size %d is too big for %dx%d' % (e['id'], s, w, h))
    mw, mh = (max(mid, int((w - 2 * s) * MIDSCALE[0])) if vx else min(w - 2 * s, mid)), (max(mid, int((h - 2 * s) * MIDSCALE[0])) if vy else min(h - 2 * s, mid)); cap = reg['limits']['file_bytes'] - 64; ms_ = reg['limits']['max_side']
    mw = min(mw, max(mid, ms_ - 2 * s)); mh = min(mh, max(mid, ms_ - 2 * s))   # no side past the player's limit
    while (2 * s + mw) * (2 * s + mh) * 4 > cap and (mw > mid or mh > mid):   # a panel too big to keep whole: shrink the larger middle until it fits
        if mw >= mh and mw > mid: mw = max(mid, mw - 8)
        elif mh > mid: mh = max(mid, mh - 8)
    X = [0, s, w - s, w]; Y = [0, s, h - s, h]; XD = [0, s, s + mw, s + mw + s]; YD = [0, s, s + mh, s + mh + s]
    out = Image.new('RGBA', (XD[3], YD[3]))
    for j in range(3):
        for i in range(3):
            p = art.crop((X[i], Y[j], X[i + 1], Y[j + 1])); sz = (XD[i + 1] - XD[i], YD[j + 1] - YD[j])
            out.paste(p if p.size == sz else p.resize(sz, Image.BOX), (XD[i], YD[j]))
    return out

def u2im(img, fmt, slice=0, b10=0, b11=0):
    w, h = img.size
    if fmt == 'a8': data, f = img.tobytes(), 2
    elif fmt == 'argb':
        a = np.asarray(img.convert('RGBA')).astype(np.uint32); data = ((a[..., 3] << 24) | (a[..., 0] << 16) | (a[..., 1] << 8) | a[..., 2]).astype('<u4').tobytes(); f = 1
    else:
        a = np.asarray(img.convert('RGB')).astype(np.uint16); data = (((a[..., 0] >> 3) << 11) | ((a[..., 1] >> 2) << 5) | (a[..., 2] >> 3)).astype('<u2').tobytes(); f = 0
    return b'U2IM' + (struct.pack('<HHBBbb', w, h, f, slice, b10, b11) if slice == 255 else struct.pack('<HHBBBB', w, h, f, slice, b10, b11)) + data

def backdrop(c, colours):
    """a backdrop picture -> U2IM bytes. A picture drawn only in the fill key (magenta) with see-through parts is a GLOW MASK: stored as 1 channel, the player draws it in the cover glow colour (a2) over the live ground, so it follows the theme. Anything else is flattened on the bg colour as before."""
    a = np.asarray(c.convert('RGBA')).astype(int); op = a[..., 3] > 8
    if op.any() and a[..., 3].min() < 250 and key_weight(a[op][:, :3]).__getitem__(0).min() > .95:
        wk, L = key_weight(a[..., :3]); m = (a[..., 3] * L).astype(np.uint8)
        return u2im(fit(Image.fromarray(m, 'L'), (360, 360)), 'a8')
    flat = Image.new('RGBA', c.size, tuple(int(colours.get('bg', '#000000')[i:i + 2], 16) for i in (1, 3, 5)) + (255,)); flat.alpha_composite(c)
    return u2im(fit(flat.convert('RGB'), (360, 360)), 'rgb565')
def pack_atlas(items, maxside):
    """items: [(name, RGBA image, slice)]. Shelf-pack into the smallest sheet <= maxside. -> (image, atlas.txt text) or None."""
    items = [t if len(t) == 4 else t + (None,) for t in items]
    it = sorted(items, key=lambda t: (-t[1].size[1], -t[1].size[0]))
    for W in range(128, maxside + 1, 16):
        x = y = rh = 0; pos = []
        for n, im, sl, ex in it:
            w, h = im.size
            if x + w > W: x = 0; y += rh + 1; rh = 0
            pos.append((x, y)); x += w + 1; rh = max(rh, h)
        H = y + rh
        if H > maxside: continue
        sheet = Image.new('RGBA', (W, H), (0, 0, 0, 0)); lines = []
        for (n, im, sl, ex), (px, py) in zip(it, pos):
            sheet.paste(im, (px, py)); lines.append('%s %d %d %d %d%s' % (n, px, py, im.size[0], im.size[1], (' %d %d %d' % (sl, ex[0], ex[1]) + (' %d' % ex[2] if len(ex) > 2 else '')) if ex else (' %d' % sl) if sl else ''))
        return sheet, '\n'.join(lines) + '\n'
    return None

def build_checker():
    exe = os.path.join(HERE, 'u2t_check')
    UI = os.path.join(HERE, 'ui') if os.path.isdir(os.path.join(HERE, 'ui')) else os.path.normpath(os.path.join(HERE, '..', '..', 'ui'))   # next to the tools in the zip, or the repo's ui/
    src = [os.path.join(HERE, 'u2t_check.c'), os.path.join(UI, 'ui2_themes.c')]
    if os.path.exists(exe) and all(os.path.getmtime(exe) >= os.path.getmtime(s) for s in src): return exe
    inc = UI
    r = subprocess.run(['gcc', '-DU2T_HOST', '-DU2T_DIR=u2t_host_dir', '-include', os.path.join(HERE, 'hostdir.h'), '-I' + inc] + src + ['-lm', '-o', exe], capture_output=True, text=True)
    if r.returncode: raise SystemExit('could not build the validator:\n' + r.stderr)
    return exe

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('sheet'); ap.add_argument('--id', required=True); ap.add_argument('--name'); ap.add_argument('--author', default='')
    ap.add_argument('--mode', choices=['fixed', 'adaptive']); ap.add_argument('--out', default='.'); ap.add_argument('--no-atlas', action='store_true'); ap.add_argument('--paper', action='store_true', help='the sheet is a photo or scan of the printed template (JPEGs are treated so automatically)'); ap.add_argument('--check-only', action='store_true'); ap.add_argument('--screens', help='the second sheet: one 360x360 backdrop per screen'); ap.add_argument('--font', help='a font file (TTF/OTF/OTB/PCF) baked into the theme as its own letters (see u2font.py)'); ap.add_argument('--font-license', default='', help='the font\'s licence, e.g. OFL-1.1 (a font with none named is flagged)'); ap.add_argument('--font-crisp', action='store_true', help='pixel font: no antialiasing')
    a = ap.parse_args(); PAPER[0] = a.paper; reg = registry(); L = layout(reg); S = L['S']; lim = reg['limits']
    im, layered = load_sheet(a.sheet); problems = []; report = []
    r2 = registry_for_size(*im.size)   # a sheet painted at 2x is cut with the 2x variant's layout
    if r2: reg = r2; L = layout(reg); S = L['S']
    marks, err = find_marks(im, L, 150 if layered == 'paper' else 70)
    if err: raise SystemExit('SHEET REFUSED: ' + err)
    T = transform(marks, L)
    if abs(T[0] / T[1] - 1) > .02: raise SystemExit('SHEET REFUSED: the sheet is stretched (x scale %.3f, y scale %.3f); export without resizing' % (T[0], T[1]))
    if T[4] > .004: raise SystemExit('SHEET REFUSED: the sheet is rotated; the registration marks are not level')
    if not layered:   # a flat export with the white paper still in it has no transparency: sprites would get white boxes
        gx, gy, gw, gh = L['cells']['bg']; probe = crop(im, (gx, gy - 12, 8, 8), T)
        if np.asarray(probe)[..., 3].min() > 250 and np.asarray(probe)[..., :3].min() > 245:
            raise SystemExit('SHEET REFUSED: the paper is still in the export (the gap beside the first piece is opaque white). Hide the PAPER and GUIDE layers and export again.')
    byid = {e['id']: e for e in reg['elements']}; files = {}; atlas_items = []; colours = {}; nines = {}
    for rid, rect in L['swatches'].items():
        c = crop(im, (rect[0] + 20, rect[1] + 20, rect[2] - 40, rect[3] - 40), T)
        if not empty(c):
            px = np.asarray(c.convert('RGBA')).reshape(-1, 4); px = px[px[:, 3] > 128]; m = np.median(px[:, :3], axis=0).astype(int); colours[rid] = '#%02x%02x%02x' % tuple(m)
    for eid in L['order']:
        e = byid[eid]
        if e.get('status') == 'soon': continue   # not wired in the player yet: ignored, never written
        c = crop(im, L['cells'][eid], T)
        if empty(c): report.append('  -    %-12s left empty (stock look)' % eid); continue
        k = e['kind']
        if k == 'bg':
            files[e['file']] = backdrop(c, colours)
        elif k == 'mask':
            r = fit(c, (e['w'], e['h'])); arr = np.asarray(r); g = arr[..., 3] if arr[..., 3].min() < 250 else (arr[..., :3] @ np.array([.299, .587, .114])).astype(np.uint8)
            files[e['file']] = u2im(Image.fromarray(g.astype(np.uint8), 'L'), 'a8')
        elif k == 'sprite':
            bx, by = bleed_px(e)
            if e.get('bleed'):   # drawn up to 2.5x: kept as the trimmed picture plus where it sits against the button's own box (unused margin costs nothing)
                r = fit(c, (e['w'] + 2 * bx, e['h'] + 2 * by)); bb = Image.fromarray((np.asarray(r)[..., 3] > 6).astype(np.uint8) * 255).getbbox()
                if bb is None: report.append('  -    %-12s left empty (stock look)' % eid); continue
                cx0, cy0 = bx + e['w'] // 2, by + e['h'] // 2   # nothing past the 360 px screen is kept
                x0, y0, x1, y1 = max(bb[0], cx0 - 180), max(bb[1], cy0 - 180), min(bb[2], cx0 + 180), min(bb[3], cy0 + 180)
                x0 -= (x0 - bx) & 1; y0 -= (y0 - by) & 1   # offsets are stored in 2 px units: the corner sits on an even offset (PIL pads the 1 px with nothing)
                r = r.crop((x0, y0, x1, y1)); ox, oy = x0 - bx, y0 - by; atlas_items.append((eid, r, 255, (ox, oy, e['w']))); files[e['file']] = u2im(r, 'argb', 255, ox // 2, oy // 2)
            else: r = fit(c, (e['w'], e['h'])); atlas_items.append((eid, r, 0)); files[e['file']] = u2im(r, 'argb')
        elif k == 'nine':
            bx, by = bleed_px(e)
            if bx:   # keep only the overdraw margin the art really uses (an unused margin would be stored as empty corners)
                cc = fit(c, (e['w'] + 2 * bx, e['h'] + 2 * by)); bb = Image.fromarray((np.asarray(cc)[..., 3] > 6).astype(np.uint8) * 255).getbbox()
                ub = 0 if bb is None else max(0, bx - bb[0], bx - bb[1], bb[2] - (e['w'] + bx), bb[3] - (e['h'] + bx))
                c = cc.crop((bx - ub, bx - ub, e['w'] + bx + ub, e['h'] + bx + ub)); bx = ub
            e2 = dict(e, w=e['w'] + 2 * bx, h=e['h'] + 2 * bx, slice=e['slice'] + bx)   # the overdraw is part of the corners
            nines[eid] = (c, e2); r = build_nine(c, e2, reg); sl = e2['slice']; atlas_items.append(('nine_' + eid, r, sl, (bx, 0)) if bx else ('nine_' + eid, r, sl)); files[e['file']] = u2im(r, 'argb', sl, bx, 0)
        elif k == 'preview':
            b = io.BytesIO(); fit(c.convert('RGB'), (e['w'], e['h'])).save(b, 'JPEG', quality=88); files[e['file']] = b.getvalue()
        report.append('  +    %-12s %s' % (eid, e['file']))
    if a.screens:   # the Screens sheet: backdrops only
        im2, lay2 = load_sheet(a.screens, layout(reg, 'screens')); L2 = layout(registry_for_size(*im2.size, 'screens') or reg, 'screens'); mk2, err2 = find_marks(im2, L2, 150 if lay2 == 'paper' else 70)
        if err2: raise SystemExit('SCREENS SHEET REFUSED: ' + err2)
        T2 = transform(mk2, L2)
        if abs(T2[0] / T2[1] - 1) > .02 or T2[4] > .004: raise SystemExit('SCREENS SHEET REFUSED: stretched or rotated; export without resizing')
        for eid in L2['order']:
            e = byid[eid]
            if e.get('status') == 'soon': continue
            c = crop(im2, L2['cells'][eid], T2)
            if empty(c): report.append('  -    %-12s left empty (falls back to bg / stock)' % eid); continue
            files[e['file']] = backdrop(c, colours); report.append('  +    %-12s %s' % (eid, e['file']))
    # a theme over the size budget: textured panel middles (kept whole so they are not smeared) are thinned a step at a time, largest first, until it fits
    for sc in (.75, .55, .4, .25):
        if sum(len(d) for d in files.values()) <= lim['total_bytes'] or not nines: break
        MIDSCALE[0] = sc
        for eid, (c, e2) in nines.items():
            r = build_nine(c, e2, reg); sl = e2['slice']; bx = e2['slice'] - byid[eid]['slice']; files[byid[eid]['file']] = u2im(r, 'argb', sl, bx, 0)
            atlas_items = [(t[0], r) + t[2:] if t[0] == 'nine_' + eid else t for t in atlas_items]
        report.append('  (over the size budget: textured panel middles kept at %d%%)' % int(sc * 100))
    # one atlas for every sprite and panel, if it fits; else they stay separate files (the player reads both)
    if atlas_items and not a.no_atlas:
        res = pack_atlas(atlas_items, lim['atlas_max_side'])
        if res:
            sheet, txt = res
            for eid in [t[0] for t in atlas_items]: files.pop(byid[eid.replace('nine_', '')]['file'], None)
            files['atlas.u2i'] = u2im(sheet, 'argb'); files['atlas.txt'] = txt.encode(); report.append('  atlas %dx%d, %d pieces' % (sheet.size[0] + 0, sheet.size[1], len(atlas_items)))
        else: report.append('  (the pieces do not fit one %d px atlas; they are written as separate files)' % lim['atlas_max_side'])
    mode = a.mode or ('fixed' if 'bg' in colours else 'adaptive'); meta = {'format_version': reg['format_version'], 'name': a.name or a.id, 'author': a.author, 'colors': {'mode': mode}}
    if mode == 'fixed':
        if 'bg' not in colours: raise SystemExit('a fixed theme needs the bg colour square filled in on the sheet')
        meta['colors'].update(colours)
    if a.font:
        import tempfile, u2font
        with tempfile.TemporaryDirectory() as td:
            subprocess.run([sys.executable, os.path.join(HERE, 'u2font.py'), a.font, td, '--license', a.font_license] + (['--crisp'] if a.font_crisp else []), check=True)
            for f in sorted(os.listdir(td)):
                if f.endswith('.u2i'): files[f] = open(os.path.join(td, f), 'rb').read()
            fj = json.load(open(os.path.join(td, 'font.json'))); meta['font'] = {}
            for k, v in fj.items():
                _, key = k.split('.', 1)
                if '.' in key: grp, leaf = key.split('.'); meta['font'].setdefault(grp, {})[leaf] = v
                elif key == 'crisp': meta['font'][key] = 1
                else: meta['font'][key] = ''.join(ch for ch in str(v) if 32 <= ord(ch) < 127 and ch not in '"\\')[:48 if key == 'license' else 40]
        report.append('  font: %s' % meta['font'].get('name', a.font))
    files['theme.json'] = json.dumps(meta, indent=1).encode()
    out = os.path.join(a.out, a.id)
    if os.path.exists(out): shutil.rmtree(out)
    for f, d in files.items():
        p = os.path.join(out, f); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(d)
    print('\n'.join(report)); print('theme.json: %s' % ('fixed colours ' + ' '.join('%s=%s' % kv for kv in colours.items()) if mode == 'fixed' else 'adaptive'))
    r = subprocess.run([build_checker(), out], capture_output=True, text=True); print('validator:', (r.stdout or r.stderr).strip())
    if r.returncode: raise SystemExit(1)
    if a.check_only: shutil.rmtree(out); return
    zp = os.path.join(a.out, a.id + '.zip')
    with zipfile.ZipFile(zp, 'w', zipfile.ZIP_DEFLATED) as z:
        for root, _, fs in os.walk(out):
            for f in sorted(fs): full = os.path.join(root, f); z.write(full, os.path.join(a.id, os.path.relpath(full, out)))
    tot = sum(len(d) for d in files.values()); print('wrote %s  (%d files, %.1f KB of %d KB)' % (zp, len(files), tot / 1024, lim['total_bytes'] // 1024))
if __name__ == '__main__': main()
