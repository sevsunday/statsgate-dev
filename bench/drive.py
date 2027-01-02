"""TEST BENCH ONLY. Runs the real launcher and recorder against the fake game and checks the recordings."""
import base64, ctypes, glob, gzip, hashlib, io, os, re, shutil, subprocess, sys, threading, time
from collections import Counter
from ctypes import wintypes as w
from pathlib import Path

BRANCH, BUILD, REF = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
sys.path.insert(0, str(REF / "scripts"))
import statsgate_pb2 as sg

ALL = BRANCH == "all-changes"
SAVE = ALL or BRANCH == "save-during-match"
LAUNCH = ALL or BRANCH == "launcher-messages"
SMALL = ALL or BRANCH == "small-fixes"
BOX = ALL or BRANCH == "better-result-box"
SAFE = ALL or BRANCH == "safer-thread-pausing"
OLD = BRANCH in ("main", "fix-blank-kills", "scan-objects-once", "better-result-box")
ROOT = Path("C:/bench") / ("Игра é" if ALL else "plain")
u = ctypes.WinDLL("user32")
u.SendMessageW.argtypes = [w.HWND, w.UINT, ctypes.c_size_t, ctypes.c_void_p]
u.PostMessageW.argtypes = [w.HWND, w.UINT, ctypes.c_size_t, ctypes.c_void_p]
ENUM = ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
results, shots = [], {}
NOISE = SAFE
os.environ["PYTHONIOENCODING"] = "utf-8"
sys.stdout.reconfigure(encoding="utf-8", line_buffering=True)


def check(name, ok, info=""):
    results.append((name, bool(ok)))
    print(("PASS " if ok else "FAIL ") + name + (f"   [{info}]" if info != "" else ""))


def text(h):
    b = ctypes.create_unicode_buffer(2000)
    u.SendMessageW(h, 0x0D, 2000, ctypes.cast(b, ctypes.c_void_p))
    return b.value


def cls(h):
    b = ctypes.create_unicode_buffer(100)
    u.GetClassNameW(h, b, 100)
    return b.value


def children(h):
    out = []
    u.EnumChildWindows(h, ENUM(lambda c, _: out.append(c) or True), 0)
    return out


def dialogs(pids):
    out = []

    def visit(h, _):
        pid = w.DWORD()
        u.GetWindowThreadProcessId(h, ctypes.byref(pid))
        if pid.value in pids and cls(h) == "#32770" and u.IsWindowVisible(h):
            out.append(h)
        return True
    u.EnumWindows(ENUM(visit), 0)
    return out


class Clicker(threading.Thread):
    """Answers every dialog, and remembers what it said."""
    def __init__(self, answer=1001, keep_box=False):
        super().__init__(daemon=True)
        self.pids, self.seen, self.answer, self.keep_box = set(), [], answer, keep_box
        self.box_open, self.stop, self.early = threading.Event(), False, None
        self.start()

    def run(self):
        done = set()
        while not self.stop:
            for h in dialogs(self.pids):
                if h in done:
                    continue
                kids = children(h)
                if any(cls(k) == "DirectUIHWND" for k in kids):
                    self.seen.append("RESULT BOX")
                    self.box_open.set()
                    done.add(h)
                    if self.keep_box:
                        continue
                    if BOX:
                        u.PostMessageW(h, 0x400 + 102, 1000, None)  # too early, has to be ignored
                        time.sleep(0.4)
                        self.early = bool(u.IsWindow(h)) and bool(u.IsWindowVisible(h))
                        shot("result", h)
                        time.sleep(1)
                    else:
                        time.sleep(0.3)
                    u.PostMessageW(h, 0x400 + 102, self.answer, None)
                else:
                    time.sleep(0.15)
                    self.seen.append(" / ".join(t for k in kids if cls(k) == "Static" and (t := text(k))))
                    if len(shots) < 2:
                        shot("message", h)
                    done.add(h)
                    u.PostMessageW(h, 0x111, 2 if not u.GetDlgItem(h, 1) else 1, None)
            time.sleep(0.05)


def shot(name, h):
    if name in shots or not ALL:
        return
    try:
        from PIL import ImageGrab
        u.SetForegroundWindow(h)
        time.sleep(0.2)
        r = w.RECT()
        u.GetWindowRect(h, ctypes.byref(r))
        b = io.BytesIO()
        ImageGrab.grab((r.left, r.top, r.right, r.bottom)).save(b, "PNG", optimize=True)
        shots[name] = base64.b64encode(b.getvalue()).decode()
    except Exception as e:
        shots[name] = ""
        print("no screenshot:", e)


def setup(version):
    steam = ROOT / f"steam{version}" / "steamapps"
    game = steam / "common" / "BZ2R"
    app = ROOT / f"app{version}"
    for d in (game, app):
        d.mkdir(parents=True, exist_ok=True)
    shutil.copy(f"game{version}/battlezone2.exe", game)
    mod = steam / "workshop" / "content" / "624970" / "3515140097" / "Bin"
    mod.mkdir(parents=True, exist_ok=True)
    shutil.copy("exu/ExtraUtilities2.dll", mod if SMALL else game)
    for f in ("statslauncher.exe", "statsgate.dll", "statsgate.pdb"):
        shutil.copy(BUILD / f, app)
    return game, app


class Run:
    def __init__(self, name, version, script, config=None, launch=True, quiet=True, keep=False, **clicker):
        print(f"\n=== {name} ({version})")
        self.game_dir, self.app = setup(version)
        self.docs = ROOT / "docs" / name
        if not keep:
            shutil.rmtree(self.docs, ignore_errors=True)
        self.docs.mkdir(parents=True, exist_ok=True)
        if config is not None:
            (self.docs / "statsgate").mkdir(exist_ok=True)
            (self.docs / "statsgate" / "statsgate.toml").write_text(config, encoding="utf-8")
        env = dict(os.environ, BENCH_DOCS=str(self.docs) + "\\")
        # The busy threads make the old way of pausing threads hang at random, so only use them where that is fixed
        if NOISE:
            env["BENCH_NOISE"] = "1"
        self.click = Clicker(**clicker)
        self.log = open("game.log", "wb")
        self.game = subprocess.Popen([str(self.game_dir / "battlezone2.exe"), *script], env=env, stdout=self.log, stderr=self.log)
        self.click.pids.add(self.game.pid)
        self.launcher_code = None
        if launch:
            time.sleep(1.5)
            self.launcher_code = self.launch(quiet)
            for _ in range(3):  # the old launcher sometimes misses the dll while the game loads others
                if LAUNCH or not any("Failed to find statsgate.dll" in t for t in self.click.seen):
                    break
                print("   old launcher missed the dll, trying again")
                self.click.seen.clear()
                self.launcher_code = self.launch(quiet)

    def launch(self, quiet=True, app=None):
        app = app or self.app
        p = subprocess.Popen([str(app / "statslauncher.exe"), *(["--quiet"] if quiet else [])], cwd="C:/" if LAUNCH else app)
        self.click.pids.add(p.pid)
        try:
            return p.wait(45)
        except subprocess.TimeoutExpired:
            p.kill()
            return "HUNG"

    def finish(self, seconds=60):
        try:
            code = self.game.wait(seconds)
        except subprocess.TimeoutExpired:
            code = "HUNG"
            self.game.kill()
            self.game.wait()
        self.click.stop = True
        self.log.close()
        self.out = Path("game.log").read_bytes().decode("utf-8", "replace")
        print("   " + self.out.strip().replace("\n", "\n   "))
        print("   dialogs:", self.click.seen, "launcher:", self.launcher_code, "game:", code)
        return code

    def files(self, sub="stats"):
        return sorted((self.docs / "statsgate" / sub).glob("*.gz"))

    def partials(self):
        return list((self.docs / "statsgate").glob("partial/*.partial"))


def load(path):
    s = sg.ClientStatSession()
    s.ParseFromString(gzip.decompress(Path(path).read_bytes()))
    return s


def digest(s):
    """A fingerprint of everything in the match, without blank kills and times."""
    h, blank, counts = hashlib.sha256(), 0, Counter()
    for e in s.event_stream:
        kind = e.WhichOneof("event_type")
        if kind == "unit_destroyed" and not e.unit_destroyed.killer_odf and not e.unit_destroyed.victim_odf:
            blank += 1
            continue
        counts[kind] += 1
        h.update(e.SerializeToString(deterministic=True))
    head = sg.StatHeader()
    head.CopyFrom(s.header)
    head.ClearField("start_time")
    del head.players[:]
    for p in sorted(s.header.players, key=lambda p: p.steam64):
        head.players.add().CopyFrom(p)
    for p in head.players:
        p.nickname = p.nickname.encode("ascii", "ignore").decode()
    head.author_nickname = ""
    h.update(head.SerializeToString(deterministic=True))
    return h.hexdigest()[:12], blank, dict(counts)


def fix_name(path):
    """Branches without the text fix write a file that can't be read, so repair the name here."""
    raw = gzip.decompress(Path(path).read_bytes())
    s = sg.ClientStatSession()
    try:
        s.ParseFromString(raw)
        return s, True
    except Exception:
        s.ParseFromString(raw.replace(b"J\xF6rg", b"Joerg"[:4]))
        return s, False


versions = ["208"] if OLD else ["210", "208"]
for v in versions:
    r = Run("basic", v, ["wait:30", "mission", "run:1500", "end", "pump:1500", "mission", "run:300", "end", "pump:500"], quiet=False)
    code = r.finish()
    check(f"{v} basic: game finished", code == 0 and "[game] done" in r.out, code)
    check(f"{v} basic: two result boxes and two files", r.click.seen.count("RESULT BOX") == 2 and len(r.files()) == 2, len(r.files()))
    check(f"{v} basic: the mission's own callbacks still ran", "updates 1800 kills 54 postruns 2 adds 2" in r.out)
    if v == "208":
        check("208 basic: memory after the older struct untouched", "untouched 0" not in r.out)
    if r.files():
        s, readable = fix_name(r.files()[0])
        d = digest(s)
        print(f"DIGEST {v} {d[0]} blanks={d[1]} {d[2]}")
        check(f"{v} basic: outcome saved", s.header.game_outcome == 1001, s.header.game_outcome)
        check(f"{v} basic: every tick saved", d[2].get("update_tick") == 1500)
        if SAVE:
            check(f"{v} basic: odd name is readable", readable and "Jörg [VSR]" in [p.nickname for p in s.header.players], [p.nickname for p in s.header.players])
            check(f"{v} basic: no partial files left", not r.partials())
        else:
            print("   readable without the text fix:", readable)
        if BRANCH in ("fix-blank-kills", "all-changes"):
            check(f"{v} basic: no blank kills", d[1] == 0)
        if BOX:
            check(f"{v} basic: an early click was ignored", r.click.early)
        if LAUNCH:
            check(f"{v} basic: launcher said ready", any("recorder is ready" in t for t in r.click.seen))

v = versions[0]
if LAUNCH:
    r = Run("again", v, ["wait:30", "pump:9000"])
    r.click.seen.clear()
    r.launch()
    r.finish()
    check("launcher: already running message", any("already running" in t for t in r.click.seen), r.click.seen)
    r = Run("off", v, ["wait:30", "pump:3000"], config="enable_recorder = false\n")
    r.finish()
    check("launcher: recording is off message", any("turned off" in t for t in r.click.seen), r.click.seen)
    r = Run("newbeta", "211", ["pump:5000", "modules"])
    r.finish()
    check("launcher: unsupported version, game left alone", any("2.0.211.1" in t for t in r.click.seen) and "recorder loaded 0" in r.out, r.click.seen)
    lonely = ROOT / "nodll"
    lonely.mkdir(exist_ok=True)
    shutil.copy(BUILD / "statslauncher.exe", lonely)
    r = Run("nodll", v, ["pump:4000"], launch=False)
    r.launch(app=lonely)
    r.finish()
    check("launcher: missing dll message", any("statsgate.dll is missing" in t for t in r.click.seen), r.click.seen)
    r.click = Clicker()
    r.launch()
    time.sleep(0.5)
    check("launcher: game not open message", any("isn't open" in t for t in r.click.seen), r.click.seen)
    r.click.stop = True

r = Run("shutdown", v, ["wait:30", "mission", "run:400", "cmd:stats.shutdown", "pump:1500", "restored", "modules", *([] if v == "208" and not SMALL else ["run:200"]), "end"])
code = r.finish()
check("shutdown: file saved, game went on", code == 0 and len(r.files()) == 1 and ("updates 600" in r.out or v == "208"), code)
check("shutdown: recorder unloaded", "recorder loaded 0" in r.out)
check("shutdown: mission callbacks put back", "callbacks restored 1" in r.out)
if v == "208" or True:
    r8 = Run("shutdown208", "208", ["wait:30", "mission", "run:100", "cmd:stats.shutdown", "pump:1500", "restored", "run:100", "end"])
    c8 = r8.finish()
    print("   KNOWN BUG without small-fixes: build callback cleared:", "build callback cleared 1" in r8.out, "game exit code:", c8)
    if SMALL:
        check("shutdown 208: build callback cleared", "build callback cleared 1" in r8.out and c8 == 0)

if SAVE:
    r = Run("crash", v, ["wait:30", "mission", "run:1400:50", "kill"])
    r.finish(150)
    check("crash: partial file left", len(r.partials()) == 1 and not r.files())
    r = Run("crash", v, ["wait:30", "mission", "run:50", "end"], keep=True)
    r.finish()
    rec = r.files("stats/recovered")
    check("crash: recovered next time, and the next match is fine", len(rec) == 1 and len(r.files()) == 1 and not r.partials())
    if rec:
        d = digest(load(rec[0]))
        check("crash: everything up to the last minute is there", 800 <= d[2]["update_tick"] <= 1400, d[2])

    r = Run("boxkill", v, ["wait:30", "mission", "run:1500", "end"], keep_box=True)
    r.click.box_open.wait(40)
    time.sleep(0.5)
    r.game.kill()
    r.finish()
    r = Run("boxkill", v, ["wait:30", "pump:1000"], keep=True)
    r.finish()
    rec = r.files("stats/recovered")
    d = digest(load(rec[0])) if rec else None
    check("closed at the result box: whole match recovered", d and d[2]["update_tick"] == 1500, d)

    r = Run("nofolder", v, ["wait:30", "mission", "run:50", "end"], config="enable_recorder = true\noutput_directory = \"Q:/nope\"\noutput_format = \"proto\"\n")
    r.finish()
    check("missing output folder: saved in the default folder", len(r.files()) == 1)

    good = ROOT / "readonly"
    good.mkdir(exist_ok=True)
    cfg = f'enable_recorder = true\noutput_directory = "{good.as_posix()}"\noutput_format = "proto"\n'
    user = os.environ["USERNAME"]
    docs = ROOT / "docs" / "denied"
    shutil.rmtree(docs, ignore_errors=True)
    (docs / "statsgate" / "stats").mkdir(parents=True)
    for d in (good, docs / "statsgate" / "stats"):
        subprocess.run(["icacls", str(d), "/deny", "Everyone:(OI)(CI)(WD,AD)"], capture_output=True)
    r = Run("denied", v, ["wait:30", "mission", "run:300", "end"], config=cfg, keep=True)
    r.finish()
    check("can't save: player is told, nothing lost", any("couldn't be saved" in t for t in r.click.seen) and len(r.partials()) == 1, r.click.seen)
    for d in (good, docs / "statsgate" / "stats"):
        subprocess.run(["icacls", str(d), "/remove:d", "Everyone"], capture_output=True)
    r = Run("denied", v, ["wait:30", "pump:1000"], keep=True)
    r.finish()
    rec = list(good.glob("recovered/*.gz"))
    d = load(rec[0]) if rec else None
    check("can't save: saved the next time, with the chosen result", d and d.header.game_outcome == 1001 and digest(d)[2]["update_tick"] == 300, rec)

if SMALL:
    r = Run("firstrun", v, ["wait:30", "mission", "run:50", "end"])
    r.finish()
    toml = r.docs / "statsgate" / "statsgate.toml"
    check("settings: file written on the first run", toml.exists() and "enable_recorder" in toml.read_text("utf-8"), toml.read_text("utf-8") if toml.exists() else "")
    r = Run("partconfig", v, ["wait:30", "mission", "run:50", "end"], config="enable_recorder = true\n")
    r.finish()
    check("settings: missing ones use the default", len(r.files()) == 1)
    r = Run("json", v, ["wait:30", "pump:500"], config='output_format = "json"\n')
    r.finish()
    check("settings: json warning", "json isn't supported" in r.out)
    r = Run("throw", v, ["wait:30", "mission", "run:50", "throw"])
    r.finish()
    crash = r.docs / "statsgate" / "crash.txt"
    body = crash.read_text("utf-8", "replace") if crash.exists() else ""
    print(body[:1500])
    check("crash log: written with the reason", "1.0.0" in body and len(body) > 200)

NOISE, started = True, 0
for i in range(8):
    r = Run("busy", v, ["wait:6", "mission", "run:50", "end"])
    started += r.finish(30) == 0 and len(r.files()) == 1
print(f"BUSY {BRANCH}: started and recorded {started} of 8 times while the game was busy")
if ALL:
    check("busy game: started every time", started == 8, started)

for name, data in shots.items():
    print(f"SHOT {name} {data}")
bad = [n for n, ok in results if not ok]
print(f"\nRESULT {BRANCH}: {len(results) - len(bad)} of {len(results)} passed", bad)
sys.exit(bool(bad) and BRANCH not in ("main", "magnet-weapons"))
