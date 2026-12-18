import sys, os, marshal, struct, hashlib
from PyInstaller.archive.readers import ZlibArchiveReader, CArchiveReader
from PyInstaller.archive.writers import ZlibArchiveWriter, CArchiveWriter
from PyInstaller.building.utils import get_code_object
SRC, NEWMODS, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
r = CArchiveReader(SRC)
start = r._start_offset
raw = open(SRC, 'rb').read()
open('old.pyz', 'wb').write(r.extract('PYZ.pyz'))
z = ZlibArchiveReader('old.pyz')
repl = {}
for f in sorted(os.listdir(NEWMODS)):
    if f.endswith('.py'):
        mod = 'diskos_installer.' + f[:-3]
        assert mod in z.toc, mod
        src = open(os.path.join(NEWMODS, f), encoding='utf-8').read()
        repl[mod] = compile(src, 'diskos_installer/' + f, 'exec', dont_inherit=True, optimize=0)
entries, code_dict = [], {}
for name, (tc, off, ln) in z.toc.items():
    if name in repl:
        code_dict[name] = repl[name]; entries.append((name, name.replace('.', '/') + '.py', 'PYMODULE')); continue
    code = z.extract(name)
    ispkg = (tc == 1)
    if code is None:
        entries.append((name, '-', 'PYMODULE')); continue
    code_dict[name] = code
    entries.append((name, name.replace('.', '/') + ('/__init__.py' if ispkg else '.py'), 'PYMODULE'))
ZlibArchiveWriter('new.pyz', entries, code_dict)
newpyz = open('new.pyz', 'rb').read()
# reassemble the CArchive with the same entries/order, only PYZ replaced
toc = []; data = bytearray()
for name, (off, dlen, ulen, flag, typ) in r.toc.items():
    blob = newpyz if name == 'PYZ.pyz' else raw[start + off: start + off + dlen]
    if name == 'PYZ.pyz': dlen = ulen = len(blob)
    toc.append((len(data), dlen, ulen, flag, typ, name)); data += blob
toc_offset = len(data)
tocb = CArchiveWriter._serialize_toc(toc)
cookie_len = CArchiveWriter._COOKIE_LENGTH
archive_length = toc_offset + len(tocb) + cookie_len
oldcookie = raw[-cookie_len:]
magic, _al, _to, _tl, pyvers, pylib = struct.unpack(CArchiveWriter._COOKIE_FORMAT, oldcookie)
cookie = struct.pack(CArchiveWriter._COOKIE_FORMAT, magic, archive_length, toc_offset, len(tocb), pyvers, pylib)
open(OUT, 'wb').write(raw[:start] + bytes(data) + tocb + cookie)
print('ok', len(raw), '->', os.path.getsize(OUT), 'replaced', sorted(repl))
