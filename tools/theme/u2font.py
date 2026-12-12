#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""u2font.py: a font file (TTF/OTF/OTB/PCF/WOFF) to a theme's glyph sheets, the same ones the builder page bakes in the browser.
  python3 u2font.py MyFont.ttf outdir --license OFL-1.1 [--name "My Font"] [--small 16] [--large 28] [--crisp] [--png]
  python3 u2font.py --from-png dir outdir [--license ...]        (re-pack hand-edited letters_*.png pages)
Writes into outdir, ready to sit in a theme folder:
  font_s_a.u2i font_s_b.u2i   small sheet, 16x20 cells, 12 columns x 8 rows: page a = ASCII 32..127, page b = Latin-1 160..255
  font_l_a.u2i font_l_b.u2i   large sheet, 28x32 cells, same layout
  font.json                   the theme.json keys to merge (font.name, font.license, font.small.base, ...)
  --png also writes letters_{small,large}_{a,b}.png (white ink on transparent) so any glyph can be repainted by hand, then --from-png packs them back.
Letters are drawn at native device pixels, never scaled (a pixel font stays whole pixels with --crisp). A glyph that does not fit its cell is reported, not squeezed; a character the font lacks
is left blank, and the player draws blanks with the stock font. Spacing is automatic from the ink. The font file itself never goes into a theme: only these pixels do, so check the font's
licence allows that (OFL, CC0, public domain, or your own font are fine; many commercial fonts forbid embedding), and name it in --license."""
import argparse, json, os, struct, sys
from PIL import Image, ImageDraw, ImageFont
import re
_D = os.path.dirname(os.path.abspath(__file__))
_H = open(next(p for p in (os.path.join(_D, 'ui', 'ui2_font.h'), os.path.join(_D, '..', '..', 'ui', 'ui2_font.h')) if os.path.exists(p))).read()   # next to the tools in the zip, or the repo's ui/
_c = lambda k: int(re.search(r'#define U2F_%s\s+(\d+)' % k, _H).group(1))      # one source of truth: the player's header
COLS, ROWS = _c('COLS'), _c('ROWS')
SIZES = {'small': (_c('SMALL_W'), _c('SMALL_H'), 's'), 'large': (_c('LARGE_W'), _c('LARGE_H'), 'l')}
PAGES = (('a', 32), ('b', 160))          # first character of each page (96 cells each)
def u2im_a8(path, im):
    a = im.getchannel('A') if im.mode == 'RGBA' else im.convert('L')
    open(path, 'wb').write(b'U2IM' + struct.pack('<HHBBBB', a.width, a.height, 2, 0, 0, 0) + a.tobytes())
def render(fontpath, name, px, crisp):
    cw, ch, _ = SIZES[name]; ft = ImageFont.truetype(fontpath, px)
    nd = bytes(ft.getmask('\uffff'))                                          # the font's own "missing" box: a character that draws as that is not in the font
    glyphs, missing = {}, []                                                  # c -> (ink image, rows above the baseline, rows below it)
    for pg, first in PAGES:
        for i in range(COLS * ROWS):
            c = first + i
            if c == 127 or c == 32 or c == 160: continue                      # DEL and the spaces carry no ink
            cell = Image.new('L', (cw * 3, ch * 3), 0)
            ImageDraw.Draw(cell).text((cw, ch * 2), chr(c), font=ft, fill=255, anchor='ls')
            if bytes(ft.getmask(chr(c))) == nd: missing.append(chr(c)); continue
            if crisp: cell = cell.point(lambda v: 255 if v > 127 else 0)
            box = cell.getbbox()
            if box: glyphs[c] = (cell.crop(box), ch * 2 - box[1], box[3] - ch * 2)
    asc = max([g[1] for g in glyphs.values()] or [0]); desc = max([g[2] for g in glyphs.values()] or [0])
    asc0, desc0 = ft.getmetrics(); base = max(asc, min((ch - (asc0 + desc0)) // 2 + asc0, ch - desc))   # stand on the font's own line when everything fits; otherwise on the row the tallest accent and deepest tail allow
    pages, bad = {}, []
    for pg, first in PAGES:
        sheet = Image.new('RGBA', (cw * COLS, ch * ROWS), (255, 255, 255, 0))
        for i in range(COLS * ROWS):
            c = first + i
            if c not in glyphs: continue
            ink, up, down = glyphs[c]; bw, bh = ink.size; top = base - up
            if bw > cw or top < 0 or top + bh > ch: bad.append(chr(c)); continue
            tile = Image.new('RGBA', (bw, bh), (255, 255, 255, 0)); tile.putalpha(ink)
            sheet.alpha_composite(tile, ((i % COLS) * cw + (cw - bw) // 2, (i // COLS) * ch + top))
        pages[pg] = sheet
    space = max(1, round(ft.getlength(' ')) + (2 if name == 'large' else 1))                                   # a space is as wide as the font says (the ink-trimmed letters carry no side room of their own)
    return pages, base, bad, missing, space
def autosize(fontpath, name, crisp, lo=6):
    """the biggest size at which every glyph the font has fits its cell"""
    best = lo
    for px in range(lo, SIZES[name][1] + 1):
        if not render(fontpath, name, px, crisp)[2]: best = px
    return best
def meta(name, lic, bases, spaces=None, crisp=False):
    m = {'font.license': lic}
    if crisp: m['font.crisp'] = 1   # a pixel font: the player never squeezes its letters
    if name: m['font.name'] = name
    for k, b in bases.items(): m['font.%s.base' % k] = b
    for k, v in (spaces or {}).items(): m['font.%s.space' % k] = v
    return m
def main():
    ap = argparse.ArgumentParser(); ap.add_argument('font'); ap.add_argument('out'); ap.add_argument('--small', type=int, default=0, help='font size in px for the small sheet (0 = the biggest that fits)'); ap.add_argument('--large', type=int, default=0)
    ap.add_argument('--crisp', action='store_true'); ap.add_argument('--license', default=''); ap.add_argument('--name', default=''); ap.add_argument('--png', action='store_true')
    ap.add_argument('--from-png', action='store_true', help='FONT is a folder of letters_<small|large>_<a|b>.png: pack them (the baseline row is read from font.json there, else the default)')
    a = ap.parse_args(); os.makedirs(a.out, exist_ok=True); bases, spaces = {}, {}
    if a.from_png:
        old = {}
        try: old = json.load(open(os.path.join(a.font, 'font.json')))
        except OSError: pass
        for name, (cw, ch, t) in SIZES.items():
            for pg, _ in PAGES:
                p = os.path.join(a.font, 'letters_%s_%s.png' % (name, pg))
                if not os.path.exists(p): continue
                im = Image.open(p).convert('RGBA')
                if im.size != (cw * COLS, ch * ROWS): sys.exit('%s is %dx%d, it must be %dx%d' % (p, im.width, im.height, cw * COLS, ch * ROWS))
                u2im_a8(os.path.join(a.out, 'font_%s_%s.u2i' % (t, pg)), im)
            if 'font.%s.base' % name in old: bases[name] = old['font.%s.base' % name]
            if 'font.%s.space' % name in old: spaces[name] = old['font.%s.space' % name]
        m = meta(a.name or old.get('font.name', ''), a.license or old.get('font.license', ''), bases, spaces, a.crisp)
    else:
        for name, px in (('small', a.small), ('large', a.large)):
            if not px: px = autosize(a.font, name, a.crisp)
            pages, base, bad, missing, space = render(a.font, name, px, a.crisp); bases[name] = base; spaces[name] = space; t = SIZES[name][2]
            for pg, sheet in pages.items():
                u2im_a8(os.path.join(a.out, 'font_%s_%s.u2i' % (t, pg)), sheet)
                if a.png: sheet.save(os.path.join(a.out, 'letters_%s_%s.png' % (name, pg)))
            print('%-5s %2d px  cells %dx%d  baseline row %d  %s%s' % (name, px, SIZES[name][0], SIZES[name][1], base, ('DOES NOT FIT: ' + ' '.join(bad) + '  (lower the size)') if bad else 'every glyph fits', ('   not in the font (stock draws them): ' + ''.join(missing)) if missing else ''))
        m = meta(a.name or os.path.splitext(os.path.basename(a.font))[0], a.license, bases, spaces, a.crisp)
    json.dump(m, open(os.path.join(a.out, 'font.json'), 'w'), indent=1)
    if not m.get('font.license'): print('WARNING: no --license given. A theme that carries a font must say what licence lets it (OFL-1.1, CC0, "own work" ...); the validator will warn on a blank one.')
if __name__ == '__main__': main()
