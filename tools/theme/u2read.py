# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""u2read.py: reads a built theme folder back into pictures (the inverse of u2pack): atlas pieces and single files, trimmed art placed in its box. Used by the builder's preview."""
import os, struct, numpy as np
from PIL import Image
from u2layout import registry, bleed_px

def read_u2im(b):
    """U2IM bytes -> (RGBA image, slice, b10, b11)"""
    assert b[:4] == b'U2IM', 'not a U2IM file'
    w, h, f, sl = struct.unpack('<HHBB', b[4:10]); b10, b11 = struct.unpack('<bb' if sl == 255 else '<BB', b[10:12]); d = b[12:]
    if f == 1:
        v = np.frombuffer(d, '<u4', w * h).reshape(h, w); a = np.dstack([(v >> 16) & 255, (v >> 8) & 255, v & 255, v >> 24]).astype(np.uint8)
    elif f == 0:
        v = np.frombuffer(d, '<u2', w * h).reshape(h, w).astype(np.uint32); r, g, bb = (v >> 11) & 31, (v >> 5) & 63, v & 31
        a = np.dstack([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (bb << 3) | (bb >> 2), np.full((h, w), 255)]).astype(np.uint8)
    else:
        m = np.frombuffer(d, np.uint8, w * h).reshape(h, w); a = np.dstack([np.full((h, w), 255), np.full((h, w), 255), np.full((h, w), 255), m]).astype(np.uint8)
    return Image.fromarray(a, 'RGBA'), sl, b10, b11

def read_theme(folder, reg=None):
    """-> {slot id: RGBA image sized for the slot's box plus its overdraw (art placed where it sits), or the raw picture for panels/backdrops}"""
    reg = reg or registry(); out = {}; atlas = None; lines = {}
    p = os.path.join(folder, 'atlas.u2i')
    if os.path.exists(p):
        atlas = read_u2im(open(p, 'rb').read())[0]
        for ln in open(os.path.join(folder, 'atlas.txt')).read().split('\n'):
            t = ln.split()
            if len(t) >= 6: lines[t[0]] = [t[0]] + [int(x) for x in t[1:]]
    S = reg['sheet']['scale']
    for e in reg['elements']:
        i, k = e['id'], e['kind']
        if k in ('mask', 'preview'): continue
        key = ('nine_' + i) if k == 'nine' else i
        img = None; trimmed = False; ox = oy = 0
        if key in lines:
            t = lines[key]; x, y, w, h, sl = t[1:6]; img = atlas.crop((x, y, x + w, y + h))
            if sl == 255 and len(t) >= 8: trimmed = True; ox, oy = t[6], t[7]
        else:
            fp = os.path.join(folder, e['file'])
            if os.path.exists(fp):
                img, sl, b10, b11 = read_u2im(open(fp, 'rb').read())
                if sl == 255: trimmed = True; ox, oy = b10 * 2, b11 * 2
        if img is None: continue
        if trimmed and e.get('bleed'):   # place the trimmed art where it sits against the box (offsets are in the overdraw-grown frame, whole px here)
            bx, by = bleed_px(e)
            full = Image.new('RGBA', (e['w'] + 2 * bx, e['h'] + 2 * by), (0, 0, 0, 0)); full.alpha_composite(img, (max(0, bx + ox), max(0, by + oy))); img = full
        out[i] = img
    return out
