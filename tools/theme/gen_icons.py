# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""Draws every built-in icon of ui/ui2_icons.c from plain geometry (polygons, rounded rectangles, strokes, circles),
so the origin of each picture is this file and nothing else. The two lock-screen hints are Inter text (SIL OFL 1.1).

    python3 tools/theme/gen_icons.py            rewrite the picture arrays in ui/ui2_icons.c
    python3 tools/theme/gen_icons.py --sheet X  also write a contact sheet PNG to X

Every icon is an 8-bit mask (LV_COLOR_FORMAT_A8) drawn 8x too big and averaged down, so edges are smooth."""
import math, os, re, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

SS = 8
HERE = os.path.dirname(os.path.abspath(__file__))
OUT_C = os.path.join(HERE, '..', '..', 'ui', 'ui2_icons.c')
INTER = [os.environ.get('U2_INTER_FONT', ''), '/usr/share/fonts/opentype/inter/Inter-Medium.otf',
         '/usr/share/fonts/truetype/inter/Inter-Medium.ttf']


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.im = Image.new('L', (w * SS, h * SS), 0)
        self.d = ImageDraw.Draw(self.im)

    def _p(self, pts): return [(x * SS, y * SS) for x, y in pts]
    def poly(self, pts, fill=255): self.d.polygon(self._p(pts), fill=fill)
    def rect(self, x0, y0, x1, y1, r=0.0, fill=255):
        if r <= 0: self.d.rectangle([x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1], fill=fill)
        else: self.d.rounded_rectangle([x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1], radius=r * SS, fill=fill)
    def circle(self, cx, cy, r, fill=255):
        self.d.ellipse([(cx - r) * SS, (cy - r) * SS, (cx + r) * SS - 1, (cy + r) * SS - 1], fill=fill)
    def ring(self, cx, cy, r, t):
        self.circle(cx, cy, r); self.circle(cx, cy, r - t, 0)
    def line(self, pts, t, round_caps=True):
        p = self._p(pts); self.d.line(p, fill=255, width=max(1, int(t * SS)), joint='curve')
        if round_caps:
            for x, y in (p[0], p[-1]): self.d.ellipse([x - t * SS / 2, y - t * SS / 2, x + t * SS / 2, y + t * SS / 2], fill=255)
    def rrect_outline(self, x0, y0, x1, y1, r, t):
        self.rect(x0, y0, x1, y1, r); self.rect(x0 + t, y0 + t, x1 - t, y1 - t, max(0, r - t), 0)
    def arrow_head(self, x, y, dx, dy, size):
        """a filled triangle whose tip is (x, y) and which points along (dx, dy)"""
        n = math.hypot(dx, dy); dx, dy = dx / n, dy / n; px, py = -dy, dx
        self.poly([(x, y), (x - dx * size + px * size * 0.62, y - dy * size + py * size * 0.62),
                   (x - dx * size - px * size * 0.62, y - dy * size - py * size * 0.62)])
    def done(self): return self.im.resize((self.w, self.h), Image.LANCZOS)


def bars(s, heights, gap_frac=0.5):
    n = len(heights); c = Canvas(s, s); bw = s / (n + (n - 1) * gap_frac + 0.0) * 0.92
    gap = bw * gap_frac; x = (s - (n * bw + (n - 1) * gap)) / 2
    for hgt in heights:
        c.rect(x, s - 1 - hgt * (s - 2), x + bw, s - 1, bw * 0.25); x += bw + gap
    return c.done()


def np_icon(s): return bars(s, [0.45, 0.85, 0.65, 1.0] if s >= 20 else [0.5, 0.9, 0.7])


def npb_icon(s):
    return bars(s, [0.42, 0.7, 0.56, 1.0, 0.8][:4], 0.45)


def battery(s, fill=0.55):
    c = Canvas(s, s); t = max(1.6, s / 11); bh = s * 0.62; y0 = (s - bh) / 2; x1 = s - 2.4
    c.rrect_outline(0.6, y0, x1, y0 + bh, s * 0.17, t)
    c.rect(x1 + 0.7, y0 + bh * 0.3, s - 0.4, y0 + bh * 0.7, 0.6)
    m = t + max(1.2, s / 14); c.rect(0.6 + m, y0 + m, 0.6 + m + (x1 - 0.6 - 2 * m) * fill, y0 + bh - m, 0.8)
    return c.done()


def skip(s, forward):
    c = Canvas(s, s); bw = max(2.0, s * 0.11); pad = s * 0.10; top, bot = s * 0.12, s * 0.88
    if forward:
        c.poly([(pad, top), (s - pad - bw - s * 0.04, s / 2), (pad, bot)]); c.rect(s - pad - bw, top, s - pad, bot, bw * 0.25)
    else:
        c.poly([(s - pad, top), (pad + bw + s * 0.04, s / 2), (s - pad, bot)]); c.rect(pad, top, pad + bw, bot, bw * 0.25)
    return c.done()


def play(s):
    c = Canvas(s, s); p = s * 0.12
    c.poly([(p + s * 0.02, p), (s - p, s / 2), (p + s * 0.02, s - p)]); return c.done()


def pause(s):
    c = Canvas(s, s); bw = s * 0.28; gap = s * 0.16; x = (s - 2 * bw - gap) / 2; y0, y1 = s * 0.08, s * 0.92
    c.rect(x, y0, x + bw, y1, bw * 0.15); c.rect(x + bw + gap, y0, x + 2 * bw + gap, y1, bw * 0.15); return c.done()


def chev(s):
    c = Canvas(s, s); c.line([(s * 0.34, s * 0.16), (s * 0.68, s * 0.5), (s * 0.34, s * 0.84)], max(1.6, s * 0.15)); return c.done()


def dots(s):
    c = Canvas(s, s); r = s * 0.095 + 0.5; y = s * 0.5
    for x in (s * 0.17, s * 0.5, s * 0.83): c.circle(x, y, r)
    return c.done()


def shuffle(s):
    c = Canvas(s, s); t = s * 0.1; a, b = s * 0.12, s * 0.80
    c.line([(a, s * 0.28), (s * 0.34, s * 0.28), (s * 0.62, s * 0.72), (b - s * 0.06, s * 0.72)], t, False)
    c.line([(a, s * 0.72), (s * 0.34, s * 0.72), (s * 0.62, s * 0.28), (b - s * 0.06, s * 0.28)], t, False)
    c.arrow_head(s * 0.96, s * 0.28, 1, 0, s * 0.2); c.arrow_head(s * 0.96, s * 0.72, 1, 0, s * 0.2); return c.done()


def repeat(s):
    c = Canvas(s, s); t = max(1.5, s * 0.1); l, r, tp, bt = s * 0.1, s * 0.9, s * 0.28, s * 0.72
    c.line([(l + s * 0.08, tp), (r - s * 0.2, tp)], t, False); c.line([(r - s * 0.2, tp), (r, tp + s * 0.1), (r, bt - s * 0.12)], t, False)
    c.line([(r - s * 0.08, bt), (l + s * 0.2, bt)], t, False); c.line([(l + s * 0.2, bt), (l, bt - s * 0.1), (l, tp + s * 0.12)], t, False)
    c.arrow_head(r - s * 0.12, tp, 1, 0, s * 0.22) if False else None
    c.arrow_head(r - s * 0.04, tp - s * 0.0, 1, 0, s * 0.2); c.arrow_head(l + s * 0.04, bt, -1, 0, s * 0.2); return c.done()


def listicon(s, tail):
    c = Canvas(s, s); t = max(1.6, s * 0.09); x0, x1 = s * 0.1, s * 0.66
    for i, y in enumerate((s * 0.2, s * 0.42, s * 0.64)):
        c.line([(x0, y), (x1 - (s * 0.16 if i == 2 else 0), y)], t)
    if tail == 'play': c.poly([(s * 0.62, s * 0.52), (s * 0.94, s * 0.72), (s * 0.62, s * 0.92)])
    else: c.line([(s * 0.78, s * 0.56), (s * 0.78, s * 0.94)], t); c.line([(s * 0.59, s * 0.75), (s * 0.97, s * 0.75)], t)
    return c.done()


def trash(s):
    c = Canvas(s, s); t = max(1.5, s * 0.085)
    c.rect(s * 0.1, s * 0.2, s * 0.9, s * 0.2 + t, t / 2); c.rect(s * 0.36, s * 0.08, s * 0.64, s * 0.08 + t, t / 2)
    c.line([(s * 0.2, s * 0.3), (s * 0.27, s * 0.92), (s * 0.73, s * 0.92), (s * 0.8, s * 0.3)], t)
    for x in (s * 0.4, s * 0.6): c.line([(x, s * 0.42), (x, s * 0.8)], t * 0.85)
    return c.done()


def grip(s):
    c = Canvas(s, s); t = s * 0.13
    for y in (s * 0.38, s * 0.62): c.rect(s * 0.1, y - t / 2, s * 0.9, y + t / 2, t / 2)
    return c.done()


def from_mask(name, s):
    """An icon drawn by hand: tools/theme/icons_src/<name> is an 8-bit mask (the glyph's coverage, 578 px square = the whole 150 css disc), scaled to s."""
    im = Image.open(os.path.join(HERE, 'icons_src', name)).convert('L')
    bb = im.point(lambda v: 255 if v > 40 else 0).getbbox()   # the glyph's own box: centre it on the disc, both ways
    if bb:
        dx, dy = int(round(im.size[0] / 2 - (bb[0] + bb[2]) / 2)), int(round(im.size[1] / 2 - (bb[1] + bb[3]) / 2))
        sh = Image.new('L', im.size, 0); sh.paste(im, (dx, dy)); im = sh
    return im.resize((s, s), Image.LANCZOS)


def home(w, h, filled):
    """The house of icons_src/home.svg (its four stroked paths, in that file's 294 x 243 box): two roof lines, the walls, and the doorway cut into the floor.
    Outline = the strokes; filled = the same silhouette solid, doorway left open."""
    X0, Y0, VW, VH = 92.76 + 8.7, 68.12 + 8.7, 294.47 - 17.4, 242.62 - 17.4   # the geometry's own bounds (the stroke's half width trimmed off)
    def pt(x, y): return ((x - 92.76265 - 8.75 + 8.75 * 0) / (294.47 - 17.5) * (w - 2.2) + 1.1 + 0.0, (y - 68.12194 - 8.75) / (242.62 - 17.5) * (h - 2.2) + 1.1)
    # the paths of the SVG, in its own coordinates (the group's translate(-92.76, -68.12) is applied by pt)
    P = lambda x, y: pt(x + 92.76265, y + 68.12194)
    roofR = [P(378.48736 - 92.76265, 193.63246 - 68.12194)]  # placeholder, replaced below
    segs = [
        [(378.48736, 193.63246), (240.45163, 76.87194)],
        [(339.76833, 164.9169), (339.76833, 301.99435), (273.34, 301.99435), (273.34, 215.92292), (238.34, 215.92292)],
        [(239.54837, 77.1981), (101.51265, 193.95862)],
        [(241.33408, 215.92291), (206.33408, 215.92291), (206.33408, 301.99435), (139.90551, 301.99435), (139.90551, 164.91690)],
    ]
    def q(x, y): return ((x - 101.51) / (378.49 - 101.51) * (w - 2.6) + 1.3, (y - 76.87) / (301.99 - 76.87) * (h - 2.6) + 1.3)
    t = max(1.7, w * 0.078); c = Canvas(w, h)
    if filled:
        body = [q(101.51, 193.96), q(240.0, 77.0), q(378.49, 193.63), q(339.77, 193.63), q(339.77, 301.99), q(273.34, 301.99), q(273.34, 215.92),
                q(206.33, 215.92), q(206.33, 301.99), q(139.91, 301.99), q(139.91, 193.63)]
        c.poly(body)
        for sg in segs: c.line([q(*p) for p in sg], t)
    else:
        for sg in segs: c.line([q(*p) for p in sg], t)
    return c.done()


def hint(glow):
    W, H, S = 164, 30, 4
    path = next((p for p in INTER if p and os.path.exists(p)), None)
    if not path: sys.exit('Inter Medium not found: set U2_INTER_FONT=/path/to/Inter-Medium.otf')
    f = ImageFont.truetype(path, int(13.5 * S)); t = 'Swipe up to unlock'
    im = Image.new('L', (W * S, H * S), 0); d = ImageDraw.Draw(im); bb = d.textbbox((0, 0), t, font=f)
    tw, th = bb[2] - bb[0], bb[3] - bb[1]
    d.text(((W * S - tw) / 2 - bb[0], (H * S - th) / 2 - bb[1] - S), t, font=f, fill=255)
    if not glow: return im.resize((W, H), Image.LANCZOS)
    return im.filter(ImageFilter.GaussianBlur(1.6 * S)).resize((W, H), Image.LANCZOS).point(lambda v: min(255, int(v * 2.4)))


# name, px, width, height, picture
ICONS = [
    ('np', 16, 16, 16, np_icon(16)), ('np', 20, 20, 20, np_icon(20)),
    ('battery', 22, 22, 22, battery(22)), ('battery', 20, 20, 20, battery(20)), ('battery', 19, 19, 19, battery(19)),
    ('prev', 29, 29, 29, skip(29, False)), ('next', 29, 29, 29, skip(29, True)), ('next', 14, 14, 14, skip(14, True)),
    ('pause', 40, 40, 40, pause(40)), ('play', 40, 40, 40, play(40)), ('play', 23, 23, 23, play(23)),
    ('pause', 14, 14, 14, pause(14)), ('play', 14, 14, 14, play(14)), ('chev', 12, 12, 12, chev(12)), ('chev', 16, 16, 16, chev(16)),
    ('shuffle', 22, 22, 22, shuffle(22)), ('dots', 16, 16, 16, dots(16)), ('dots', 19, 19, 19, dots(19)),
    ('qnext', 22, 22, 22, listicon(22, 'play')), ('qend', 22, 22, 22, listicon(22, 'plus')),
    ('trash', 22, 22, 22, trash(22)), ('grip', 27, 27, 27, grip(27)), ('repeat', 16, 16, 16, repeat(16)),
    ('usbgon', 108, 108, 108, from_mask('usb_on_mask.png', 108)), ('usbgoff', 108, 108, 108, from_mask('usb_off_mask.png', 108)),
    ('prev', 43, 43, 43, skip(43, False)), ('next', 43, 43, 43, skip(43, True)),
    ('pause', 50, 50, 50, pause(50)), ('play', 50, 50, 50, play(50)),
    ('home', 24, 24, 20, home(24, 20, False)), ('homef', 24, 24, 20, home(24, 20, True)),
    ('npb', 24, 24, 24, npb_icon(24)), ('lkh', 164, 164, 30, hint(False)), ('lkhs', 164, 164, 30, hint(True)),
]


def emit():
    out = []
    for n, px, w, h, im in ICONS:
        assert im.size == (w, h), (n, px, im.size)
        nm = f'u2ic_{n}_{px}'
        out.append(f'static const uint8_t {nm}_map[] = {{{",".join(str(v) for v in im.tobytes())}}};')
        out.append(f'const lv_image_dsc_t {nm} = {{ .header = {{ .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = {w}, .h = {h}, .stride = {w} }}, .data_size = {w * h}, .data = {nm}_map }};')
    return out


def main():
    src = open(OUT_C).read().split('\n')
    keep = [l for l in src if not (l.startswith('static const uint8_t u2ic_') or l.startswith('const lv_image_dsc_t u2ic_'))]
    at = next(i for i, l in enumerate(keep) if l.startswith('#include "ui2_icons.h"')) + 1
    head = ['/* SPDX-License-Identifier: GPL-3.0-or-later */', '/* Copyright (C) 2026 the project HOME authors */',
            '/* The icon pictures below are generated by tools/theme/gen_icons.py from plain geometry; the two lock hints are Inter text (SIL OFL 1.1, licenses/OFL-1.1-Inter.txt). Do not edit by hand. */']
    if keep[0].startswith('/* SPDX'): keep = [l for l in keep if not l.startswith('/* SPDX') and not l.startswith('/* Copyright') and not l.startswith('/* The icon pictures')]; at -= 0
    at = next(i for i, l in enumerate(keep) if l.startswith('#include "ui2_icons.h"')) + 1
    new = head + keep[:at] + emit() + keep[at:]
    open(OUT_C, 'w').write('\n'.join(new))
    print(len(ICONS), 'icons written to', os.path.normpath(OUT_C))
    if '--sheet' in sys.argv:
        p = sys.argv[sys.argv.index('--sheet') + 1]; cols = 8
        sh = Image.new('RGB', (cols * 150, ((len(ICONS) + cols - 1) // cols) * 150), (60, 60, 70)); dd = ImageDraw.Draw(sh)
        for i, (n, px, w, h, im) in enumerate(ICONS):
            if w > 130: im = im.resize((140, max(1, int(h * 140 / w))), Image.LANCZOS); sc = 1
            else: sc = min(4, 130 // max(w, h))
            im2 = im.resize((im.width * sc, im.height * sc), Image.NEAREST)
            sh.paste((255, 255, 255), ((i % cols) * 150 + 5, (i // cols) * 150 + 5), im2); dd.text(((i % cols) * 150 + 5, (i // cols) * 150 + 135), f'{n}_{px}', fill=(255, 200, 0))
        sh.save(p)


if __name__ == '__main__':
    main()
