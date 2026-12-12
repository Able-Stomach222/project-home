#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""u2paper.py: a photo or scan of a PRINTED, hand-drawn template -> the same RGBA sheet u2pack.py reads from a PSD/PNG.
 1. finds the four black registration squares and straightens the page (perspective), so a phone photo at an angle is fine
 2. evens out the lighting and white-balances on the paper
 3. turns paper into transparency: the template's guides are printed in a pale blue that counts as paper, anything darker or more colourful is ink
 4. closes outlines: a drawn outline's blank inside becomes solid (white), so you can draw a button as a ring
Masks: fill the shape in solid (any dark colour); the filled area is what shows. Backgrounds and the preview keep the paper's colours as they are."""
import numpy as np
from PIL import Image, ImageOps
from scipy import ndimage
from u2layout import layout

def _coeffs(dst, src):
    A = []; B = []
    for (x, y), (u, v) in zip(dst, src):
        A.append([x, y, 1, 0, 0, 0, -u * x, -u * y]); B.append(u)
        A.append([0, 0, 0, x, y, 1, -v * x, -v * y]); B.append(v)
    return np.linalg.solve(np.array(A, float), np.array(B, float))

def find_corners(img):
    """-> 4 (x, y) centres of the registration squares in the photo, TL TR BL BR."""
    g = np.asarray(ImageOps.grayscale(img)).astype(float); H, W = g.shape
    bg = ndimage.gaussian_filter(ndimage.maximum_filter(g, size=max(9, W // 60)), W / 40.0); n = g / np.maximum(bg, 1)
    lab, k = ndimage.label(n < 0.38); cands = []
    for i, sl in enumerate(ndimage.find_objects(lab), 1):
        bh, bw = sl[0].stop - sl[0].start, sl[1].stop - sl[1].start; side = min(W, H)
        if not (side / 160 <= bw <= side / 8 and .7 <= bw / bh <= 1.4): continue
        m = lab[sl] == i
        if m.sum() < .8 * bw * bh: continue   # a solid square, not a drawing
        ys, xs = np.nonzero(m); cands.append((xs.mean() + sl[1].start, ys.mean() + sl[0].start, bw * bh))
    if len(cands) < 4: return None, 'found %d of the 4 black corner squares. Photograph the whole page, flat, with the four squares in view and no shadows over them.' % len(cands)
    out = []
    for cx, cy in ((0, 0), (W, 0), (0, H), (W, H)):
        out.append(min(cands, key=lambda c: (c[0] - cx) ** 2 + (c[1] - cy) ** 2)[:2])
    if len(set(out)) < 4: return None, 'the four corner squares were not told apart; photograph the whole page'
    return out, None

def rectify(path, L):
    img = ImageOps.exif_transpose(Image.open(path)).convert('RGB')
    if max(img.size) > 4200: img.thumbnail((4200, 4200), Image.LANCZOS)
    cs, err = find_corners(img)
    if err: raise SystemExit('PHOTO REFUSED: ' + err)
    (a, b, c, d) = cs; wtop = np.hypot(b[0] - a[0], b[1] - a[1]); wbot = np.hypot(d[0] - c[0], d[1] - c[1]); hl = np.hypot(c[0] - a[0], c[1] - a[1]); hr = np.hypot(d[0] - b[0], d[1] - b[1])
    want = (L['marks'][3][1] - L['marks'][0][1]) / (L['marks'][1][0] - L['marks'][0][0]); got = ((hl + hr) / 2) / ((wtop + wbot) / 2)
    if abs(got / want - 1) > .2: raise SystemExit('PHOTO REFUSED: the page looks %.0f%% the wrong shape (the corner squares were misread, or the page is bent or cropped). Print at 100%% and photograph all four corners.' % (abs(got / want - 1) * 100))
    co = _coeffs([tuple(m) for m in L['marks']], cs)
    return img.transform((L['W'], L['H']), Image.PERSPECTIVE, tuple(co), Image.BICUBIC)

def flatten(img):
    """Lighting: fit a smooth surface (2nd order in x and y, per channel) to the paper's brightness and divide it out, so paper is white everywhere.
    Only blocks that look like paper are used (a big dark drawing would otherwise be mistaken for a shadow): blocks darker than the fit are dropped and it is refitted."""
    a = np.asarray(img).astype(float); H, W = a.shape[:2]; B = 100; ys, xs = np.mgrid[0:H // B, 0:W // B]
    cx = (xs.ravel() + .5) * B / W - .5; cy = (ys.ravel() + .5) * B / H - .5
    def basis(x, y): return np.stack([np.ones_like(x), x, y, x * y, x * x, y * y], -1)
    gx, gy = np.meshgrid((np.arange(W) + .5) / W - .5, (np.arange(H) + .5) / H - .5); full = basis(gx, gy); out = np.empty_like(a)
    for ch in range(3):
        blk = np.array([[np.percentile(a[j * B:(j + 1) * B, i * B:(i + 1) * B, ch], 92) for i in range(W // B)] for j in range(H // B)]).ravel()
        use = np.ones(len(blk), bool); M = basis(cx, cy)
        for _ in range(4):
            c, *_ = np.linalg.lstsq(M[use], blk[use], rcond=None); fit = M @ c; use = blk > .92 * fit
            if use.sum() < 12: break
        out[..., ch] = np.clip(a[..., ch] / np.maximum(full @ c, 40) * 255, 0, 255)
    # levels: a phone shows printer black as dark grey. Stretch so the darkest ink is black and the paper stays white.
    lum = out.mean(axis=2); bp = min(float(np.percentile(lum, .4)), 120.0); out = np.clip((out - bp) / (255 - bp) * 255, 0, 255)
    return out

def paper_sheet(path, L, fill=True):
    """-> RGBA image the size of the template sheet, as if exported with the paper hidden"""
    rect = flatten(rectify(path, L)); H, W = rect.shape[:2]
    d = np.sqrt(((255 - rect) ** 2).mean(axis=2)) / 255.0                       # how far from white paper (used to tell art from blank)
    lum = rect @ np.array([.299, .587, .114]); dark = 1 - lum / 255.0           # soft ink amount: black ink 1, pencil in between, paper 0
    alpha = np.clip((dark - .28) / .30, 0, 1)                                   # the pale guide blue (dark ~ .22) is below the knee, so it never becomes ink
    lab, n = ndimage.label(alpha > .25)                                         # dust and scanner speckle: drop specks under ~40 px at sheet scale
    if n:
        area = ndimage.sum(np.ones_like(lab), lab, range(1, n + 1)); keep = np.concatenate([[0], area >= 40]).astype(bool); alpha = np.where(keep[lab], alpha, 0)
    alpha = ndimage.gaussian_filter(alpha, .5)
    a3 = np.maximum(alpha, 1e-3)[..., None]; um = np.clip((rect - 255 * (1 - a3)) / a3, 0, 255); w = np.clip((a3 - .25) / .5, 0, 1); rect = um * w + np.minimum(rect, 70) * (1 - w)   # un-mix the paper: no white fringe on the edges
    out = np.dstack([rect, np.zeros((H, W))]); out[..., 3] = alpha * 255
    for eid, (x, y, w, h) in L['cells'].items():
        sl = (slice(y, y + h), slice(x, x + w))
        if eid in ('bg', 'preview'):   # a picture: the paper's own colours, opaque, if anything was drawn at all
            out[sl][..., 3] = 255 if (d[sl] > .13).mean() > .05 else 0; continue
        if fill:   # a drawn outline: its enclosed blank becomes solid (magenta, the fill key)
            solid = ndimage.binary_fill_holes(alpha[sl] > .2); holes = solid & (alpha[sl] <= .2)   # thin pen lines are faint: any trace of ink closes an outline
            blank = holes & (out[sl][..., :3].min(axis=2) > 235)   # an untouched inside (still paper white) becomes the fill key; a coloured-in one keeps its colour
            out[sl][..., 3] = np.where(holes, 255, out[sl][..., 3]); out[sl][..., 0] = np.where(blank, 255, out[sl][..., 0]); out[sl][..., 1] = np.where(blank, 0, out[sl][..., 1]); out[sl][..., 2] = np.where(blank, 255, out[sl][..., 2])
    for rid, (x, y, w, h) in L['swatches'].items():   # a colour square: opaque where it is coloured at all
        sl = (slice(y + 20, y + h - 20), slice(x + 20, x + w - 20)); out[sl][..., 3] = 255 if (d[sl] > .06).mean() > .4 else 0
    # the registration squares themselves are not art
    return Image.fromarray(out.astype(np.uint8), 'RGBA')
