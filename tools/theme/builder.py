#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""builder.py: the project HØME theme builder, a small local web app.  python builder.py   (then open http://localhost:8765)
 1  Template   download the template sheets (PNG, PSD, print PDFs) and paint on them
 2  Upload     your finished sheet (and the optional Screens sheet), name, author, colours
 3  Build      packs the theme with u2pack.py (the one packer), runs the player's own validator, lists what was filled and what stayed stock
 4  Preview    every filled slot with the fill key (magenta) shown in the colours you pick, then download the theme .zip
It runs only on your own computer (127.0.0.1) and writes into the folder next to this file named builder_work.
Needs: Python 3.9+, and  pip install pillow numpy scipy   (a C compiler is optional: without gcc the validator step is skipped; the player checks the theme again on install)."""
import os, sys, io, re, json, base64, shutil, subprocess, threading, traceback, zipfile, argparse, webbrowser
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from urllib.parse import urlparse, parse_qs
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import numpy as np
from PIL import Image, ImageDraw
from u2layout import registry
from u2read import read_theme
from u2pack import key_weight
REG = registry(); WORK = os.path.join(HERE, 'builder_work'); TPL = os.path.join(WORK, 'template'); LOCK = threading.Lock()
ROLES = ['bg', 'row', 'surf', 'line', 'text', 'mute', 'a1', 'a2']
DEFAULT_PAL = {'bg': '#15161b', 'row': '#202128', 'surf': '#2b2d36', 'line': '#3a3c48', 'text': '#f0f1f6', 'mute': '#9a9cae', 'a1': '#ff6fa8', 'a2': '#7a5cff'}

def ensure_template():
    if os.path.exists(os.path.join(TPL, 'ui2_template_guide.png')): return
    import u2tpl; os.makedirs(TPL, exist_ok=True); u2tpl.main(TPL)

def safe_id(s): return re.sub(r'[^A-Za-z0-9_-]+', '', s.replace(' ', '_'))[:32] or 'MyTheme'

def slots_json():
    return [{'id': e['id'], 'group': e['group'], 'label': e['label'], 'kind': e['kind'], 'w': e['w'], 'h': e['h'], 'role': e.get('role'), 'soon': e.get('status') == 'soon', 'where': e.get('where', '')} for e in REG['elements']]

def do_build(p):
    tid = safe_id(p.get('id') or p.get('name') or 'MyTheme'); d = os.path.join(WORK, 'jobs', tid); shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    def save(key, name):
        v = p.get(key)
        if not v: return None
        b = base64.b64decode(v.split(',', 1)[-1]); fp = os.path.join(d, name); open(fp, 'wb').write(b); return fp
    sheet = save('sheet', 'sheet.png')
    if not sheet: return {'ok': False, 'error': 'Upload your finished parts sheet first.'}
    screens = save('screens', 'screens.png')
    cmd = [sys.executable, os.path.join(HERE, 'u2pack.py'), sheet, '--id', tid, '--name', p.get('name') or tid, '--author', p.get('author') or '', '--out', d]
    if p.get('mode') in ('fixed', 'adaptive'): cmd += ['--mode', p['mode']]
    if screens: cmd += ['--screens', screens]
    if p.get('paper'): cmd += ['--paper']
    r = subprocess.run(cmd, capture_output=True, text=True, cwd=HERE); out = (r.stdout or '') + (r.stderr or '')
    filled, empty = [], []
    for ln in out.split('\n'):
        m = re.match(r'\s+([+-])\s+(\S+)\s+(.*)', ln)
        if m: (filled if m.group(1) == '+' else empty).append(m.group(2))
    ok = r.returncode == 0 and os.path.exists(os.path.join(d, tid + '.zip'))
    size = os.path.getsize(os.path.join(d, tid + '.zip')) if ok else 0
    tot = sum(os.path.getsize(os.path.join(rt, f)) for rt, _, fs in os.walk(os.path.join(d, tid)) for f in fs) if ok else 0
    return {'ok': ok, 'id': tid, 'log': out.strip(), 'filled': filled, 'empty': empty, 'zip_bytes': size, 'total_bytes': tot, 'total_cap': REG['limits']['total_bytes'], 'error': None if ok else (out.strip().split('\n')[-1] if out.strip() else 'build failed')}

def preview_png(tid, pal):
    folder = os.path.join(WORK, 'jobs', tid, tid)
    if not os.path.isdir(folder): return None
    pics = read_theme(folder); byid = {e['id']: e for e in REG['elements']}; P = {k: tuple(int(pal[k][i:i + 2], 16) for i in (1, 3, 5)) for k in ROLES}
    tiles = []; Z = 2
    for e in REG['elements']:
        im = pics.get(e['id'])
        if im is None: continue
        a = np.asarray(im.convert('RGBA')).astype(float); role = e.get('role') or ('text' if e['kind'] != 'bg' else 'a2')
        if role == 'ovl': col = np.array(P['text'], float)
        elif role == 'charge': col = np.array(P['a1'], float)
        else: col = np.array(P[role], float)
        wk, L = key_weight(a[..., :3]); wk = np.clip(wk, 0, 1)[..., None]
        if e['kind'] == 'bg' and a[..., :3].min() > 250: wk = np.ones_like(wk)   # an A8 glow mask reads as white: it is painted in the glow colour
        rgb = a[..., :3] * (1 - wk) + col * (L[..., None] if L.ndim == 2 else L) * wk
        tiles.append((e, Image.fromarray(np.dstack([rgb, a[..., 3]]).clip(0, 255).astype(np.uint8), 'RGBA')))
    from u2tpl import font
    f = font(15); W = 1500; pad = 14; x = y = pad; rh = 0; pos = []
    sized = [(e, im.resize((min(im.width * Z, 520), int(im.height * min(im.width * Z, 520) / im.width))) if im.width * Z > 520 else im.resize((im.width * Z, im.height * Z), Image.NEAREST)) for e, im in tiles]
    for e, im in sized:
        w, h = max(im.width, 90), im.height + 24
        if x + w + pad > W: x = pad; y += rh + pad; rh = 0
        pos.append((x, y)); x += w + pad; rh = max(rh, h)
    H = y + rh + pad; sheet = Image.new('RGBA', (W, max(H, 120)), P['bg'] + (255,)); d = ImageDraw.Draw(sheet)
    for (e, im), (px, py) in zip(sized, pos):
        d.rectangle([px - 4, py - 4, px + max(im.width, 90) + 3, py + im.height + 22], fill=P['row'] + (255,)); sheet.alpha_composite(im, (px, py)); d.text((px, py + im.height + 4), e['id'], fill=P['mute'] + (255,), font=f)
    if not sized: d.text((pad, pad), 'nothing filled yet', fill=P['text'] + (255,), font=f)
    b = io.BytesIO(); sheet.convert('RGB').save(b, 'PNG'); return b.getvalue()

class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def send(self, code, body, ctype='application/json', extra=None):
        if isinstance(body, (dict, list)): body = json.dumps(body).encode()
        elif isinstance(body, str): body = body.encode()
        self.send_response(code); self.send_header('Content-Type', ctype); self.send_header('Content-Length', str(len(body)))
        for k, v in (extra or {}).items(): self.send_header(k, v)
        self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        u = urlparse(self.path); q = {k: v[0] for k, v in parse_qs(u.query).items()}
        try:
            if u.path == '/': return self.send(200, open(os.path.join(HERE, 'builder_page.html'), encoding='utf-8').read(), 'text/html; charset=utf-8')
            if u.path == '/api/slots': return self.send(200, {'slots': slots_json(), 'limits': REG['limits'], 'format': REG['format_version'], 'pal': DEFAULT_PAL})
            if u.path == '/api/template':
                ensure_template(); names = {'parts-guide': 'ui2_template_guide.png', 'parts-marks': 'ui2_template_marks.png', 'parts-psd': 'ui2_template.psd', 'parts-a4': 'ui2_template_print_A4.pdf', 'parts-letter': 'ui2_template_print_Letter.pdf',
                         'screens-guide': 'ui2_screens_guide.png', 'screens-marks': 'ui2_screens_marks.png', 'screens-a4': 'ui2_screens_print_A4.pdf', 'screens-letter': 'ui2_screens_print_Letter.pdf', 'list': 'ELEMENTS.md'}
                n = names.get(q.get('f')); 
                if not n: return self.send(404, {'error': 'unknown file'})
                ct = 'image/png' if n.endswith('png') else 'application/pdf' if n.endswith('pdf') else 'text/markdown' if n.endswith('md') else 'application/octet-stream'
                return self.send(200, open(os.path.join(TPL, n), 'rb').read(), ct, {'Content-Disposition': 'attachment; filename="%s"' % n})
            if u.path == '/api/preview.png':
                pal = dict(DEFAULT_PAL); pal.update({k: '#' + q[k] for k in ROLES if re.fullmatch(r'[0-9a-fA-F]{6}', q.get(k, ''))})
                with LOCK: b = preview_png(safe_id(q.get('id', '')), pal)
                return self.send(200 if b else 404, b or b'', 'image/png')
            if u.path == '/api/zip':
                tid = safe_id(q.get('id', '')); fp = os.path.join(WORK, 'jobs', tid, tid + '.zip')
                if not os.path.exists(fp): return self.send(404, {'error': 'build it first'})
                return self.send(200, open(fp, 'rb').read(), 'application/zip', {'Content-Disposition': 'attachment; filename="%s.zip"' % tid})
            self.send(404, {'error': 'not found'})
        except Exception: self.send(500, {'error': traceback.format_exc()})
    def do_POST(self):
        try:
            n = int(self.headers.get('Content-Length', 0)); p = json.loads(self.rfile.read(n) or b'{}')
            if urlparse(self.path).path == '/api/build':
                with LOCK: return self.send(200, do_build(p))
            self.send(404, {'error': 'not found'})
        except Exception: self.send(500, {'ok': False, 'error': traceback.format_exc()})

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('--port', type=int, default=8765); ap.add_argument('--no-browser', action='store_true'); a = ap.parse_args()
    os.makedirs(WORK, exist_ok=True); ensure_template(); srv = ThreadingHTTPServer(('127.0.0.1', a.port), H); url = 'http://localhost:%d' % a.port
    print('project HØME theme builder running at', url, ' (Ctrl+C to stop)')
    if not a.no_browser: threading.Timer(.6, lambda: webbrowser.open(url)).start()
    try: srv.serve_forever()
    except KeyboardInterrupt: print('stopped')
if __name__ == '__main__': main()
