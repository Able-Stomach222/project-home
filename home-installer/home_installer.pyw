# SPDX-License-Identifier: GPL-3.0-or-later
# project HOME installer (test build). Thin wrapper around diskos-installer-cli.exe (b0hemia's diskOS installer):
# flashes the project HOME mq_ui and bakes the project HOME public OTA root key.
import os, sys, math, time, threading, subprocess, hashlib, ctypes, ssl, shutil, webbrowser, zipfile
import urllib.request, urllib.parse, tkinter as tk
import tkinter.font as tkfont
from tkinter import filedialog, messagebox

# ---------- one place for look + text ----------
ORANGE, BLACK, WHITE, GREY, FIELD = "#f9762b", "#000000", "#ffffff", "#b7b7b7", "#efefef"
GREEN, RED = "#2bff5a", "#ff2b2b"
DIM = "#3a2012"
FONT_FILE = "Doto-Black.ttf"          # SIL OFL, shipped in assets/
FONT_FAMILY = "Doto Black"
TICKER = "EARLY BETA TEST BUILD //  "
SPLASH = ["get ready for your new disc", "dont remove", "keep it plugged in",
          "this takes a few minutes", "almost home"]
TYPE_MS, DELETE_MS, HOLD_MS, GAP_MS = 55, 28, 1400, 350
GUIDE = [
    "1.  Charge the Disc, then unplug it and power it off.",
    "2.  Hold Volume Down and plug it into your PC with a USB data cable (no hub).",
    "3.  Release Volume Down once the Disc's screen turns on while staying black.",
    "4.  Wait for the bar above to say CONNECTED!",
    "5.  Click FLASH.  Takes about 20 minutes.",
    "6.  Do not unplug the Disc or turn off your PC while it flashes.",
    "7.  When it says FLASH IS COMPLETE, unplug the Disc.",
    "8.  Power on with the power button.",
]
W, H = 1070, 1000       # design size: gap between guide and FLASH = guide height + one browse row
FLASH_SECONDS = 1200        # a flash has always finished at the 20 minute mark
HOLD_AT = 0.90              # the visualizer parks here until the flash really ends

APP = os.path.dirname(os.path.abspath(sys.executable if getattr(sys, "frozen", False) else __file__))
PAY = os.path.join(APP, "payload")
if not os.path.isdir(PAY) and os.path.isdir(os.path.join(APP, "..", "payload")): PAY = os.path.normpath(os.path.join(APP, "..", "payload"))   # run from the source repo: payload/ is at the repo root
ASSETS = os.path.join(APP, "assets")
UI, KEY = os.path.join(PAY, "mq_ui"), os.path.join(PAY, "diskos-root.pub.pem")
KEY_SHA256 = "cd4358c379547647377ca655f0e367f9222d36b5db9c2497b1c844a9db55cd8e"   # our official OTA root public key
CLI_GUESS = [os.path.join(APP, "diskos-installer-cli.exe"),
             os.path.join(APP, "..", "diskos-installer-windows-x86_64", "diskos-installer-cli.exe")]
FW_GUESS = os.path.join(os.environ.get("LOCALAPPDATA", ""), "diskos-installer", "firmware",
                        "SNOWSKY_DISC_update_v273_ota.zip")
NOWIN = 0x08000000
UI_SHA256 = "bf8a77c1ba90fbb66c761f0b7e31b1a3323a09512f41caa222d9a36915bb396f"   # the exact mq_ui this installer ships (update with every new build)
# Official FiiO packages, by content hash (file name does not matter). V2.73: FiiO has published no ZIP yet (OTA only), so the
# installer assembles FiiO's own OTA files into the ZIP layout the installer CLI reads; the result must match this hash exactly.
FW_KNOWN = {"5b0e14ce0c20502bda8016ca80dd35ac5c3557e5fdcad21b9a4361b60a77c537": "V2.73",
            "2bfad000609440bcbf492468e9e5f8f3d5e0bade797323431a15b5755688bfcf": "V2.57"}
FW_NAME = "SNOWSKY_DISC_update_v273_ota.zip"
FW_OTA = "https://discpick.fiio.net/v273/main_os/ota_v273/"
FW_HOST, FW_SIZE = "discpick.fiio.net", 86092616
# b0hemia's v1.2.2 CLI does not know V2.73. payload/diskos-installer-cli.exe is that same exe with our updated installer modules
# (V2.73 pins, boot hook, base gate) in its python archive (tools/patch_cli.py rebuilds it); it replaces the downloaded one after a hash check.
CLI_ORIG_SHA256 = "e0458b839b20b0b4ea142de147a60c3323684ed2450cc6b93db35964a20f93e0"
CLI_PATCHED_SHA256 = "6e060ef8ccfceb97257c413e2b47f98808fd613f5d061facbee46142c87cd2ce"
FW_SHA256 = next(iter(FW_KNOWN))
FW_PAGE = "https://forum.fiio.com/note/showNoteContent.do?id=202601311712087234434"      # FiiO's firmware page, for a manual download
# The diskOS installer CLI, from b0hemia's own GitHub release (MIT licence in that release). It is downloaded on request, never bundled here.
CLI_VER, CLI_NAME = "1.2.2", "diskos-installer-windows-x86_64.zip"
CLI_URL = "https://github.com/b0hemia/diskOS/releases/download/v1.2.2/" + CLI_NAME
CLI_HOSTS = ("github.com", "release-assets.githubusercontent.com", "objects.githubusercontent.com")
CLI_SIZE = 311661066
CLI_SHA256 = "6e74592d2676e8644fb7624e1bf2795f8fb5e9269a558b5a7ef79d41a10018cd"
CLI_DIR = os.path.join(os.environ.get("LOCALAPPDATA", ""), "diskos-installer", "cli")
CLI_EXE_REL = os.path.join("diskos-installer-windows-x86_64", "diskos-installer-cli.exe")
CLI_PAGE = "https://github.com/b0hemia/diskOS/releases/tag/v1.2.2"      # for a manual download
CREDIT = "Installer wraps diskos-installer-cli by b0hemia and installs diskOS with Project HOME UI."

HOME_DIR = os.path.expanduser("~")

def redact_text(t):
    """Strip the user's profile folder from anything shown on screen (testers send screenshots)."""
    import re
    for h in {HOME_DIR, HOME_DIR.replace("\\", "/")}:
        if h and h != "~": t = re.sub(re.escape(h), "~", t, flags=re.I)
    return t

def redact_path(p):
    """What a path box shows when you are not editing it: only the file name."""
    if not p: return ""
    pre = "~\\" if p.lower().startswith(HOME_DIR.lower()) else ""
    return pre + "...\\" + os.path.basename(p)

def find_cli():
    """Auto-search for the diskOS installer CLI."""
    home = os.path.expanduser("~")
    cands = list(CLI_GUESS) + [os.path.join(home, "Downloads", "diskos-installer-windows-x86_64", "diskos-installer-cli.exe"),
                                    os.path.join(CLI_DIR, CLI_EXE_REL)]
    return next((os.path.normpath(p) for p in cands if os.path.exists(p)), "")

def find_fw():
    """Auto-search for the stock firmware zip (known file first, then newest SNOWSKY zip)."""
    import glob
    home = os.path.expanduser("~")
    if os.path.exists(FW_GUESS): return os.path.normpath(FW_GUESS)
    pats = [os.path.join(os.path.dirname(FW_GUESS), "*.zip"), os.path.join(home, "Downloads", "SNOWSKY*.zip")]
    hits = [p for pat in pats for p in glob.glob(pat)]
    return os.path.normpath(max(hits, key=os.path.getmtime)) if hits else ""
try:    # own taskbar identity: without this Windows groups a .pyw under python.exe and shows the Python icon
    import ctypes; ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("ProjectHOME.Installer.1")
except Exception: pass
APP_TITLE = "Project HOME UI Overhaul - early beta test build"      # window title text
TITLE_BAR_COLOR, TITLE_TEXT_COLOR = "#000000", "#ffffff"          # Windows 11 title bar colours (ignored on Windows 10)

def load_font():
    """Register the bundled Doto font for this process only. Returns the family to use."""
    try:
        p = os.path.join(ASSETS, FONT_FILE)
        if os.path.exists(p) and ctypes.windll.gdi32.AddFontResourceExW(p, 0x10, 0):
            return FONT_FAMILY
    except Exception:
        pass
    return "Consolas"

def _h(ix, iy):
    n = (ix * 374761393 + iy * 668265263) & 0xffffffff
    n = ((n ^ (n >> 13)) * 1274126177) & 0xffffffff
    return ((n ^ (n >> 16)) & 0xffff) / 65535.0

def noise(x, y):
    """Smooth value noise in 0..1."""
    ix, iy = math.floor(x), math.floor(y); fx, fy = x - ix, y - iy
    sx, sy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    a, b = _h(ix, iy), _h(ix + 1, iy); c, d = _h(ix, iy + 1), _h(ix + 1, iy + 1)
    return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy

def fbm(x, y, t=0.0):
    return 0.6 * noise(x + t, y) + 0.3 * noise(x * 2.1 - t, y * 2.1 + 5) + 0.1 * noise(x * 4.3, y * 4.3 + t)

def sha256(p):
    h = hashlib.sha256()
    with open(p, "rb") as f: h.update(f.read())
    return h.hexdigest()

def key_ok():
    try: return sha256(KEY) == KEY_SHA256
    except Exception: return False

def ui_ok():
    try: return sha256(UI) == UI_SHA256
    except Exception: return False

class FwError(Exception): pass

class _Pin(urllib.request.HTTPRedirectHandler):
    """A redirect may only stay on the allowed hosts, over https."""
    def __init__(self, hosts): self.hosts = tuple(hosts)
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        u = urllib.parse.urlsplit(newurl)
        if u.scheme != "https" or u.hostname not in self.hosts or u.port not in (None, 443) or u.username or u.password:
            raise FwError("the download was sent somewhere unexpected, so it was stopped")
        return super().redirect_request(req, fp, code, msg, headers, newurl)

def download_file(url, dest, size, sha, hosts, progress, cancel, need):
    """Download url to dest. Only https from the pinned hosts. A stalled or dropped connection resumes from where it stopped
    (the .part file is kept between tries and between presses of Download); the size is checked while receiving and the SHA-256 at the end;
    the file appears under its real name only when it is exactly the expected one."""
    folder = os.path.dirname(dest); part = dest + ".part"
    try:
        os.makedirs(folder, exist_ok=True)
        have0 = os.path.getsize(part) if os.path.exists(part) else 0
        if have0 > size: os.remove(part); have0 = 0
        if shutil.disk_usage(folder).free < need - have0: raise FwError("not enough free disk space (about %d MB needed)" % (need >> 20))
        op = urllib.request.build_opener(_Pin(hosts), urllib.request.HTTPSHandler(context=ssl.create_default_context()))
        tries = 0
        while True:
            have = os.path.getsize(part) if os.path.exists(part) else 0
            if have == size: break
            hdr = {"User-Agent": "ProjectHOME-installer"}
            if have: hdr["Range"] = "bytes=%d-" % have
            try:
                with op.open(urllib.request.Request(url, headers=hdr), timeout=30) as r:
                    if have and getattr(r, "status", 200) != 206: have = 0           # the server ignored the range: start over
                    cl = r.headers.get("Content-Length")
                    if cl and int(cl) != size - have: raise FwError("the file is not the expected size")
                    got = have
                    with open(part, "ab" if have else "wb") as f:
                        while True:
                            if cancel.is_set(): raise FwError("cancelled")
                            b = r.read(1 << 18)
                            if not b: break
                            got += len(b)
                            if got > size: raise FwError("the download is larger than expected")
                            f.write(b); progress(got)
                        f.flush(); os.fsync(f.fileno())
                if got != size: raise OSError("the connection ended early (%d of %d bytes)" % (got, size))
            except FwError: raise
            except Exception as e:
                tries += 1
                if tries > 12: raise FwError("could not download (%s)" % (getattr(e, "reason", None) or e))
                time.sleep(2)               # then resume from the bytes already on disk
        h = hashlib.sha256()
        with open(part, "rb") as f:
            for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
        if h.hexdigest() != sha:
            try: os.remove(part)
            except OSError: pass
            raise FwError("the file failed verification, so it was not kept")
        os.replace(part, dest)
    except FwError: raise
    except Exception as e: raise FwError("could not download (%s)" % (getattr(e, "reason", None) or e))

def download_fw(dest, progress, cancel):
    """FiiO's V2.73 OTA files from FiiO's own host, stored in FiiO's ZIP layout (sorted, stored, fixed timestamps), then checked
    against the pinned size and SHA-256 of the whole ZIP. Nothing that does not match is kept."""
    import re
    ctx = ssl.create_default_context()
    def get(name, limit):
        u = urllib.parse.urlparse(FW_OTA + name)
        if u.scheme != "https" or u.hostname != FW_HOST: raise FwError("refused a download address")
        class NoRedirect(urllib.request.HTTPRedirectHandler):
            def redirect_request(self, *a, **k): return None
        op = urllib.request.build_opener(urllib.request.HTTPSHandler(context=ctx), NoRedirect())
        for attempt in range(4):
            if cancel.is_set(): raise FwError("cancelled")
            try:
                with op.open(urllib.request.Request(FW_OTA + name, headers={"User-Agent": "ProjectHOME-installer"}), timeout=30) as r:
                    b = r.read(limit + 1)
                if len(b) > limit: raise FwError("a file from FiiO is larger than expected")
                return b
            except FwError: raise
            except Exception as e:
                if attempt == 3: raise FwError("could not download (%s)" % (getattr(e, "reason", None) or e))
                time.sleep(2)
    manifest = get("manifest.sha256", 1 << 20)
    want = {}
    for line in manifest.decode("ascii", "replace").splitlines():
        m = re.fullmatch(r"SHA256\(ota/([A-Za-z0-9_.\-]+)\)= ([0-9a-f]{64})", line.strip())
        if m and m.group(1) != "manifest.sha256": want[m.group(1)] = m.group(2)
    if not want or len(want) > 500: raise FwError("FiiO's file list is not what was expected")
    names = sorted(set(want) | {"manifest.sha256", "manifest.sha256.sig", "ota_v273.ok"})
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    part = dest + ".part"; done = 0
    try:
        with zipfile.ZipFile(part, "w", zipfile.ZIP_STORED) as z:
            for n in names:
                if cancel.is_set(): raise FwError("cancelled")
                b = manifest if n == "manifest.sha256" else get(n, 8 << 20)
                if n in want and hashlib.sha256(b).hexdigest() != want[n]: raise FwError("%s does not match FiiO's file list" % n)
                zi = zipfile.ZipInfo("main_os/ota_v273/" + n, (2026, 12, 18, 0, 0, 0)); zi.compress_type = zipfile.ZIP_STORED; zi.external_attr = 0o644 << 16
                z.writestr(zi, b); done += len(b); progress(min(done, FW_SIZE))
        h = hashlib.sha256()
        with open(part, "rb") as f:
            for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
        if os.path.getsize(part) != FW_SIZE or h.hexdigest() != FW_SHA256: raise FwError("the assembled firmware failed verification, so it was not kept")
        os.replace(part, dest)
    except FwError:
        try: os.remove(part)
        except OSError: pass
        raise
    except Exception as e:
        try: os.remove(part)
        except OSError: pass
        raise FwError("could not download (%s)" % e)

def ensure_patched_cli(exe):
    """V2.73 needs the updated installer modules. Replaces b0hemia's unmodified v1.2.2 exe with the shipped, hash-checked one
    (the original is kept as .orig). Returns an error text, or "" when the exe is the updated one."""
    try:
        def sha(p):
            h = hashlib.sha256()
            with open(p, "rb") as f:
                for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
            return h.hexdigest()
        cur = sha(exe)
        if cur == CLI_PATCHED_SHA256: return ""
        src = os.path.join(PAY, "diskos-installer-cli.exe")
        if cur != CLI_ORIG_SHA256: return "this installer CLI is not the v1.2.2 one the V2.73 update was made for"
        if not os.path.exists(src) or sha(src) != CLI_PATCHED_SHA256: return "the bundled V2.73 installer update is missing or damaged"
        bak = exe + ".orig"
        if not os.path.exists(bak): shutil.copy2(exe, bak)
        tmp = exe + ".new"; shutil.copy2(src, tmp); os.replace(tmp, exe)
        return "" if sha(exe) == CLI_PATCHED_SHA256 else "could not update the installer CLI"
    except Exception as e: return "could not update the installer CLI (%s)" % e

def download_cli(progress, cancel, unpacking):
    """b0hemia's diskOS installer zip, checked against the pinned hash, then unpacked into LOCALAPPDATA. Returns the CLI path."""
    zp = os.path.join(CLI_DIR, CLI_NAME)
    download_file(CLI_URL, zp, CLI_SIZE, CLI_SHA256, CLI_HOSTS, progress, cancel, CLI_SIZE * 3)
    try:
        unpacking()
        base = os.path.realpath(CLI_DIR)
        with zipfile.ZipFile(zp) as z:
            infos = z.infolist()
            if shutil.disk_usage(CLI_DIR).free < sum(i.file_size for i in infos) * 11 // 10: raise FwError("not enough free disk space to unpack it")
            for i in infos:
                t = os.path.realpath(os.path.join(base, i.filename))
                if t != base and not t.startswith(base + os.sep): raise FwError("the zip holds an unsafe path, so it was not unpacked")
            z.extractall(CLI_DIR)
    except FwError: raise
    except Exception as e: raise FwError("could not unpack (%s)" % e)
    finally:
        try: os.remove(zp)
        except OSError: pass
    exe = os.path.join(CLI_DIR, CLI_EXE_REL)
    if not os.path.exists(exe): raise FwError("the unpacked folder has no diskos-installer-cli.exe")
    return exe

_fw_cache = {}
def fw_check(p):
    """Content check of a firmware zip: returns the official version string, or None if it is not a known official zip."""
    try:
        st = os.stat(p); k = (p, st.st_size, st.st_mtime)
        if k not in _fw_cache:
            h = hashlib.sha256()
            with open(p, "rb") as f:
                for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
            _fw_cache[k] = FW_KNOWN.get(h.hexdigest())
        return _fw_cache[k]
    except Exception: return None

def md5(p):
    h = hashlib.md5()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()

def disc_in_flash_mode():
    """True/False, or None if we can't tell. Disc in flash mode = USB\\VID_A108&PID_EAEF (taken from the installer's own source)."""
    try:
        r = subprocess.run(["powershell", "-NoProfile", "-Command",
            "if (Get-PnpDevice -PresentOnly -ErrorAction Stop | Where-Object { $_.InstanceId -like '*VID_A108&PID_EAEF*' }) {'yes'} else {'no'}"],
            capture_output=True, text=True, timeout=10, creationflags=NOWIN)
        out = r.stdout.strip()
        return True if out == "yes" else False if out == "no" else None
    except Exception:
        return None

PULSE_N = 14

class Typer:
    def __init__(self, root, lines, set_text):
        self.root, self.lines, self.set_text, self.job = root, lines, set_text, None
        self.i = self.n = 0; self.dir = 1
    def start(self):
        if self.job is None:
            self.i = self.n = 0; self.dir = 1; self.tick()
    def stop(self):
        if self.job is not None:
            self.root.after_cancel(self.job); self.job = None
        self.set_text("")
    def tick(self):
        line = self.lines[self.i % len(self.lines)]
        self.n += self.dir
        self.set_text(line[:self.n] + "_")
        if self.dir == 1 and self.n >= len(line): self.dir, d = -1, HOLD_MS
        elif self.dir == -1 and self.n <= 0: self.dir, d = 1, GAP_MS; self.i += 1
        else: d = TYPE_MS if self.dir == 1 else DELETE_MS
        self.job = self.root.after(d, self.tick)

class App(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title(APP_TITLE)
        try: self.iconphoto(True, tk.PhotoImage(file=os.path.join(ASSETS, "app_icon_big.png")))
        except Exception: pass
        self.after(50, self.style_titlebar); self.after(80, self.set_icons); self.after(600, self.set_icons)
        self.geometry("%dx%d" % (W, min(H, self.winfo_screenheight() - 90))); self.minsize(900, 700); self.configure(bg=WHITE)
        self.bind("<F11>", self.toggle_full); self.bind("<Escape>", lambda e: self.attributes("-fullscreen", False))
        fam = load_font()
        self.f_body, self.f_small, self.f_splash, self.f_status, self.f_btn = (
            tkfont.Font(family=fam, size=12, weight="normal") for _ in range(5))
        self.f_conn = tkfont.Font(family="Arial", size=16, weight="bold")        # connected-bar text, per concept
        self.f_conn_sub = tkfont.Font(family="Arial", size=10, weight="bold")
        self.c = tk.Canvas(self, width=W, height=H, bg=WHITE, highlightthickness=0, takefocus=1)
        self.c.place(x=0, y=0)
        self.c.bind("<Button-1>", lambda e: self.c.focus_set(), add="+")
        self.dl_cancel = threading.Event(); self.dl_active = False
        self.proc = None; self.flashing = False; self.state = "idle"; self.t0 = 0.0; self.p_last = 0.0; self.rc = None; self.force = False; self.present = None
        self.t = 0.0
        self.cli = tk.StringVar(value=find_cli())
        self.fw = tk.StringVar(value=find_fw())
        self.img = {}; self.fam = fam; self.sc = None
        self.build_widgets()
        self.vstate = {"build": None, "fw": None, "fwname": "", "h8": "........"}; self.seen_disc = None
        self.typer = Typer(self, SPLASH, self.set_splash)
        self.after(1500, self.auto_fw)
        self.tick_x = 0; self.layout()
        self.bind("<Configure>", self.on_cfg)
        self.say("Ready. Waiting for Disc in flash mode\n"); self.say(CREDIT + "\n"); self.verify_async()
        self._vjob = None
        for v_ in (self.cli, self.fw): v_.trace_add("write", lambda *a: self.paths_changed())
        self.scroll_ticker(); self.animate(); self.poll_disc()

    # ----- drawing / layout (rebuilt on every resize; everything scales with `s`) -----
    SCALES = (0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0)
    IMG_NAMES = ("title", "flash", "flash_off", "flash_t", "flash_off_t", "ticker", "pc_on", "pc_off", "disc_on", "disc_off", "lbl_text", "pc_on_k", "pc_con", "disc_on_k", "complete")

    def pick_scale(self, w, h):
        want = min(w / float(W), h / float(H))
        return max([x for x in self.SCALES if x <= want] or [0.5])

    def load_images(self, s):
        if self.sc == s: return
        self.sc = s; self.img = {}
        for n in self.IMG_NAMES:
            try: self.img[n] = tk.PhotoImage(file=os.path.join(ASSETS, "%s@%d.png" % (n, round(s * 100))))
            except Exception: self.img[n] = None
        for f, base in ((self.f_body, 12), (self.f_small, 10), (self.f_splash, 24), (self.f_status, 18), (self.f_btn, 16), (self.f_conn, 20), (self.f_conn_sub, 11)):
            f.configure(size=max(7, round(base * s)))

    def layout(self):
        w, h = self.winfo_width(), self.winfo_height()
        if w < 200 or h < 200: w, h = W, H
        self.w, self.h = w, h
        s = self.pick_scale(w, h); self.load_images(s)
        S = lambda v: int(round(v * s))
        self.px = int(w * 0.55)                    # left edge of the right-hand panel
        self.tick_y = h - S(31)                    # top of the orange ticker bar
        c = self.c; px, ty = self.px, self.tick_y
        c.config(width=w, height=h); c.delete("all")
        # geometry that the right panel hangs from: the progress bar's bottom edge lines up with the
        # bottom of the Installer CLI path box
        tit = self.img["title"]; th = tit.height() if tit else S(199)
        colw = px - S(36) - S(40)
        inline = colw >= S(760)                          # wide column: Browse and path on one line; narrow: path under Browse
        r1 = th + S(34); pitch = S(84) if inline else S(112)
        bh, ph = S(40), S(34)
        pb = r1 + S(14) + (bh if inline else bh + ph)   # bottom of the first path box
        band1 = pb; bar1 = band1 - S(12); bar0 = bar1 - S(57); log0 = band1
        # halftone from the very top edge down to the status bar: dot size follows fractal noise
        self.dots = []; self.dcol = {}; step = max(8, S(13)); self.dstep = step; self.dscale = s; self.dh = bar0
        ncol = max(1, round((w - S(20) - px) / float(step))); dxs = (w - S(20) - px) / float(ncol)
        for gy in range(step // 2, bar0, step):
            for i in range(ncol):                      # columns fitted so the art spans exactly the black box's width
                gx = px + dxs * (i + 0.5)
                self.dots.append((gx, gy, c.create_oval(gx, gy, gx, gy, fill=BLACK, outline="")))
        self.update_halftone()
        # title: the orange HOME block runs off the top edge
        if tit: c.create_image(S(55), 0, image=tit, anchor="nw")
        # browse rows: label, black Browse square, path box UNDER it (never clips on narrow windows)
        self.rows_y = (r1, r1 + pitch)
        for (label, y) in zip(("Installer CLI", "Stock firmware.zip"), self.rows_y):
            c.create_text(S(36), y, text=label, font=self.f_body, anchor="w")
        # everything under the firmware row hangs off the real bottom edge of its path box, so it stays flush at any window size
        dy0 = r1 + pitch + S(14) + (bh if inline else bh + ph)
        self.info = c.create_text(S(36), dy0, text="", font=self.f_small, anchor="nw", fill=BLACK)
        self.info2 = c.create_text(S(36), dy0 + round(self.f_small.metrics("linespace") * 1.05), text="", font=self.f_small, anchor="nw", fill=BLACK)
        # guide block
        gx0, gx1 = S(36), px - S(40)
        gh = 2 * round(self.f_small.metrics("linespace") * 1.05); sq = max(6, round(bh * 0.35))
        gy0, gy1 = dy0 + gh + sq, (ty - S(150)) - S(62)          # guide top = bottom of the small black square under Download    # gy1 = most room the guide may use
        self.guide_box = (gx0, gy0, gx1, gy1)
        gbot = gy0; self.g_rows = None
        if gy1 - gy0 > S(50):
            self.guide_rect = c.create_rectangle(gx0, gy0, gx1, gy0 + 10, fill=FIELD, outline=BLACK, width=max(2, S(2)), tags="guide")
            tw_, th_ = S(124), S(40)
            gbot = self.draw_guide(gx0 + S(12), gy0 + S(10), gx1 - S(12) - tw_ - S(8), gy1 - S(10)) + S(10)
            gbot = max(gbot, gy0 + th_ + S(10))
            c.create_rectangle(gx1 - tw_, gy0, gx1, gy0 + th_, fill=BLACK, outline=BLACK, tags="guide")      # label tab, like Browse but not clickable
            c.create_text(gx1 - tw_ // 2, gy0 + th_ // 2, text="GUIDE", font=self.f_btn, fill=WHITE, tags="guide")
            c.coords(self.guide_rect, gx0, gy0, gx1, gbot)    # box hugs the text; the space below stays empty
        # FLASH + math dot lattice that swells toward it
        fw_, fh_ = S(313), S(71)
        ftop = ty - S(150); fy = ftop + fh_ // 2; fx = S(133)
        # dot matrix: bottom-anchored, never taller than it is wide (a square at most); if the window is too short
        # for it to fit under the guide it slides up BEHIND the guide instead of being squashed
        lat_bot = ty - S(8); lat_w = (px - S(30)) - S(12)
        avail = lat_bot - (gbot + pitch)
        lat_h = min(lat_w, max(avail, S(240)))
        lat_top = lat_bot - lat_h
        gstep = max(10, S(17)); self.lat = []        # every lattice dot is its own canvas object (self.lat) so it can be animated
        span_x = float(max(1, px - S(42)))
        for gy in range(lat_top, lat_bot, gstep):
            for gx in range(S(12), px - S(30), gstep):
                d = math.hypot(gx - (fx + fw_ / 2), gy - fy)
                r = s * 1.5                      # uniform dots
                self.lat.append((gx, gy, c.create_oval(gx - r, gy - r, gx + r, gy + r, fill=BLACK, outline="", tags="lat")))
        if c.find_withtag("guide"): c.tag_lower("lat", "guide")      # dots slide under the guide box when space is short
        c.create_rectangle(fx + fw_, fy - S(4), px, fy + S(4), fill=GREY, outline="", tags="cable")
        # FLASH button: orange box (swells on hover) + separate text image on top, so only the box grows
        self.fl_box = (fx, ftop, fx + fw_, ftop + fh_); self.fl_k = 0.0; self.fl_target = 0.0
        self.fl_rect = c.create_rectangle(*self.fl_box, fill=GREY, outline="", tags="flashbtn")
        self.fl_txt = c.create_image(fx + fw_ // 2, ftop + fh_ // 2, anchor="center", tags="flashbtn")
        self.hint_bg = c.create_rectangle(0, 0, 0, 0, fill=WHITE, outline="", state="hidden")
        self.hint = c.create_text(fx, ftop + fh_ + S(10), text="", font=self.f_small, fill=BLACK, anchor="nw", width=max(120, px - fx - S(30)))
        c.tag_bind("flashbtn", "<Button-1>", lambda e: self.flash())
        c.tag_bind("flashbtn", "<Enter>", lambda e: self.fl_go(True))
        c.tag_bind("flashbtn", "<Leave>", lambda e: self.fl_go(False))
        self.splash_bg = c.create_rectangle(0, 0, 0, 0, fill="#ffffff", outline="", state="hidden")
        self.splash_id = c.create_text(S(36), ftop - S(34), text="", font=self.f_splash, anchor="w", fill=BLACK)
        # right panel: status bar, divider, black log box down to the ticker
        self.rx = rx = w - S(20); by = ty      # black panel: white margin on the right, runs down to the ticker
        self.s_bar = c.create_rectangle(px, bar0, rx, bar1, fill=BLACK, outline="")
        c.create_rectangle(px, bar1, rx, log0, fill=BLACK, outline="")
        # traditional progress bar: dark track + orange fill, right under the status bar
        self.band = (bar1, band1)
        self.trk = c.create_rectangle(px, self.band[0], rx, self.band[1], fill=DIM, outline="")
        self.fill = c.create_rectangle(px, self.band[0], px, self.band[1], fill=ORANGE, outline="")
        self.pulse = [c.create_rectangle(0, 0, 0, 0, fill=ORANGE, outline="", state="hidden") for _ in range(PULSE_N)]
        self.update_progress()
        c.create_rectangle(px, log0, rx, by, fill=BLACK, outline="")
        mid = px + (rx - px) // 2; cy = (bar0 + bar1) // 2; self.bar_top = bar0
        self.s_pc = c.create_image(px + S(52), cy, anchor="center")
        self.s_disc = c.create_image(rx - S(40), cy, anchor="center")
        self.s_line1 = c.create_line(px + S(90), cy, mid - S(95), cy, fill=ORANGE, width=max(2, S(3)))
        self.s_line2 = c.create_line(mid + S(95), cy, rx - S(75), cy, fill=ORANGE, width=max(2, S(3)))
        self.s_lbl = c.create_image(mid, cy, anchor="center")
        # X icon drawn here (4 chevron caps), centred on the word, so it can never clip
        self.s_x = []
        for sx in (-1, 1):
            for sy in (-1, 1):
                pts = []
                for (px_, py_) in ((-21.7, 13), (-25.8, 16.2), (-19.2, 23.3), (-8.3, 13)):
                    pts += [mid + sx * px_ * s, cy + sy * py_ * s]
                self.s_x.append(c.create_line(*pts, fill=ORANGE, width=max(2, round(1.1 * s)), joinstyle="miter", capstyle="butt"))
        self.s_done = c.create_image(mid, cy, image=self.img["complete"], anchor="center", state="hidden")
        self.s_txt = c.create_text(mid, cy, text="", font=self.f_conn, fill=BLACK, anchor="e")
        self.s_sub = c.create_text(mid, cy + S(3), text="", font=self.f_conn_sub, fill=BLACK, anchor="w")
        self.cy, self.mid = cy, mid
        c.tag_bind(self.s_lbl, "<Button-1>", self.toggle_force)
        c.tag_bind(self.s_txt, "<Button-1>", self.toggle_force)
        # ticker: tiles scroll left, enough of them to cover any width
        c.create_rectangle(0, ty, w, h, fill=ORANGE, outline="")
        tk_ = self.img["ticker"]; self.tw = tk_.width() if tk_ else 1
        self.ticks = [c.create_image(i * self.tw, ty + S(3), image=tk_, anchor="nw") for i in range(w // self.tw + 2)]
        # real widgets on top
        self.gb.place(x=S(36) + colw - S(150), y=dy0, width=S(150), height=gh)               # Download: right end flush with the reset icons above
        self.gsq.place(x=S(36) + colw, y=dy0 + gh, width=sq, height=sq)                # small square just past its right end, top in line with Download's bottom edge
        for row, y in zip((self.cli_row, self.fw_row), self.rows_y):
            if inline:
                row.place(x=S(36), y=y + S(14), width=colw, height=bh)
                row.btn.place(x=0, y=0, width=S(124), height=bh)
                row.ent.place(x=S(124), y=0, width=colw - S(124) - bh, height=bh)
                self.place_reset(row, colw - bh, 0, bh, 40)
            else:
                row.place(x=S(36), y=y + S(14), width=colw, height=bh + ph)
                row.btn.place(x=0, y=0, width=S(124), height=bh)
                row.ent.place(x=0, y=bh, width=colw - ph, height=ph)
                self.place_reset(row, colw - ph, bh, ph, 34)
        self.log.place(x=px + 4, y=log0 + 4, width=rx - px - 4, height=by - log0 - 4)
        if self.flashing: c.itemconfig("cable", fill=ORANGE)
        self.refresh()
        if getattr(self, "_modal", None): self.after(60, self.modal_rebuild)

    def on_cfg(self, e):
        if e.widget is self and (e.width, e.height) != getattr(self, "_sz", None):
            self._sz = (e.width, e.height)
            if getattr(self, "_cfg_job", None): self.after_cancel(self._cfg_job)
            self._cfg_job = self.after(120, self.layout)

    def toggle_full(self, _e=None):
        self.attributes("-fullscreen", not self.attributes("-fullscreen"))

    def update_halftone(self):
        """Newsprint halftone: dot size follows layered noise; clusters of big dots, a sea of tiny specks,
        and faint grey specks where the value is lowest (like the reference)."""
        c, t, k = self.c, self.t, self.dscale
        step = self.dstep
        rmax = 0.47 * step
        for i, (gx, gy, oid) in enumerate(self.dots):
            x, y = gx / (88.0 * k), gy / (66.0 * k)
            v = 0.50 * noise(x + t, y) + 0.30 * noise(x * 2.3 - t, y * 2.3 + 5.0) + 0.20 * noise(x * 4.7, y * 4.7 + t * 2.0 + 11.0)
            fade = 1.0 - 0.8 * max(0.0, (gy - 0.7 * self.dh) / (0.3 * self.dh))   # soften toward the status bar
            u = max(0.0, min(1.0, (v - 0.30) / 0.42))
            u = u * u * (3 - 2 * u)                                    # smoothstep: sharper cluster edges
            r = (0.55 * k + (rmax - 0.55 * k) * (u ** 1.5)) * (0.25 + 0.75 * fade) if fade > 0 else 0.5 * k
            col = BLACK if (r > 1.5 * k or u > 0.12) else ("#8c8c8c" if u > 0.03 else "#cdcdcd")
            c.coords(oid, gx - r, gy - r, gx + r, gy + r)
            if self.dcol.get(oid) != col: c.itemconfig(oid, fill=col); self.dcol[oid] = col

    def progress(self):
        if self.state == "flashing":
            self.p_last = min(HOLD_AT, HOLD_AT * (time.time() - self.t0) / FLASH_SECONDS)
        elif self.state == "done": self.p_last = 1.0
        elif self.state == "idle": self.p_last = 0.0
        return self.p_last

    def update_progress(self):
        """Not tied to the real flash: climbs to 90% over 20 min, parks, jumps to 100% when the flash ends."""
        p = self.progress()
        self.c.coords(self.fill, self.px, self.band[0], self.px + (self.rx - self.px) * p, self.band[1])
        self.c.itemconfig(self.fill, fill=RED if self.state == "failed" else ORANGE)
        # white pulse sweeping through the filled part (orange -> white -> orange), only while flashing
        x1 = self.px + (self.rx - self.px) * p
        if self.flashing and self.state != "failed" and x1 - self.px > 4:
            width = x1 - self.px; pw = max(40 * self.sc, width * 0.18); sl = pw / PULSE_N
            head = self.px + (width + pw) * ((self.t * 0.35) % 1.0)          # leading edge, wraps around
            for i, it in enumerate(self.pulse):
                a = head - pw + i * sl; b = a + sl
                a, b = max(a, self.px), min(b, x1)
                k = math.sin(math.pi * (i + 0.5) / PULSE_N)                    # 0 at the edges, 1 in the middle
                col = "#%02x%02x%02x" % tuple(round(o + (255 - o) * k) for o in (0xf9, 0x76, 0x2b))
                if b > a: self.c.coords(it, a, self.band[0], b, self.band[1]); self.c.itemconfig(it, fill=col, state="normal")
                else: self.c.itemconfig(it, state="hidden")
        else:
            for it in self.pulse: self.c.itemconfig(it, state="hidden")

    def animate(self):
        if self.flashing:
            self.t += 0.04; self.update_halftone(); self.update_progress()
        self.after(60, self.animate)

    def build_widgets(self):
        def row(var, kind):
            f = tk.Frame(self, bg=WHITE)
            f.btn = tk.Frame(f, bg=BLACK)                       # black frame = the outline, visible once the fill goes white
            f.bb = tk.Button(f.btn, text="Browse", font=self.f_btn, bg=BLACK, fg=WHITE, relief="flat", bd=0,
                             activebackground=WHITE, activeforeground=BLACK, highlightthickness=0,
                             command=lambda: self.browse(var, kind))
            f.bb.place(x=2, y=2, relwidth=1.0, relheight=1.0, width=-4, height=-4)
            f.bb.bind("<Enter>", lambda e, b=f.bb: self.fade(b, 1.0))
            f.bb.bind("<Leave>", lambda e, b=f.bb: self.fade(b, 0.0))
            # the box shows only the file name unless you click into it (privacy: testers post screenshots)
            f.disp = tk.StringVar(); f.focused = False
            def sync(*a, f=f, var=var):
                if not f.focused: f.disp.set(redact_path(var.get()))
            var.trace_add("write", sync); sync()
            f.disp.trace_add("write", lambda *a, f=f, var=var: var.set(f.disp.get()) if f.focused else None)
            f.ent = tk.Entry(f, textvariable=f.disp, font=self.f_small, bg=FIELD, relief="solid", bd=1)
            def fin(e, f=f, var=var): f.focused = True; f.disp.set(var.get()); f.ent.icursor("end")
            def fout(e, f=f, var=var): f.focused = False; f.disp.set(redact_path(var.get()))
            f.ent.bind("<FocusIn>", fin); f.ent.bind("<FocusOut>", fout)
            f.ent.bind("<Return>", lambda e: self.c.focus_set())
            f.rs = tk.Label(f, bd=0, bg=BLACK, cursor="hand2")        # reset-to-default (auto search); same invert logic as Browse
            f.rs._k = 0.0; f.rs._t = 0.0; f.rs._job = None
            f.rs.bind("<Button-1>", lambda e: self.reset_path(var, kind))
            f.rs.bind("<Enter>", lambda e, b=f.rs: self.rfade(b, 1.0))
            f.rs.bind("<Leave>", lambda e, b=f.rs: self.rfade(b, 0.0))
            return f
        self.cli_row, self.fw_row = row(self.cli, "exe"), row(self.fw, "zip")
        fr = self.fw_row     # the firmware row also gets a Download button, next to Browse
        self.gsq = tk.Frame(self, bg=BLACK)
        # Download sits beside the status lines (orange, black text); it is also pressed automatically when no verified firmware is found
        self.gb = tk.Button(self, text="Download", font=self.f_btn, bg=ORANGE, fg=BLACK, relief="flat", bd=0,
                            activebackground="#ff8c4a", activeforeground=BLACK, highlightthickness=0, cursor="hand2",
                            command=self.get_fw)
        self.fl_k = 0.0; self.fl_hover = False; self.fl_job = None; self.fl_rect = None
        self.log = tk.Text(self, bg=BLACK, fg=WHITE, insertbackground=WHITE, font=("Consolas", 10),
                           relief="flat", wrap="word", highlightthickness=0, cursor="arrow")
        self.log.bind("<Key>", lambda e: None if (e.state & 4 and e.keysym.lower() in ("c", "a")) else "break")   # read-only; Ctrl+C / Ctrl+A still work
        self.log.bind("<<Paste>>", lambda e: "break"); self.log.bind("<<Cut>>", lambda e: "break")

    # ----- behaviour -----
    def browse(self, var, kind):
        p = filedialog.askopenfilename(filetypes=[(kind, "*." + kind), ("all", "*.*")])
        if p: var.set(p); self.verify_async(); self.refresh()

    def get_fw(self, auto=False):
        """Download button: fetch FiiO's V2.73 firmware package (or Cancel while it runs). auto=True: started by the installer itself."""
        if self.flashing: return
        if self.dl_active:
            if not auto: self.dl_cancel.set()
            return
        fw_ok = self.vstate.get("fw") == "ok" and os.path.exists(self.fw.get())
        if fw_ok and os.path.exists(self.cli.get()):
            if not auto: self.say("Installer CLI and verified firmware already found, no download\n")
            return
        self.dl_auto = auto
        self.dl_active = True; self.dl_cancel.clear(); self.gb.config(text="Cancel"); self.refresh()
        if auto: self.say("Firmware: none found, downloading from FiiO if no verified copy is found (about 86 MB).\n")
        else: self.say("Looking for anything missing, then downloading it from the official sources (installer CLI about 300 MB, firmware about 101 MB).\n")
        threading.Thread(target=self.dl_work, daemon=True).start()

    def auto_fw(self):
        """On launch: if there is no verified firmware zip, fetch FiiO's official one without being asked."""
        def chk():
            ok = False
            try: ok = bool(self.fw.get()) and os.path.exists(self.fw.get()) and bool(fw_check(self.fw.get()))
            except Exception: pass
            if not ok: self.after(0, lambda: self.get_fw(auto=True))
        threading.Thread(target=chk, daemon=True).start()

    def dl_work(self):
        try:
            self.dl_stage = "cli"
            if not os.path.exists(self.cli.get()) and not getattr(self, "dl_auto", False):
                hit = find_cli()
                if hit: exe, msg = hit, "Installer CLI: found, using it.\n"
                else:
                    last = [-5]
                    def prog(n):
                        pct = n * 100 // CLI_SIZE
                        if pct >= last[0] + 5: last[0] = pct; self.after(0, self.say, "Installer CLI: downloading diskOS %s from b0hemia's GitHub... %d%%\n" % (CLI_VER, pct))
                    exe = download_cli(prog, self.dl_cancel, lambda: self.after(0, self.say, "Installer CLI: checked, unpacking...\n"))
                    msg = "Installer CLI: downloaded, checked and unpacked (diskOS %s, MIT licence).\n" % CLI_VER
                self.after(0, self.cli_set, exe, msg)
            elif not os.path.exists(self.cli.get()):
                self.after(0, self.say, "Installer CLI: not found. Press Download to fetch it (about 300 MB), or use Browse.\n")
            self.dl_stage = "fw"
            if self.vstate.get("fw") == "ok" and os.path.exists(self.fw.get()): self.after(0, self.dl_done, self.fw.get(), ""); return
            hit = find_fw()                                   # the installer's own cache, or a SNOWSKY zip in Downloads
            if hit and fw_check(hit): self.after(0, self.dl_done, hit, "Firmware: found a verified copy, using it.\n"); return
            last = [-5]
            def prog(n):
                pct = n * 100 // FW_SIZE
                if pct >= last[0] + 5: last[0] = pct; self.after(0, self.say, "Firmware: downloading from FiiO... %d%%\n" % pct)
            download_fw(FW_GUESS, prog, self.dl_cancel)
            self.after(0, self.dl_done, FW_GUESS, "Firmware: downloaded and verified (official FiiO V2.73).\n")
        except FwError as e: self.after(0, self.dl_fail, str(e))
        except Exception as e: self.after(0, self.dl_fail, str(e))

    def cli_set(self, exe, msg):
        self.cli.set(exe); self.say(msg); self.verify_async(); self.refresh()

    def dl_done(self, path, msg):
        self.dl_active = False; self.gb.config(text="Download")
        self.fw.set(path); self.say(msg); self.verify_async(); self.refresh()

    def dl_fail(self, msg):
        self.dl_active = False; self.gb.config(text="Download")
        cli = getattr(self, "dl_stage", "fw") == "cli"
        self.say("%s: %s. Press Download to try again, or use Browse.\n" % ("Installer CLI" if cli else "Firmware", msg))
        if msg != "cancelled" and not getattr(self, "dl_auto", False) and messagebox.askyesno("Installer CLI" if cli else "Firmware", "The download did not work (%s).\n\nOpen the %s page so you can download it yourself, then use Browse?" % (msg, "diskOS release" if cli else "FiiO firmware")):
            webbrowser.open(CLI_PAGE if cli else FW_PAGE)

    def set_splash(self, t):
        """Typed splash text sits on a white highlight strip that grows and shrinks with it."""
        c = self.c
        c.itemconfig(self.splash_id, text=t)
        bb = c.bbox(self.splash_id) if t else None
        if bb:
            p = max(3, round(6 * self.sc))
            c.coords(self.splash_bg, bb[0] - p, bb[1] - p // 2, bb[2] + p, bb[3] + p // 2)
            c.itemconfig(self.splash_bg, state="normal"); c.tag_lower(self.splash_bg, self.splash_id)
        else: c.itemconfig(self.splash_bg, state="hidden")

    def say(self, s): self.log.insert("end", redact_text(s)); self.log.see("end")

    def place_reset(self, row, x, y, size, dsz):
        n = round(self.sc * 100)
        row._frames = []
        for k in range(6):
            try: row._frames.append(tk.PhotoImage(file=os.path.join(ASSETS, "reset%d_%d@%d.png" % (dsz, k, n))))
            except Exception: row._frames = []; break
        row.rs.place(x=x, y=y, width=size, height=size)
        if row._frames: row.rs.config(image=row._frames[round(row.rs._k * 5)])
        row.rs._row = row

    def rfade(self, b, target):
        b._t = target
        if b._job is None: self.rfade_step(b)

    def rfade_step(self, b):
        b._job = None
        k = b._k; t = b._t
        k = min(t, k + 0.25) if k < t else max(t, k - 0.25); b._k = k
        fr = getattr(getattr(b, "_row", None), "_frames", None)
        if fr:
            try: b.config(image=fr[round(k * 5)])
            except tk.TclError: return
        if k != t: b._job = self.after(30, self.rfade_step, b)

    def paths_changed(self):
        """Typed/pasted/cleared path: re-check shortly after the last keystroke."""
        if self._vjob: self.after_cancel(self._vjob)
        self.vstate["fw"] = None
        self._vjob = self.after(350, lambda: (self.verify_async(), self.refresh()))
        self.refresh()

    def reset_path(self, var, kind):
        p = find_cli() if kind == "exe" else find_fw()
        var.set(p)
        self.say("[%s reset to default: %s]\n" % ("installer" if kind == "exe" else "firmware", p or "not found - use Browse"))
        self.verify_async(); self.refresh()

    def verify_async(self):
        """Hash the project build and the firmware zip off the UI thread; results appear on the info lines."""
        self.vstate["build"] = None; self.vstate["fw"] = None
        fwp = self.fw.get()
        def work():
            try: b = os.path.exists(UI) and os.path.exists(KEY) and ui_ok() and key_ok()
            except Exception: b = False
            f, name = "missing", os.path.basename(fwp)
            if os.path.exists(fwp):
                ver = fw_check(fwp); f = "ok" if ver else "unknown"; name = ver or name
            try: h8 = md5(UI)[:8] if os.path.exists(UI) else "MISSING"
            except Exception: h8 = "MISSING"
            self.after(0, self.verified, b, f, name, h8)
        threading.Thread(target=work, daemon=True).start()

    def verified(self, b, f, name, h8):
        self.vstate.update(build=b, fw=f, fwname=name, h8=h8); self.refresh()

    def toggle_force(self, e=None):
        if e is not None and (e.state & 0x5) != 0x5: return      # support override: Ctrl+Shift+click only, so stray clicks do nothing
        self.force = not self.force
        self.say("[status override %s]\n" % ("ON: flash allowed without detection" if self.force else "off"))
        self.refresh()

    def set_status(self, up, fw_ok):
        """Connected = orange bar, black art (concept). Disconnected = black bar, orange art."""
        c, im = self.c, self.img
        mine = (self.s_pc, self.s_disc, self.s_lbl, *self.s_x, self.s_line1, self.s_line2, self.s_txt, self.s_sub)
        if self.state in ("done", "failed"):
            for i in mine: c.itemconfig(i, state="hidden")
            if self.state == "done":
                c.itemconfig(self.s_bar, fill=ORANGE); c.itemconfig(self.s_done, state="normal")
            else:
                c.itemconfig(self.s_bar, fill=BLACK); c.itemconfig(self.s_done, state="hidden")
                c.itemconfig(self.s_txt, state="normal", text="FLASH FAILED - SEE LOG", fill=ORANGE, anchor="center")
                c.coords(self.s_txt, self.mid, self.cy)
            return
        c.itemconfig(self.s_done, state="hidden")
        for i in (self.s_pc, self.s_disc, self.s_line1, self.s_line2, self.s_txt, self.s_sub): c.itemconfig(i, state="normal")
        c.itemconfig(self.s_txt, fill=BLACK, anchor="e")
        col = BLACK if up else ORANGE
        c.itemconfig(self.s_bar, fill=ORANGE if up else BLACK)
        c.itemconfig(self.s_pc, image=im["pc_con"] if up else im["pc_off"], anchor="nw" if up else "center")
        c.itemconfig(self.s_disc, image=im["disc_on_k"] if up else im["disc_off"])
        c.itemconfig(self.s_lbl, state="hidden" if up else "normal", image=im["lbl_text"])
        for i in self.s_x: c.itemconfig(i, state="hidden" if up else "normal")
        c.itemconfig(self.s_txt, text="CONNECTED!" if up else "")
        c.itemconfig(self.s_sub, text="")
        c.itemconfig(self.s_line1, fill=col); c.itemconfig(self.s_line2, fill=col)
        S = lambda v: int(round(v * self.sc))
        # connected: the new PC art has its cable coming out of the right side; the status line continues it
        if up and im["pc_con"]:
            ph = im["pc_con"].height()
            c.coords(self.s_pc, self.px + S(12), self.cy - round(ph / 2.0))
            c.itemconfig(self.s_line1, width=max(2, round(ph * 27.0 / 336.0)))
        else:
            c.coords(self.s_pc, self.px + S(52), self.cy)
            c.itemconfig(self.s_line1, width=max(2, S(3)))
        pcb, dsb = c.bbox(self.s_pc), c.bbox(self.s_disc)
        if up:
            # lay the text out between the PC and the Disc: shrink the font until it fits, drop the firmware note first
            gx0 = pcb[2] + S(26); gx1 = dsb[0] - S(26); span = max(10, gx1 - gx0)
            big, small = max(7, round(20 * self.sc)), max(6, round(11 * self.sc))
            sub = (" FiiO %s Verified" % (self.vstate.get("fwname") or "V2.73")) if fw_ok else ""
            gap = S(4)
            def widths():
                return self.f_conn.measure("CONNECTED!"), (self.f_conn_sub.measure(sub) if sub else 0)
            while True:
                self.f_conn.configure(size=big); self.f_conn_sub.configure(size=small)
                tw, sw = widths()
                if tw + (gap + sw if sub else 0) <= span: break
                if sub: sub = ""; continue
                if big <= 7: break
                big -= 1; small = max(6, small - 1)
            total = tw + (gap + sw if sub else 0)
            left = (gx0 + gx1) // 2 - total // 2
            c.itemconfig(self.s_sub, text=(sub if sub else ""))
            c.coords(self.s_txt, left + tw, self.cy)
            c.coords(self.s_sub, left + tw + gap, self.cy + S(3))
            c.coords(self.s_line1, pcb[2] - 1 if im['pc_con'] else pcb[2] + S(10), self.cy, left - S(10), self.cy)
            c.coords(self.s_line2, left + total + S(10), self.cy, dsb[0] - S(10), self.cy)
        else:
            c.coords(self.s_line1, pcb[2] + S(10), self.cy, self.mid - S(95), self.cy)
            c.coords(self.s_line2, self.mid + S(95), self.cy, dsb[0] - S(10), self.cy)

    def draw_guide(self, x0, y0, x1, y1):
        """One canvas row per step so the current step can be highlighted. Font (Doto) shrinks until all rows fit."""
        c = self.c
        fam = self.fam
        f_n = tkfont.Font(family=fam, size=-14, weight="normal"); f_u = tkfont.Font(family=fam, size=-14, weight="normal", underline=1)
        rows = []
        for i, line in enumerate(GUIDE):
            r = c.create_rectangle(0, 0, 0, 0, fill=ORANGE, outline="", state="hidden", tags="guide")
            t = c.create_text(x0, y0, text=line, font=f_u if i == 5 else f_n, fill=BLACK, anchor="nw", width=max(60, x1 - x0), tags="guide")
            rows.append((r, t))
        gap = max(2, round(3 * self.sc))
        for px_ in range(max(9, round(15 * self.sc)), 5, -1):
            f_n.config(size=-px_); f_u.config(size=-px_)
            y = y0; tops = []
            for r, t in rows:
                c.itemconfig(t, font=f_u if t == rows[5][1] else f_n)
                c.coords(t, x0, y); bb = c.bbox(t)
                tops.append((bb[1], bb[3])); y = bb[3] + gap
            if y - gap <= y1: break
        pad = max(2, round(3 * self.sc))
        for (r, t), (t0, t1) in zip(rows, tops):
            c.coords(r, x0 - round(6 * self.sc), t0 - pad // 2, x1, t1 + pad // 2)
        self.guide_fonts = (f_n, f_u); self.g_rows = rows
        return tops[-1][1]

    def update_guide(self, up):
        rows = getattr(self, "g_rows", None)
        if not rows: return
        if self.state == "flashing": cur = 5
        elif self.state == "done": cur = 6 if up else 7      # flash finished: "unplug the Disc", then once it is unplugged: "power on"
        elif self.state == "failed": cur = None
        elif up: cur = 4          # connected: the step to do now is "Click FLASH"
        else: cur = 1
        for i, (r, t) in enumerate(rows):
            try:
                if i == cur:
                    warn = (i == 5)       # the unplug warning becomes a black strip while flashing
                    self.c.itemconfig(r, state="normal", fill=BLACK if warn else ORANGE)
                    self.c.itemconfig(t, fill=ORANGE if warn else BLACK)
                else:
                    self.c.itemconfig(r, state="hidden"); self.c.itemconfig(t, fill=BLACK)
            except tk.TclError: pass

    def set_icons(self):
        """Title-bar icon = chunky H (small); taskbar / Alt-Tab icon = the disc badge (big). Windows only."""
        try:
            import ctypes
            u = ctypes.windll.user32; hwnd = u.GetParent(self.winfo_id())
            def load(name, px):
                return u.LoadImageW(None, os.path.join(ASSETS, name), 1, px, px, 0x10)
            small = load("app_icon_small.ico", u.GetSystemMetrics(49) or 16)     # SM_CXSMICON
            big = load("app_icon_big.ico", u.GetSystemMetrics(11) or 32)         # SM_CXICON
            if small: u.SendMessageW(hwnd, 0x80, 0, small)
            if big: u.SendMessageW(hwnd, 0x80, 1, big)
        except Exception: pass

    def style_titlebar(self):
        """Colour the Windows 11 title bar (orange with black text). Harmless no-op elsewhere."""
        try:
            import ctypes
            def bgr(h): h = h.lstrip("#"); return int(h[4:6] + h[2:4] + h[0:2], 16)
            hwnd = ctypes.windll.user32.GetParent(self.winfo_id())
            dwm = ctypes.windll.dwmapi.DwmSetWindowAttribute
            for attr, col in ((35, TITLE_BAR_COLOR), (34, TITLE_BAR_COLOR), (36, TITLE_TEXT_COLOR)):
                v = ctypes.c_int(bgr(col)); dwm(hwnd, attr, ctypes.byref(v), 4)
        except Exception: pass

    def fade(self, b, target):
        """Smooth black<->white hover transition on a Browse button."""
        b._ft = target
        if getattr(b, "_fj", None) is None: self.fade_step(b)

    def fade_step(self, b):
        b._fj = None
        k = getattr(b, "_fk", 0.0); t = b._ft
        k = min(t, k + 0.14) if k < t else max(t, k - 0.14); b._fk = k
        v = round(255 * k); iv = 255 - v
        try: b.config(bg="#%02x%02x%02x" % (v, v, v), fg="#%02x%02x%02x" % (iv, iv, iv))
        except tk.TclError: return
        if k != t: b._fj = self.after(15, self.fade_step, b)

    def fl_go(self, hover):
        """Hover swell for the FLASH box (only when it is orange / ready). Text image stays put."""
        self.fl_hover = bool(hover)
        self.c.config(cursor="hand2" if (hover and getattr(self, "ready", False)) else "")
        self.fl_target = 1.0 if (hover and getattr(self, "ready", False)) else 0.0
        if self.fl_job is None: self.fl_step()

    def fl_step(self):
        self.fl_job = None
        if self.fl_rect is None: return
        k, t = self.fl_k, self.fl_target
        k = min(t, k + 0.18) if k < t else max(t, k - 0.18)
        self.fl_k = k
        x0, y0, x1, y1 = self.fl_box; g = round(k * max(1, 2.5 * self.sc))
        try: self.c.coords(self.fl_rect, x0 - g, y0 - g, x1 + g, y1 + g)
        except tk.TclError: return
        if k != t: self.fl_job = self.after(16, self.fl_step)

    def refresh(self):
        v = self.vstate
        cli_ok = os.path.exists(self.cli.get()); up = bool(self.present) or self.force
        fwv = v["fw"]; h8 = v["h8"]
        if v["build"] is None: t1, c1 = "HASH: %s    Checking build..." % h8, BLACK
        elif v["build"]: t1, c1 = "HASH: %s    Project build verified" % h8, BLACK
        else: t1, c1 = "HASH: %s    BUILD NOT VERIFIED" % h8, "#c0392b"
        if self.dl_active and not self.fw.get(): t2, c2 = "Firmware: downloading from FiiO...", BLACK
        elif not self.fw.get(): t2, c2 = "Firmware: not found, FLASH will download it", BLACK
        elif fwv is None: t2, c2 = "Firmware: checking...", BLACK
        elif fwv == "ok": t2, c2 = "FiiO %s verified" % v["fwname"], BLACK
        elif fwv == "unknown": t2, c2 = "NOT AN OFFICIAL FIIO FIRMWARE ZIP", "#c0392b"
        else: t2, c2 = "Firmware: file not found", "#c0392b"
        self.c.itemconfig(self.info, text=t1, fill=c1); self.c.itemconfig(self.info2, text=t2, fill=c2)
        if not cli_ok and not self.dl_active:               # the installer CLI is a download too
            t2, c2 = ("Installer CLI: not found, FLASH will download it", BLACK) if fwv == "ok" else ("Firmware and installer CLI: not found, FLASH will download them", BLACK)
            self.c.itemconfig(self.info2, text=t2, fill=c2)
        found = fwv == "ok" and cli_ok and not self.dl_active          # verified firmware AND the CLI in hand: Download goes grey, anything missing: orange
        self.gb.config(bg=GREY if found else ORANGE, activebackground=GREY if found else "#ff8c4a", cursor="arrow" if found else "hand2")
        have = bool(v["build"]); fw_ok = fwv == "ok" and os.path.exists(self.fw.get())
        self.set_status(up, fwv == "ok")
        ready = have and up and fwv != "unknown" and not self.flashing and not getattr(self, "preparing", False) and not self.dl_active   # one button: FLASH fetches whatever is missing first
        # why is FLASH grey?  say so, next to the button
        if self.flashing: why = "Flashing - do not unplug the Disc"
        elif getattr(self, "preparing", False): why = "Getting ready - keep the Disc connected"
        elif self.dl_active: why = "Downloading - wait for it to finish"
        elif ready: why = ""
        elif not up: why = "Waiting for the Disc in flash mode"
        elif fwv == "unknown": why = "Select the official FiiO V2.73 (or V2.57) firmware zip"
        elif v["build"] is None or fwv is None: why = "Checking files..."
        elif not have: why = "Project build could not be verified"
        else: why = ""
        if getattr(self, "hint", None) is not None:
            self.c.itemconfig(self.hint, text=why)
            bb = self.c.bbox(self.hint) if why else None
            if bb: self.c.coords(self.hint_bg, bb[0] - 6, bb[1] - 3, bb[2] + 6, bb[3] + 3); self.c.itemconfig(self.hint_bg, state="normal"); self.c.tag_raise(self.hint)
            else: self.c.itemconfig(self.hint_bg, state="hidden")
        self.update_guide(up)
        self.ready = ready          # button stays "normal": Tk stipples images on disabled buttons
        self.c.itemconfig("cable", fill=ORANGE if ready else GREY)
        if self.fl_rect is not None:
            self.c.itemconfig(self.fl_rect, fill=ORANGE if ready else GREY)
            self.c.itemconfig(self.fl_txt, image=self.img["flash_t"] if ready else self.img["flash_off_t"])
            self.c.config(cursor="hand2" if (ready and self.fl_hover) else "")
            if not ready: self.fl_go(False)

    def poll_disc(self):
        def work(): self.after(0, self.got_poll, disc_in_flash_mode())
        if not self.flashing: threading.Thread(target=work, daemon=True).start()
        self.after(1200, self.poll_disc)

    def got_poll(self, r):
        was = bool(self.present)
        if r is True: self.miss = 0; self.present = True
        elif r is False:                                  # need two misses in a row before we say disconnected
            self.miss = getattr(self, "miss", 0) + 1
            if self.miss >= 2: self.present = False
        if self.present and not was and not self.flashing: self.say("Disc detected in flash mode.\n")
        elif was and not self.present and not self.flashing: self.say("Disc disconnected.\n")
        if self.present and not was and self.state in ("done", "failed"):
            self.state = "idle"; self.c.itemconfig(self.splash_id, text=""); self.update_progress()
        self.refresh()

    def scroll_ticker(self):
        self.tick_x -= 2
        if self.tick_x <= -self.tw: self.tick_x += self.tw
        for i, tid in enumerate(self.ticks):
            self.c.coords(tid, self.tick_x + i * self.tw, self.tick_y + round(3 * self.sc))
        self.after(30, self.scroll_ticker)

    def flash(self):
        if not getattr(self, "ready", False): return
        self.confirm_flash(self.begin_flash)

    def client_rect(self):
        """Screen position + size of this window's client area, from Win32 when possible (immune to DPI / multi-monitor quirks)."""
        try:
            import ctypes
            from ctypes import wintypes
            u = ctypes.windll.user32; hwnd = u.GetParent(self.winfo_id()) or self.winfo_id()
            rc = wintypes.RECT(); u.GetClientRect(hwnd, ctypes.byref(rc))
            pt = wintypes.POINT(0, 0); u.ClientToScreen(hwnd, ctypes.byref(pt))
            if rc.right > 0 and rc.bottom > 0: return pt.x, pt.y, rc.right, rc.bottom
        except Exception: pass
        return self.winfo_rootx(), self.winfo_rooty(), self.winfo_width(), self.winfo_height()

    def put_window(self, t, x, y, w, h):
        """Position an overlay Toplevel exactly (Win32 SetWindowPos in screen pixels; Tk geometry as fallback)."""
        t.geometry("%dx%d+%d+%d" % (w, h, x, y))
        try:
            import ctypes
            t.update_idletasks()
            u = ctypes.windll.user32; hwnd = u.GetParent(t.winfo_id()) or t.winfo_id()
            u.SetWindowPos(hwnd, 0, int(x), int(y), int(w), int(h), 0x0010 | 0x0040)   # NOACTIVATE | SHOWWINDOW
        except Exception: pass

    def modal_rebuild(self):
        """The window was resized and layout() redrew everything: put the confirmation back at the new size."""
        if not getattr(self, "_modal", None): return
        yes = self._modal_yes; self._modal = None; self.unbind("<Escape>")
        self.update(); self.confirm_flash(yes)

    def confirm_flash(self, on_yes):
        """Dim + warning box + CONFIRM / CANCEL drawn on the main canvas (no layered windows, so no lag).
        Dim = snapshot of the window darkened to 14% (needs Pillow; falls back to a stipple)."""
        if getattr(self, "_modal", None): return
        c = self.c; sc = self.sc; S = lambda v: int(round(v * sc))
        w, h = c.winfo_width(), c.winfo_height()
        self._modal = True
        hidden = []
        c.update_idletasks()
        cx = w // 2; maxw = min(w - S(100), S(860))
        f_t = tkfont.Font(family=self.fam, size=-max(14, S(44))); f_b = tkfont.Font(family=self.fam, size=-max(11, S(28)))
        f_btn = tkfont.Font(family=self.fam, size=-max(12, S(32))); f_n = tkfont.Font(family=self.fam, size=-max(10, S(22)))
        def wrap(text, font, mw):
            out, line = [], ""
            for wd in text.split():
                t = (line + " " + wd).strip()
                if font.measure(t) <= mw or not line: line = t
                else: out.append(line); line = wd
            if line: out.append(line)
            return out
        body = ["Warning: flashing will erase the current firmware.", "Disconnecting during the flash can cause damage.", "Anything missing is downloaded first. Windows may ask for approval to set up the USB driver."]
        rows = [("Flash your Disc?", f_t)]
        for para in body: rows += [(ln, f_b) for ln in wrap(para, f_b, maxw)]
        gap = S(8); pad = S(10)
        lh = lambda f: f.metrics("linespace") + pad
        btn_h, btn_w, btn_gap = S(66), S(330), S(64)
        total = sum(lh(f) + gap for _, f in rows) + S(56) + btn_h + S(18) + lh(f_n)
        y0 = max(S(20), (h - total) // 2)
        yy = y0; text_rows = []
        for i, (txt, f) in enumerate(rows):
            text_rows.append((txt, f, yy)); yy += lh(f) + gap + (S(14) if i == 0 else 0)
        bw = max(f.measure(t) for t, f in rows) + S(90)
        top, bot = y0 - S(26), yy + S(10)
        bx_l, bx_r = cx - bw // 2, cx + bw // 2
        # dim layer: 86% black over a snapshot, with an extra 67% box behind the text
        self._dim_img = None
        try:
            from PIL import ImageGrab, Image, ImageTk
            X, Y = c.winfo_rootx(), c.winfo_rooty()
            try:
                import ctypes
                from ctypes import wintypes
                u = ctypes.windll.user32; hwnd = u.GetParent(c.winfo_id()) or c.winfo_id()
                pt = wintypes.POINT(0, 0); u.ClientToScreen(hwnd, ctypes.byref(pt)); rc = wintypes.RECT(); u.GetClientRect(hwnd, ctypes.byref(rc))
                X, Y, gw, gh = pt.x, pt.y, rc.right, rc.bottom
            except Exception: gw, gh = w, h
            im = ImageGrab.grab(bbox=(X, Y, X + gw, Y + gh)).convert("RGB").resize((w, h))
            im = Image.eval(im, lambda v: int(v * 0.14))
            box = im.crop((bx_l, top, bx_r, bot)); box = Image.eval(box, lambda v: int(v * 0.33)); im.paste(box, (bx_l, top))
            self._dim_img = ImageTk.PhotoImage(im)
            c.create_image(0, 0, image=self._dim_img, anchor="nw", tags="modal")
        except Exception:
            self._dim_img = None
            c.create_rectangle(0, 0, w, h, fill="#0c0c0c", outline="", tags="modal")
            c.create_rectangle(bx_l, top, bx_r, bot, fill="#000000", outline="", tags="modal")
        for wd in self.winfo_children() + c.winfo_children():
            try:
                if wd is not c and wd.winfo_manager() == "place": hidden.append((wd, wd.place_info())); wd.place_forget()
            except tk.TclError: pass
        for txt, f, ty_ in text_rows:
            tw = f.measure(txt)
            c.create_rectangle(cx - tw // 2 - pad, ty_, cx + tw // 2 + pad, ty_ + lh(f), fill="#000000", outline="", tags="modal")
            c.create_text(cx, ty_ + lh(f) // 2, text=txt, font=f, fill="#ffffff", tags="modal")
        by = yy + S(40)
        bx0 = cx - btn_w - btn_gap // 2; bx1 = cx + btn_gap // 2
        def close(yes):
            self._modal = None; self.unbind("<Escape>")
            c.delete("modal"); c.config(cursor="")
            for wd, info in hidden:
                try: wd.place(**{k: v for k, v in info.items() if k != "in"})
                except tk.TclError: pass
            self._dim_img = None
            if yes: on_yes()
        def button(x0, label, bg, fg, hov, cb, tag):
            r = c.create_rectangle(x0, by, x0 + btn_w, by + btn_h, fill=bg, outline="", tags=("modal", tag))
            c.create_text(x0 + btn_w // 2, by + btn_h // 2, text=label, font=f_btn, fill=fg, tags=("modal", tag))
            c.tag_bind(tag, "<Button-1>", lambda e: cb())
            c.tag_bind(tag, "<Enter>", lambda e: (c.itemconfig(r, fill=hov), c.config(cursor="hand2")))
            c.tag_bind(tag, "<Leave>", lambda e: (c.itemconfig(r, fill=bg), c.config(cursor="")))
        button(bx0, "CONFIRM", ORANGE, "#000000", "#ff8c4a", lambda: close(True), "m_ok")
        button(bx1, "CANCEL", "#121212", "#ffffff", "#2a2a2a", lambda: close(False), "m_no")
        note = "Flashing typically takes 20 minutes"
        nw = f_n.measure(note); ny = by + btn_h + S(18)
        c.create_rectangle(cx - nw // 2 - pad, ny, cx + nw // 2 + pad, ny + lh(f_n), fill="#000000", outline="", tags="modal")
        c.create_text(cx, ny + lh(f_n) // 2, text=note, font=f_n, fill="#ffffff", tags="modal")
        c.tag_raise("modal")
        self.bind("<Escape>", lambda e: close(False))
        self._modal_yes = on_yes

    def begin_flash(self):
        """The one FLASH button: fetch whatever is missing (installer CLI, official firmware), set up the Disc's USB driver, then flash."""
        if getattr(self, "preparing", False) or self.flashing: return
        self.preparing = True; self.dl_auto = False; self.dl_cancel.clear(); self.refresh()
        self.say("Getting ready: checking what is missing...\n")
        threading.Thread(target=self.prep_work, daemon=True).start()

    def prep_work(self):
        try:
            exe = self.cli.get()
            if not exe or not os.path.exists(exe):
                hit = find_cli()
                if hit: exe = hit; self.after(0, self.say, "Installer CLI: found, using it.\n")
                else:
                    last = [-5]
                    def prog(n):
                        pct = n * 100 // CLI_SIZE
                        if pct >= last[0] + 5: last[0] = pct; self.after(0, self.say, "Installer CLI: downloading diskOS %s from b0hemia's GitHub (about 300 MB)... %d%%\n" % (CLI_VER, pct))
                    exe = download_cli(prog, self.dl_cancel, lambda: self.after(0, self.say, "Installer CLI: checked, unpacking...\n"))
                    self.after(0, self.say, "Installer CLI: ready (diskOS %s, MIT licence).\n" % CLI_VER)
            fwp = self.fw.get()
            if not (fwp and os.path.exists(fwp) and fw_check(fwp)):
                hit = find_fw()
                if hit and fw_check(hit): fwp = hit; self.after(0, self.say, "Firmware: found a verified copy, using it.\n")
                else:
                    last = [-5]
                    def prog2(n):
                        pct = n * 100 // FW_SIZE
                        if pct >= last[0] + 5: last[0] = pct; self.after(0, self.say, "Firmware: downloading from FiiO (about 86 MB)... %d%%\n" % pct)
                    download_fw(FW_GUESS, prog2, self.dl_cancel); fwp = FW_GUESS
                    self.after(0, self.say, "Firmware: downloaded and verified (official FiiO V2.73).\n")
            self.after(0, self.prep_done, exe, fwp)
        except FwError as e: self.after(0, self.prep_fail, str(e))
        except Exception as e: self.after(0, self.prep_fail, str(e))

    def prep_done(self, exe, fwp):
        self.cli.set(exe); self.fw.set(fwp); self.preparing = False
        self.driver_tried = False
        self.say("Everything is ready. Starting the flash.\n"); self.start_flash()

    def prep_fail(self, msg):
        self.preparing = False; self.refresh()
        self.say("Could not get ready: %s. Nothing was flashed. Press FLASH to try again (downloads resume).\n" % msg)

    def start_flash(self):
        cli, fw = self.cli.get(), self.fw.get()
        if not (ui_ok() and key_ok() and fw_check(fw)):
            self.say("Flash blocked: build, key or firmware failed verification.\n"); self.verify_async(); return
        bad = ensure_patched_cli(cli)
        if bad:
            self.say("Flash blocked: %s.\n" % bad); self.refresh(); return
        cmd = [cli, "install", "--firmware", fw, "--ui", UI, "--ota-key", KEY, "--variant", "public", "-y"]
        self.say("> " + " ".join(cmd) + "\n")
        self.flashing = True; self.state = "flashing"; self.t0 = time.time(); self.p_last = 0.0; self.rc = None
        self.c.itemconfig("cable", fill=ORANGE); self.refresh(); self.update_progress(); self.typer.start()
        threading.Thread(target=self.run, args=(cmd,), daemon=True).start()

    def run(self, cmd):
        try:
            self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                         creationflags=NOWIN, text=True, errors="replace", bufsize=1)
            seen = []
            for line in self.proc.stdout: seen.append(line); self.after(0, self.say, line)
            self.rc = self.proc.wait(); self.after(0, self.say, "\nDone, exit code %d\n" % self.rc)
            self.need_driver = self.rc != 0 and any(("E114" in l or "WinUSB is not ready" in l) for l in seen)
        except Exception as e:
            self.rc = -1; self.after(0, self.say, "\nERROR: %s\n" % e)
        self.after(0, self.finish)

    def offer_driver(self):
        """E114: the Disc is there but Windows has no WinUSB driver bound to this USB port. Offer diskOS's own setup-driver (never flashes)."""
        if getattr(self, "driver_tried", False):
            self.say("The USB driver still is not ready. Press FLASH to try again, or see the guide on the project site.\n"); return
        self.driver_tried = True
        if not messagebox.askyesno("USB driver", "The Disc was found, but Windows has no USB driver set up for it on this USB port yet.\n\n"
                "Set it up now? A black window opens (type y, Enter) and Windows asks for administrator approval. This does not flash the Disc.\n\n"
                "Keep the Disc connected in flash mode (screen black)."):
            self.say("Driver setup skipped. Press FLASH again after the driver is set up.\n"); return
        self.say("USB driver: running diskOS's driver setup (approve the Windows prompt)...\n")
        threading.Thread(target=self.driver_work, daemon=True).start()

    def driver_setup(self, exe):
        """diskOS's own setup-driver (never flashes). It asks its question in a console and then Windows asks for administrator
        approval, so it runs in a visible console window with nothing piped: that works the same on every PC. Call from a worker thread."""
        ev = threading.Event()
        def ask():
            try: messagebox.showinfo("USB driver", "Windows needs a one-time USB driver for the Disc.\n\n1. A black window opens: type  y  and press Enter.\n2. Windows asks for administrator approval: choose Yes.\n\nNothing is flashed in this step.", parent=self)
            finally: ev.set()
        self.after(0, ask); ev.wait()
        self.after(0, self.say, "USB driver: answer y in the black window, then approve the Windows prompt...\n")
        rc = subprocess.call([exe, "setup-driver"], creationflags=0x10, cwd=os.path.dirname(exe))   # CREATE_NEW_CONSOLE
        self.after(0, self.say, "USB driver setup finished (exit code %s).\n" % rc)
        try:   # what the tool sees now; doctor never changes anything
            dr = subprocess.run([exe, "doctor"], capture_output=True, text=True, errors="replace", creationflags=NOWIN, timeout=60)
            self.after(0, self.say, (dr.stdout or "") + (dr.stderr or ""))
        except Exception: pass
        return rc

    def driver_work(self):
        try:
            rc = self.driver_setup(self.cli.get())
            if rc == 0: self.after(0, self.say, "\nUSB driver is set up. Flashing now.\n"); self.after(500, self.start_flash); return
            self.after(0, self.say, ("" if rc == 0 else "\nDriver setup did not finish (exit code %d). If you closed the window or declined the Windows prompt, press FLASH to try again.\n" % rc))
        except Exception as e:
            self.after(0, self.say, "\nDriver setup failed: %s\n" % e)

    def finish(self):
        self.flashing = False; self.typer.stop(); self.c.itemconfig("cable", fill=GREY)
        self.state = "done" if self.rc == 0 else "failed"
        self.c.itemconfig(self.splash_id, text="all done. unplug and restart your disc" if self.state == "done"
                          else "something went wrong. check the log")
        self.update_progress(); self.refresh()
        if getattr(self, "need_driver", False): self.need_driver = False; self.after(300, self.offer_driver)

    def destroy(self):
        self.dl_cancel.set()
        if self.flashing and not messagebox.askyesno("Flashing",
                "A flash is running. Closing now can leave the Disc needing recovery. Close anyway?"):
            return
        super().destroy()

App().mainloop()
