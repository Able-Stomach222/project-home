#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""make_release.py - turn a built ui2 mq_ui into the files you publish.

  python make_release.py --mq-ui PATH --version 0.1.0 --keys DIR --base BASE [--out DIR]

  --mq-ui    the built MIPS mq_ui binary
  --version  label, letters/digits/. - _ (max 32)
  --keys     your keys folder from diskos-keys.sh (needs leaf.key, leafpub.pem, keyauthz,
             keyauthz.sig, diskos-root.pub.pem).  The private keys stay on your PC; only
             public files and signatures are copied into the outputs.
  --base     an upstream diskOS installer package (the .zip / .tar.gz from its release page,
             or an unpacked folder). Its payload/mq_ui and payload/diskos-root.pub.pem are
             replaced; nothing else in it is touched.  Repeat --base for each platform.

Outputs in --out (default ./release-<version>):
  ui2-update-<version>.zip      contains diskos-update/  (signed update bundle; NOT installed by Settings > Update from SD Card)
  diskos-ota-*  (six files)     what the Disc's in-app update downloads: upload ALL SIX to the GitHub release tagged v<version>.
                                Only made when <version> is strict N.N.N (the Disc accepts tag vN.N.N and a signed version N.N.N that match)
  ui2-install-<name>.zip/.tgz   one per --base: that installer with ui2 as its payload
  SHA256SUMS, MD5SUMS           for everything above plus the bare mq_ui
  INSTALL.txt                   plain steps for users
"""
import argparse, hashlib, os, re, shutil, subprocess, sys, tarfile, tempfile, zipfile

def digest(p, algo):
    h = hashlib.new(algo)
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''): h.update(b)
    return h.hexdigest()

OTA_ASSETS = (('keyauthz', 'diskos-ota-keyauthz'), ('keyauthz.sig', 'diskos-ota-keyauthz.sig'), ('leafpub.pem', 'diskos-ota-leafpub.pem'),
              ('update.manifest', 'diskos-ota-update.manifest'), ('update.manifest.sig', 'diskos-ota-update.manifest.sig'), ('mq_ui', 'diskos-ota-mq_ui'))   # = OTA_FILES in ui/ota.c
STRICT_VER = re.compile(r'\d{1,5}\.\d{1,5}\.\d{1,5}')   # = ota_ver_parse in ui/ota.c: the signed version, and the release tag with a leading v

def is_mips(p):
    with open(p, 'rb') as f: d = f.read(20)
    return d[:4] == b'\x7fELF' and d[18:20] == b'\x08\x00'

def sign(mq, ver, keys, out):
    for n in ('leaf.key', 'leafpub.pem', 'keyauthz', 'keyauthz.sig'):
        if not os.path.isfile(os.path.join(keys, n)): sys.exit(f'missing {keys}/{n} - run diskos-keys.sh first')
    ep = os.path.join(keys, 'last-epoch')
    last = 0
    try: last = int(open(ep).read().strip())
    except Exception: pass
    import time
    epoch = max(int((time.time() - 1767225600) // 60), last + 1)
    size = os.path.getsize(mq); sha = digest(mq, 'sha256')
    shutil.rmtree(out, ignore_errors=True); os.makedirs(out)
    shutil.copy(mq, os.path.join(out, 'mq_ui'))
    for n in ('leafpub.pem', 'keyauthz', 'keyauthz.sig'): shutil.copy(os.path.join(keys, n), out)
    man = os.path.join(out, 'update.manifest')
    open(man, 'w', newline='\n').write(
        f'diskos-update-v1\ncomponent=mq_ui\nepoch={epoch}\nversion={ver}\nsize={size}\nsha256={sha}\nchannel=sd\n')
    sig = man + '.sig'
    subprocess.check_call(['openssl', 'dgst', '-sha256', '-sign', os.path.join(keys, 'leaf.key'), '-out', sig, man])
    subprocess.check_call(['openssl', 'dgst', '-sha256', '-verify', os.path.join(keys, 'leafpub.pem'),
                           '-signature', sig, man], stdout=subprocess.DEVNULL)
    open(ep, 'w').write(str(epoch))
    return epoch

def swap_payload(root, mq, pub):
    cands = []
    for dp, dn, fn in os.walk(root):
        if os.path.basename(dp) == 'payload' and 'mq_ui' in fn: cands.append(dp)
    if len(cands) != 1: sys.exit(f'expected exactly one payload/ with mq_ui in base, found {len(cands)}')
    pl = cands[0]
    shutil.copy(mq, os.path.join(pl, 'mq_ui')); os.chmod(os.path.join(pl, 'mq_ui'), 0o755)
    shutil.copy(pub, os.path.join(pl, 'diskos-root.pub.pem'))
    return pl

def unpack(base, tmp):
    if os.path.isdir(base): d = os.path.join(tmp, 'pkg'); shutil.copytree(base, d, symlinks=True); return d, None
    d = os.path.join(tmp, 'pkg'); os.makedirs(d)
    if zipfile.is_zipfile(base):
        with zipfile.ZipFile(base) as z: z.extractall(d)
        return d, 'zip'
    with tarfile.open(base) as t: t.extractall(d, filter='data') if sys.version_info >= (3, 12) else t.extractall(d)
    return d, 'tgz'

def repack(d, kind, dest):
    if kind == 'tgz':
        with tarfile.open(dest, 'w:gz') as t:
            for n in sorted(os.listdir(d)): t.add(os.path.join(d, n), arcname=n)
    else:
        with zipfile.ZipFile(dest, 'w', zipfile.ZIP_DEFLATED) as z:
            for dp, dn, fn in os.walk(d):
                for f in sorted(fn):
                    p = os.path.join(dp, f); zi = zipfile.ZipInfo.from_file(p, os.path.relpath(p, d))
                    zi.compress_type = zipfile.ZIP_DEFLATED
                    z.writestr(zi, open(p, 'rb').read())

def main():
    a = argparse.ArgumentParser()
    a.add_argument('--mq-ui', required=True); a.add_argument('--version', required=True)
    a.add_argument('--keys', required=True); a.add_argument('--base', action='append', default=[])
    a.add_argument('--out')
    o = a.parse_args()
    if not re.fullmatch(r'[A-Za-z0-9._-]{1,32}', o.version): sys.exit('version: letters, digits, . - _ (max 32)')
    if not is_mips(o.mq_ui): sys.exit(f'{o.mq_ui} is not a MIPS mq_ui binary')
    pub = os.path.join(o.keys, 'diskos-root.pub.pem')
    if not os.path.isfile(pub): sys.exit(f'missing {pub}')
    out = o.out or f'release-{o.version}'; os.makedirs(out, exist_ok=True)
    made = []
    with tempfile.TemporaryDirectory() as tmp:
        upd = os.path.join(tmp, 'diskos-update')
        epoch = sign(o.mq_ui, o.version, o.keys, upd)
        z = os.path.join(out, f'ui2-update-{o.version}.zip')
        with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED) as zf:
            for n in sorted(os.listdir(upd)): zf.write(os.path.join(upd, n), f'diskos-update/{n}')
        made.append(z)
        if STRICT_VER.fullmatch(o.version):
            for src, dst in OTA_ASSETS:
                d = os.path.join(out, dst); shutil.copy(os.path.join(upd, src), d); made.append(d)
        else:
            print(f'NOTE: version {o.version} is not N.N.N, so the six diskos-ota-* files were NOT made: the Disc only updates in-app to a release tagged vN.N.N')
        for i, b in enumerate(o.base):
            t = os.path.join(tmp, f'b{i}'); os.makedirs(t)
            d, kind = unpack(b, t)
            swap_payload(d, o.mq_ui, pub)
            nm = re.sub(r'\.(zip|tar\.gz|tgz)$', '', os.path.basename(b.rstrip('/\\')))
            dest = os.path.join(out, f'ui2-install-{nm}.' + ('tgz' if kind == 'tgz' else 'zip'))
            repack(d, kind or 'zip', dest); made.append(dest)
    mq = os.path.join(out, 'mq_ui'); shutil.copy(o.mq_ui, mq); made.append(mq)
    open(os.path.join(out, 'INSTALL.txt'), 'w').write(INSTALL)
    for algo, name in (('sha256', 'SHA256SUMS'), ('md5', 'MD5SUMS')):
        with open(os.path.join(out, name), 'w', newline='\n') as f:
            for p in made: f.write(f'{digest(p, algo)}  {os.path.basename(p)}\n')
    print(f'epoch {epoch}, mq_ui md5 {digest(o.mq_ui, "md5")[:8]}')
    if any(os.path.basename(p).startswith('diskos-ota-') for p in made): print(f'Upload the six diskos-ota-* files to the GitHub release tagged v{o.version} (not a pre-release: the Disc asks for "latest").')
    for p in made: print(f'  {os.path.basename(p)}  {os.path.getsize(p):,} bytes')

INSTALL = """ui2 - install

FIRST TIME (one flash, ~20 min)
1. Start from FiiO stock firmware V2.57 and download FiiO's V2.57 firmware ZIP.
2. Unzip ui2-install-<your system>, run the installer inside (Windows: the .exe,
   macOS: the app, Linux: ./install.sh once, then ./diskos-installer).
3. Pick the firmware ZIP, variant "public". Switch the Disc off, hold Volume Down, plug in USB.
4. Leave "Allow updates over Wi-Fi" ticked.

UPDATES
- In-app: the Disc checks the project's latest GitHub release and downloads the six diskos-ota-* files. Check that
  Settings > Device > Updates > Allow diskOS Updates is ON (testers: if you never see an update, look here first).
  Not yet tested end to end.
- ui2-update-<version>.zip is a signed bundle (diskos-update/). Settings > Update from SD Card does NOT
  install it (that entry only handles stock FiiO firmware). Staging it needs Debug Mode (SSH); see
  INSTALL_AND_ROLLBACK.txt. Until that is written up for users, use the installer to update.
- A staged update runs on trial for 2 boots. When it has run a while the Disc asks "Keep diskOS <version>?":
  tap Keep. If it fails or you go back, the Disc returns to the last good build by itself.

CHECK DOWNLOADS: compare against SHA256SUMS (Windows: certutil -hashfile FILE SHA256).
"""
if __name__ == '__main__': main()
