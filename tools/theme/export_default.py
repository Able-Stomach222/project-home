#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""export_default.py: build the DEFAULT theme: the stock look re-drawn as a real theme (format_version 2) and packed by the same slicer every artist uses.
Pieces whose stock look is a live colour (a gradient, the cover-tinted overlay) are left empty, so those still come from the player. White art = a role colour
(the cutout rule); grey = shading; black translucent panels are drawn as they are.
usage: export_default.py [OUTDIR]   -> OUTDIR/Default/ and OUTDIR/Default.zip"""
import os
SIM = os.environ.get('SIM_DIR', 'sim')
import sys, os, subprocess, tempfile
import numpy as np
from PIL import Image, ImageDraw
from u2layout import layout, registry, HERE, bleed_px
S = registry()["sheet"]["scale"]; SS = 4   # sheet scale (from the registry, so the art always matches the template), and the supersampling used to antialias
W_ = (255, 255, 255, 255)
def to_key(im):
    """the stock art is drawn in white/grey where the code fills a role colour: write those pixels in the fill key (magenta, brightness = the grey), keep real colours as they are"""
    a = np.asarray(im.convert('RGBA')).astype(float); mx = a[..., :3].max(axis=2); mn = a[..., :3].min(axis=2); sat = np.where(mx > 0, (mx - mn) / np.maximum(mx, 1), 0)
    wn = 1 - np.clip((sat - .05) / .13, 0, 1); k = np.stack([mx, np.zeros_like(mx), mx], axis=2)
    a[..., :3] = a[..., :3] * (1 - wn[..., None]) + k * wn[..., None]; return Image.fromarray(a.round().astype(np.uint8), 'RGBA')
def pill(d, box, r, fill): d.rounded_rectangle(box, radius=r, fill=fill)
def panel(w, h, r, fill):   # a rounded panel at device size, drawn at S*SS then reduced
    im = Image.new('RGBA', (w * S * SS, h * S * SS), (0, 0, 0, 0)); d = ImageDraw.Draw(im); pill(d, [0, 0, w * S * SS - 1, h * S * SS - 1], int(r * S * SS), fill); return im
def stock_glyph(w, kind):
    """the stock transport glyph's own coverage, read off the stock Now Playing screenshot (device pixels, the disc is a flat dark so white-vs-disc is the coverage): w x w, or None"""
    shot = SIM + '/st_now.ppm'
    if not os.path.exists(shot): return None
    A = np.asarray(Image.open(shot).convert('RGB')).astype(float); ox, oy = {'prev': (43, 158), 'pause': (136, 136), 'play': (136, 136), 'next': (253, 158)}[kind]
    sub = A[oy:oy + w, ox:ox + w, 1]; yy, xx = np.mgrid[0:w, 0:w]; r = np.hypot(xx - w / 2 + .5, yy - w / 2 + .5); a = np.clip((sub - 30) / (241 - 30), 0, 1); a[r > w * .39] = 0; a[a < .04] = 0
    return a
def glyph(w, kind):
    """stock-matched glyphs (measured from the stock Now Playing screen, device px): pause = two 8x28 bars 8 apart; skip = 3 px bar + 21x24 triangle; play = 24x28 triangle"""
    n = w * S * SS; im = Image.new('RGBA', (n, n), (0, 0, 0, 0)); d = ImageDraw.Draw(im); c = n / 2; u = S * SS
    d.ellipse([0, 0, n - 1, n - 1], fill=(21, 22, 27, 235))   # the stock dark disc: the island's darkness (K_BG at 235) (a near-black at 88%: the cover-aware overlay colour is approximated)
    g = stock_glyph(w, kind) if kind in ('pause', 'prev', 'next') else None
    if g is not None:
        ga = Image.fromarray((g * 255).astype(np.uint8), 'L').resize((n, n), Image.NEAREST); wl = Image.new('RGBA', (n, n), W_); wl.putalpha(ga); im.alpha_composite(wl); return im
    if kind == 'pause':
        for x0 in (-12, 4): d.rounded_rectangle([c + x0 * u, c - 14 * u, c + (x0 + 8) * u, c + 14 * u], radius=2 * u, fill=W_)
    elif kind == 'play': d.polygon([(c - 10 * u, c - 14 * u), (c - 10 * u, c + 14 * u), (c + 14 * u, c)], fill=W_)
    else:   # measured on the stock Now Playing: a bar 4 wide x 25 tall, a triangle 17 wide x 23 tall, tip 4 px from the disc centre, base 13 px on the other side
        s = 1 if kind == 'prev' else -1
        d.rectangle([min(c - s * 12 * u, c - s * 8 * u), c - 12.5 * u, max(c - s * 12 * u, c - s * 8 * u) - 1, c + 12.5 * u - 1], fill=W_)
        d.polygon([(c + s * 13 * u, c - 11.5 * u), (c + s * 13 * u, c + 11.5 * u), (c - s * 4 * u, c)], fill=W_)
    return im
def lock_chev():
    """the lock screen's chevron, as the stock draws it (17 x 9 px, a 1 px line: wider than its 14 x 7 box, so it is drawn past the box): its coverage read off the stock Lock screenshot. -> (image at sheet scale, dx, dy in device px from the box corner)"""
    shot = SIM + '/st_lock.ppm'
    if not os.path.exists(shot): return chev(14, 7)
    A = np.asarray(Image.open(shot).convert('L')).astype(float)[153:162, 317:334]; a = np.clip((A - 6) / (240 - 6), 0, 1); a[a < .05] = 0
    im = Image.new('RGBA', (17 * S, 9 * S), W_); im.putalpha(Image.fromarray((a * 255).astype(np.uint8), 'L').resize((17 * S, 9 * S), Image.NEAREST)); return im, -1, -1
def chev(w, h):
    n, m = w * S * SS, h * S * SS; im = Image.new('RGBA', (n, m), (0, 0, 0, 0)); d = ImageDraw.Draw(im); t = 2.2 * S * SS
    d.line([(t, t), (n / 2, m - t), (n - t, t)], fill=W_, width=int(t), joint='curve'); return im

def glow():
    """the stock cover glow as a 360x360 white-on-see-through picture: the same radial falloff, the same dither noise (xorshift32, row by row), alpha 0..77, from y=110 down. The player tints it with the cover's main colour (a2) over the live ground."""
    a = np.zeros((360, 360), np.uint8); nh = 88172645; yy, xx = np.mgrid[0:250, 0:360]; d = np.hypot(xx - 180, yy - 250); base = np.where(d < 249, 77 * (1 - d / 249), 0.0)
    for y in range(250):
        for x in range(360):
            nh ^= (nh << 13) & 0xffffffff; nh ^= nh >> 17; nh ^= (nh << 5) & 0xffffffff
            nz = (nh & 0xffff) / 65535 - .5 + ((nh >> 16) & 0xffff) / 65535 - .5; v = base[y, x] + nz; a[110 + y, x] = 0 if v < 0 else int(v + .5)
    return a
GLOW_SCREENS = ('bg', 'bg_menu', 'bg_genres', 'bg_queue', 'bg_usb', 'bg_home', 'bg_dial')   # Now Playing and Lock draw no glow: their backdrops are left empty on purpose (empty = nothing)

UI = os.path.join(HERE, '..', '..', 'ui')
def icon_a8(name, n, h=None):
    """a stock glyph's own pixels (the A8 map in ui2_icons.c), n x n"""
    import re
    t = open(os.path.join(UI, 'ui2_icons.c')).read(); m = re.search(r'u2ic_%s_%d_map\[\]\s*=\s*\{([^}]*)\}' % (name, n), t)
    return np.array([int(v) for v in m.group(1).split(',') if v.strip()], np.uint8).reshape(h or n, n)
def usb_btn(on):
    """the DAC button: the stock disc (surf) with the usb glyph 12,11 px in; on = the glyph in the stock green (drawn as it is), off = white (the muted role colour)"""
    n = 108 * S * SS; im = Image.new('RGBA', (n, n), (0, 0, 0, 0)); d = ImageDraw.Draw(im); d.ellipse([0, 0, n - 1, n - 1], fill=SURF + (255,))
    a = Image.fromarray(icon_a8('usb', 84), 'L').resize((84 * S * SS, 84 * S * SS), Image.LANCZOS); col = (0x3b, 0xd5, 0x24) if on else (255, 255, 255)
    g = Image.new('RGBA', a.size, col + (255,)); g.putalpha(a); im.alpha_composite(g, (12 * S * SS, 11 * S * SS)); return im
def disc(w, rgba):
    n = w * S * SS; im = Image.new('RGBA', (n, n), (0, 0, 0, 0)); ImageDraw.Draw(im).ellipse([0, 0, n - 1, n - 1], fill=rgba); return im
def battery():
    n, m = 36 * S * SS, 16 * S * SS; k = S * SS; im = Image.new('RGBA', (n, m), (0, 0, 0, 0)); d = ImageDraw.Draw(im); oy = (16 - 15.17) / 2
    d.rectangle([0, oy * k, 32.84 * k - 1, (oy + 15.17) * k - 1], fill=W_); d.rectangle([32.84 * k, (8 - 3.755) * k, 36 * k - 1, (8 + 3.755) * k - 1], fill=W_); return im
def revbtn():
    t = open(os.path.join(UI, 'ui2_rev_icon.h')).read(); v = [int(x, 16) for x in __import__('re').findall(r'0x[0-9a-fA-F]+', t.split('{', 1)[1])][:43 * 43]
    a = np.array(v, np.uint32).reshape(43, 43); rgba = np.dstack([(a >> 16) & 255, (a >> 8) & 255, a & 255, a >> 24]).astype(np.uint8)
    return Image.fromarray(rgba, 'RGBA').resize((43 * S * SS, 43 * S * SS), Image.NEAREST)
def grip():
    """the queue's two drag bars (26 x 19 css, 5 css thick, 14 apart), in device px"""
    n, m = 19 * S * SS, 14 * S * SS; im = Image.new('RGBA', (n, m), (0, 0, 0, 0)); d = ImageDraw.Draw(im); k = S * SS * .72
    for b in range(2): d.rounded_rectangle([0, b * 14 * k, 26 * k - 1, (b * 14 + 5) * k - 1], radius=2 * k, fill=W_)
    return im
def home(kind):
    """the stock Home glyph's own pixels (the A8 map in ui2_icons.c), 24 x 20 px, in white"""
    a = icon_a8(kind, 24, 20); return Image.fromarray(np.dstack([np.full((20, 24), 255, np.uint8)] * 3 + [a]), 'RGBA').resize((24 * S * SS, 20 * S * SS), Image.NEAREST)
SURF = (48, 33, 43)   # the stock surf of the sim's cover (the DAC disc is drawn as it is: one fixed colour)
BLACK = lambda a: (0, 0, 0, a)
ART = {   # id -> function() -> RGBA at S*SS scale
 'play': lambda: glyph(88, 'play'), 'pause': lambda: glyph(88, 'pause'), 'prev': lambda: glyph(64, 'prev'), 'next': lambda: glyph(64, 'next'),
 'tabon': lambda: panel(75, 26, 13, W_), 'taboff': lambda: panel(75, 26, 13, W_), 'chipon': lambda: panel(121, 29, 8, W_), 'chipoff': lambda: panel(121, 29, 8, W_),
 'aptrkon': lambda: panel(51, 22, 11, W_), 'aptrkoff': lambda: panel(51, 22, 11, W_), 'bubble': lambda: panel(46, 40, 20, W_),
 'usbchip': lambda: panel(130, 31, 15.5, W_), 'poprow': lambda: panel(115, 45, 22.5, W_), 'qgrab': lambda: panel(40, 6, 3, (255, 255, 255, 77)),
 'albbar': lambda: panel(89, 22, 0, BLACK(190)), 'albtag': lambda: panel(43, 13, 1.5, BLACK(140)), 'mini': lambda: panel(194, 42, 21, BLACK(242)),
 'usboff': lambda: usb_btn(False), 'usbon': lambda: usb_btn(True), 'battery': battery, 'revbtn': revbtn,
 'apknobon': lambda: disc(18, W_), 'apknoboff': lambda: disc(18, W_), 'doton': lambda: disc(16, W_), 'dotoff': lambda: disc(16, W_),
 'menusel': lambda: panel(279, 48, 4.3, W_), 'clockpill': lambda: panel(100, 34, 17.3, W_), 'npbox': lambda: panel(184, 131, 25.2, W_),
 'qgrip': grip, 'rimknob': lambda: disc(14, W_), 'home': lambda: home('home'), 'homef': lambda: home('homef'),
 'toast': lambda: panel(166, 32, 16, BLACK(170)), 'toast_big': lambda: panel(173, 55, 10, BLACK(215)), 'lockchev': lock_chev,
}
def main(out):
    reg = registry(); L = layout(reg); byid = {e['id']: e for e in reg['elements']}
    marks = Image.open(os.path.join(out, 'tpl', 'ui2_template_marks.png')).convert('RGBA'); art = Image.new('RGBA', marks.size, (0, 0, 0, 0))
    for rid, (x, y, w, h) in L['swatches'].items():   # colours: the stock palette's neutral midpoint; the player's own adaptive colours still drive a v2 default (mode adaptive)
        pass
    for eid, fn in ART.items():
        e = byid[eid]; x, y, w, h = L['cells'][eid]; bx, by = bleed_px(e); r = fn(); dx = dy = 0; Se = e.get('scale', S)   # a small piece is drawn bigger on the sheet (its own scale)
        if isinstance(r, tuple):
            im, dx, dy = r   # already at sheet scale, and it sits past its box
            if Se != S: im = im.resize((im.width * Se // S, im.height * Se // S), Image.NEAREST)
        else: im = r if isinstance(r, Image.Image) and r.size == (e['w'] * Se, e['h'] * Se) else r.resize((e['w'] * Se, e['h'] * Se), Image.BOX)
        im = to_key(im); art.alpha_composite(im, (x + (bx + dx) * Se, y + (by + dy) * Se))   # drawn inside the button's own box: the stock look does not overdraw
    shot = SIM + '/st_menu.ppm'
    if os.path.exists(shot) and 'preview' in L['cells']:   # the picker thumbnail: the stock Home menu as the player draws it
        x, y, w, h = L['cells']['preview']; art.alpha_composite(Image.open(shot).convert('RGBA').resize((w, h), Image.LANCZOS), (x, y))
    g = glow(); gim = Image.fromarray(np.dstack([np.full((360, 360), 255, np.uint8), np.zeros((360, 360), np.uint8), np.full((360, 360), 255, np.uint8), g]), 'RGBA'); x, y, w, h = L['cells']['bg']; art.alpha_composite(gim.resize((w, h), Image.LANCZOS), (x, y))
    scr = None
    if os.path.exists(os.path.join(out, 'tpl', 'ui2_screens_marks.png')):
        L2 = layout(reg, 'screens'); m2 = Image.open(os.path.join(out, 'tpl', 'ui2_screens_marks.png')).convert('RGBA'); a2 = Image.new('RGBA', m2.size, (0, 0, 0, 0))
        for eid in GLOW_SCREENS:
            if eid in L2['cells'] and next((e.get('status') for e in reg['elements'] if e['id'] == eid), None) != 'soon': x, y, w, h = L2['cells'][eid]; a2.alpha_composite(gim.resize((w, h), Image.LANCZOS), (x, y))
        scr = os.path.join(out, 'default_screens.png'); Image.alpha_composite(a2, m2).save(scr)
    sheet = Image.alpha_composite(art, marks); sp = os.path.join(out, 'default_sheet.png'); sheet.save(sp)
    r = subprocess.run([sys.executable, os.path.join(HERE, 'u2pack.py'), sp, '--id', 'Default', '--name', 'Default', '--author', 'project HOME', '--mode', 'adaptive', '--out', out] + (['--screens', scr] if scr else []), capture_output=True, text=True)
    print(r.stdout[-900:], r.stderr[-400:])
if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else 'default_out'; os.makedirs(os.path.join(out, 'tpl'), exist_ok=True)
    subprocess.run([sys.executable, os.path.join(HERE, 'u2tpl.py'), os.path.join(out, 'tpl')], capture_output=True); main(out)
