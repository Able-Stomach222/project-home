#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""u2tpl.py: make the artist's template from the registry.
  u2tpl.py OUTDIR      writes  ui2_template.psd  (layers: PAPER, ART, GUIDE, MARKS)
                               ui2_template_guide.png  (everything visible, for printing or a flat reference)
                               ui2_template_marks.png  (only the registration marks, transparent)
                               ELEMENTS.md  (the registry as a table)
Layers: draw on ART (or your own layers above PAPER). Hide PAPER and GUIDE before you export; keep MARKS visible."""
import sys, os
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from u2layout import bleed_px, registry, layout
def font(sz):
    for p in ('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', '/usr/share/fonts/dejavu/DejaVuSans.ttf'):
        if os.path.exists(p): return ImageFont.truetype(p, sz)
    return ImageFont.load_default()
def label_l1(e): return e['label'] + ('  (not active yet: leave empty)' if e.get('status') == 'soon' else '')
def label_l2(e, S):
    t = label_l2_base(e, S); sc = e.get('scale'); return t + (' (%dx)' % sc if sc and sc != S else '')
def label_l2_base(e, S):
    """the second label line: short enough to stay inside its block (the packer reserves max(width, 210) px for it), so no text ever reaches another box"""
    if e['kind'] == 'mask': return '%dx%d px, white = shown' % (e['w'], e['h'])
    if e.get('bleed'): bx, by = bleed_px(e); return '%dx%d px, may draw to %dx%d' % (e['w'], e['h'], e['w'] + 2 * bx, e['h'] + 2 * by)
    return '%dx%d px' % (e['w'], e['h'])  # (the sheet scale is added by the caller)
def dashed(d, box, col, dash=10):
    x0, y0, x1, y1 = box
    for x in range(x0, x1, dash * 2): d.line([(x, y0), (min(x + dash, x1), y0)], fill=col); d.line([(x, y1), (min(x + dash, x1), y1)], fill=col)
    for y in range(y0, y1, dash * 2): d.line([(x0, y), (x0, min(y + dash, y1))], fill=col); d.line([(x1, y), (x1, min(y + dash, y1))], fill=col)
def make(reg=None, pale=False, sheet='parts'):
    """pale: the print version. Its guides are a pale blue the paper scan treats as blank paper (u2paper.py), so they never become part of the art."""
    reg = reg or registry(); L = layout(reg, sheet); W, H, S = L['W'], L['H'], L['S']
    gc = (176, 204, 240, 255) if pale else None
    paper = Image.new('RGBA', (W, H), (255, 255, 255, 255))
    guide = Image.new('RGBA', (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(guide); f, fs = font(20), font(15)
    marks = Image.new('RGBA', (W, H), (0, 0, 0, 0)); md = ImageDraw.Draw(marks); h = L['mark'] // 2
    for cx, cy in L['marks']: md.rectangle([cx - h, cy - h, cx + h, cy + h], fill=(0, 0, 0, 255))
    if sheet == 'parts': d.text((L['labels']['_palette'][0], L['labels']['_palette'][1] + 2), 'COLOURS: fill each square with the colour (bg, row, surf, line, text, mute, a1, a2). Leave empty to let the cover tint the theme.', fill=(80, 80, 80, 255), font=fs)
    for rid, (x, y, w, hh) in L['swatches'].items():
        dashed(d, (x, y, x + w, y + hh), (120, 120, 120, 255)); d.text((x + 4, y + hh + 2), rid, fill=(80, 80, 80, 255), font=fs)
    fh = font(30)
    for g in L['groups']:   # a header and a rule over every group, so the sheet reads as sections
        gx, gy = g['pos']; d.text((gx, gy + 4), g['name'].upper(), fill=(30, 30, 30, 255), font=fh); d.line([(gx, gy + 48), (gx + g['w'], gy + 48)], fill=(150, 150, 150, 255), width=2)
    byid = {e['id']: e for e in reg['elements']}
    for eid in L['order']:
        e = byid[eid]; Se = e.get('scale', S); x, y, w, hh = L['cells'][eid]; lx, ly = L['labels'][eid]
        d.text((lx, ly + 2), e['label'] + ('  (not active yet: leave empty)' if e.get('status') == 'soon' else ''), fill=(30, 30, 30, 255) if e.get('status') != 'soon' else (150, 150, 150, 255), font=fs); d.text((lx, ly + 22), label_l2(e, S), fill=(110, 110, 110, 255), font=fs)
        dashed(d, (x, y, x + w - 1, y + hh - 1), (230, 60, 110, 255) if e['kind'] != 'nine' else (60, 120, 230, 255))
        if e['kind'] == 'nine':   # the corners that never stretch
            s = (e['slice'] + bleed_px(e)[0]) * Se; c = (60, 120, 230, 140)   # the overdraw belongs to the corners too
            for xx in (x + s, x + w - s): d.line([(xx, y), (xx, y + hh)], fill=c)
            for yy in (y + s, y + hh - s): d.line([(x, yy), (x + w, yy)], fill=c)
        if e.get('bleed'):   # the button's own box: taps use it; everything outside it is free to draw on
            bx, by = bleed_px(e); dashed(d, (x + bx * Se, y + by * Se, x + (w - bx * Se) - 1, y + (hh - by * Se) - 1), (40, 170, 90, 255), 6)
        if e['kind'] in ('sprite',):   # a centre cross, so a round button can be centred
            d.line([(x + w // 2 - 8, y + hh // 2), (x + w // 2 + 8, y + hh // 2)], fill=(200, 200, 200, 255)); d.line([(x + w // 2, y + hh // 2 - 8), (x + w // 2, y + hh // 2 + 8)], fill=(200, 200, 200, 255))
    d.text((70, H - 38), 'ui2 theme template v%d.  Drawn at %dx (small pieces at the larger scale printed in their label). Every box is labelled above it, outside: draw only inside the boxes. Export PNG or PSD with PAPER and GUIDE hidden and MARKS visible. ' % (reg['format_version'], S), fill=(80, 80, 80, 255), font=fs)
    d.text((70, H - 72), 'MAGENTA (255,0,255) = filled with the theme colour (a darker magenta = shading).   Transparent pixels stay transparent (export a PNG with alpha).   Everything else, white and black too, is drawn as you paint it.', fill=(80, 80, 80, 255), font=fs)
    if pale:   # one pale blue for every guide line and label
        ga = np.asarray(guide).copy(); ga[..., :3] = gc[:3]; guide = Image.fromarray(ga, 'RGBA'); d = ImageDraw.Draw(guide)
        d.text((70, H - 70), 'PRINT AT 100%. Draw with dark pen, pencil or colour; pale blue guides vanish. Photograph or scan flat, all four black squares in view.', fill=gc, font=font(18))
    flat = Image.alpha_composite(Image.alpha_composite(paper, guide), marks)
    return paper, guide, marks, flat
def elements_md(reg):
    L = layout(reg); S = L['S']; out = ['# Theme elements (generated from elements.json; do not edit)', '', 'Format version %d. Draw each piece at %dx its size on the template sheet (a few small pieces are bigger on the sheet: their label says so; the builder shrinks them).' % (reg['format_version'], S), '',
        '| Piece | Group | Device size | File | Status | Notes |', '|---|---|---|---|---|---|']
    for e in reg['elements']:
        sz = '%dx%d' % (e['w'], e['h']) + (' (corners %d)' % e['slice'] if e['kind'] == 'nine' else '')
        out.append('| %s (`%s`) | %s | %s | `%s` | %s | %s |' % (e['label'], e['id'], e['group'], sz, e['file'], 'live' if e.get('status', 'live') == 'live' else 'coming', e.get('where', '')))
    lim = reg['limits']; out += ['', '## Limits', '', '- Whole theme: %d KB; any file: %d KB (atlas.u2i: %d KB); %d files in the folder; %d in icons/.' % (lim['total_bytes'] // 1024, lim['file_bytes'] // 1024, lim['atlas_bytes'] // 1024, lim['root_entries'], lim['icon_entries'])]
    return '\n'.join(out) + '\n'
def main(out):
    os.makedirs(out, exist_ok=True); reg = registry(); paper, guide, marks, flat = make(reg)
    flat.convert('RGB').save(os.path.join(out, 'ui2_template_guide.png')); marks.save(os.path.join(out, 'ui2_template_marks.png'))
    open(os.path.join(out, 'ELEMENTS.md'), 'w').write(elements_md(reg))
    _, _, _, pf = make(reg, pale=True)   # the printable one: A4 and US Letter, centred, 100% (no fit-to-page scaling needed: the page is scaled here)
    for nm, (pw, ph) in (('A4', (2480, 3508)), ('Letter', (2550, 3300))):
        sc = min((pw - 160) / pf.width, (ph - 160) / pf.height); im = pf.convert('RGB').resize((int(pf.width * sc), int(pf.height * sc)), Image.LANCZOS)
        page = Image.new('RGB', (pw, ph), 'white'); page.paste(im, ((pw - im.width) // 2, (ph - im.height) // 2)); page.save(os.path.join(out, 'ui2_template_print_%s.pdf' % nm), resolution=300)
    try:
        if paper.size[0] > 5000:   # the 2x sheet: a layered PSD would need over 2 GB of RAM to write, so the layers go out as separate PNGs (stack them in any editor: PAPER, ART, GUIDE, MARKS)
            ld = os.path.join(out, 'layers'); os.makedirs(ld, exist_ok=True)
            for nm, im in (('1_PAPER', paper), ('3_GUIDE', guide), ('4_MARKS_keep_visible', marks)): im.save(os.path.join(ld, 'ui2_template_%s.png' % nm))
            Image.new('RGBA', paper.size, (0, 0, 0, 0)).save(os.path.join(ld, 'ui2_template_2_ART_draw_here.png'))
            open(os.path.join(ld, 'README.txt'), 'w').write('Stack these four as layers, bottom to top: 1_PAPER, 2_ART (paint here), 3_GUIDE, 4_MARKS. Hide PAPER and GUIDE, keep MARKS visible, export a PNG with transparency at the full size.\n')
            raise Exception('2x sheet: layers written as PNGs in layers/')
        from psd_tools import PSDImage
        from psd_tools.api.layers import PixelLayer
        psd = PSDImage.new('RGB', paper.size)
        for name, im in (('PAPER (hide before export)', paper), ('ART (draw here)', Image.new('RGBA', paper.size, (0, 0, 0, 0))), ('GUIDE (hide before export)', guide), ('MARKS (keep visible)', marks)):
            psd.append(PixelLayer.frompil(im, psd, name, 0, 0))
        psd.save(os.path.join(out, 'ui2_template.psd'))
    except Exception as ex: print('PSD not written (%s); the PNGs are enough' % ex)
    # the Screens sheet: one 360x360 backdrop per screen, drawn at the same scale
    sp, sg, sm, sf = make(reg, sheet='screens'); sf.convert('RGB').save(os.path.join(out, 'ui2_screens_guide.png')); sm.save(os.path.join(out, 'ui2_screens_marks.png'))
    _, _, _, spf = make(reg, pale=True, sheet='screens')
    for nm, (pw, ph) in (('A4', (2480, 3508)), ('Letter', (2550, 3300))):
        sc = min((pw - 160) / spf.width, (ph - 160) / spf.height); im = spf.convert('RGB').resize((int(spf.width * sc), int(spf.height * sc)), Image.LANCZOS)
        page = Image.new('RGB', (pw, ph), 'white'); page.paste(im, ((pw - im.width) // 2, (ph - im.height) // 2)); page.save(os.path.join(out, 'ui2_screens_print_%s.pdf' % nm), resolution=300)
    print('template: %dx%d  ->  %s' % (paper.size[0], paper.size[1], out))
if __name__ == '__main__': main(sys.argv[1] if len(sys.argv) > 1 else 'template_out')
