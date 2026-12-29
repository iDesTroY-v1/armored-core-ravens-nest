"""Makes the games from the player's own discs. Started by the program at its first start
(src/setup.cpp), which shows what is printed here: "P part text" (0..1), "E what is wrong", "D" done.

For every disc in game/ that we know: read its code (tools/disc.py, tarc.py), split it into
functions (splat), translate those to C (tools/recompile.py) and compile that with the small
compiler next to this file's folder. Our own part (link/) is compiled already; the last step
links both into system/Trilogy.exe. Finished work is kept in system/builder/games, so a start
that was broken off goes on, and a disc added later only costs its own time.
"""
import hashlib, concurrent.futures as cf
import os
import re
import shutil
import subprocess
import sys
import time
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent          # system/builder
SYSTEM = HERE.parent
ROOT = SYSTEM.parent
WIN = os.name == "nt"
BIN = SYSTEM / "compiler" / "bin"
EXE = ".exe" if WIN else ""
CC, CXX, AR = (str(BIN / (n + EXE)) for n in ("clang", "clang++", "llvm-ar"))
FLAGS = ["-O3", "-DNDEBUG", "-std=gnu11", "-fno-strict-aliasing", "-w"]
NAMES = {"ac1-us": "Armored Core", "ac1-eu": "Armored Core (Europe)", "acpp-us": "Project Phantasma", "moa-us": "Master of Arena"}
PY = [str(Path(sys.executable).with_name("python.exe")) if WIN else sys.executable, "-I"]
JOBS = max(1, os.cpu_count() or 1)
HIDE = {"creationflags": 0x08000000} if WIN else {}      # no console windows

sys.path.insert(0, str(HERE / "tools"))
LOG = None


class Problem(Exception):
    """Something the player can do something about."""


def say(kind, text=""):
    try:
        sys.stdout.write(f"{kind} {text}".rstrip() + "\n")
        sys.stdout.flush()
    except OSError:                                      # the window was closed
        os._exit(1)


def log(text):
    LOG.write(text.rstrip() + "\n")
    LOG.flush()


def run(cmd, cwd=HERE):
    r = subprocess.run([str(c) for c in cmd], cwd=str(cwd), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, **HIDE)
    if r.returncode:
        log("FAILED (%d): %s\n%s" % (r.returncode, " ".join(map(str, cmd)), r.stdout.decode("utf-8", "replace")[-6000:]))
        raise RuntimeError(f"{Path(str(cmd[0])).name} stopped with {r.returncode}")
    return r.stdout.decode("utf-8", "replace")


class Bar:
    """The whole way as steps with weights (about seconds on one core, or of waiting)."""
    def __init__(self):
        self.total = 1.0
        self.gone = 0.0
        self.text = ""

    def show(self, text=None):
        if text:
            self.text = text
        say("P", "%.4f %s" % (min(self.gone / self.total, 0.999), self.text))

    def add(self, w):
        self.gone += w
        self.show()


bar = Bar()
W_READ, W_SPLIT, W_TRANSLATE, W_COMPILE, W_LINK, W_ART = 4.0, 60.0, 14.0, 300.0, 6.0, 8.0


def known_discs():
    out = {}
    for g in sorted(HERE.glob("config/*/game.txt")):
        text = g.read_text(encoding="utf-8")
        out[g.parent.name] = {k: m.group(1) for k in ("volume", "exe", "exe2") if (m := re.search(rf"^{k}\s+(\S+)", text, re.M))}
    return out


def find_discs():
    """{disc: cue}: every supported disc in game/ (disc 1 where a game has two)."""
    import disc as discs
    found, bad = {}, []
    game = ROOT / "game"
    for cue in sorted(game.glob("*.cue")) + sorted(game.glob("*/*.cue")):
        try:
            d = discs.Disc(str(cue))
            files = {e.path.upper().split(";")[0] for e in d.walk()}
        except (SystemExit, Exception) as e:
            log(f"{cue.name}: {e}")
            bad.append(cue.name)
            continue
        for name, k in known_discs().items():
            if k.get("exe", "?").upper() in files:
                found.setdefault(name, cue)
                log(f"{cue.name}: {name}")
                break
        else:
            log(f"{cue.name}: not one of ours, or a second disc")
    if not found:
        if bad:
            raise Problem("%s could not be read. A .cue needs its .bin next to it." % bad[0])
        raise Problem("None of the discs in the game folder is one of these three games.")
    return found


def pool(items, work, weight):
    """work(item) for all, some at a time; the first failure stops it."""
    items = list(items)
    if not items:
        bar.add(weight)
        return
    with cf.ThreadPoolExecutor(JOBS) as ex:
        todo = [ex.submit(work, i) for i in items]
        try:
            for f in cf.as_completed(todo):
                f.result()
                bar.add(weight / len(items))
        except BaseException:
            for f in todo:
                f.cancel()
            raise


def stamp_of(name):
    """What a game's translation and compiling depend on. The rest of the program can change
    in an update without the games being made again: they are only linked."""
    h = hashlib.sha1()
    h.update(b"1")      # raise when this file makes the games differently
    files = [*(HERE / "config" / name).glob("*.*"), *(HERE / "tools").rglob("*.py"), *(HERE / "src/runtime").glob("*.h")]
    for f in sorted(files):
        h.update(f.name.encode() + b"\0" + f.read_bytes())
    return h.hexdigest()


def make_game(name, cue, stamp):
    label, py = NAMES.get(name, name), PY
    build, code, obj = HERE / "build" / name, HERE / "src" / "recomp" / "generated" / name, HERE / "obj" / name
    t = time.time()
    translated = obj / "translated.txt"
    if not (translated.exists() and translated.read_text() == stamp and code.exists()):
        for d in (build, code, obj):
            shutil.rmtree(d, ignore_errors=True)
        obj.mkdir(parents=True)
        bar.show(f"{label}: reading the disc")
        run(py + ["tools/disc.py", "extract", cue, f"build/{name}/disc", "GG/COM/FDAT.T"])
        for exe in (known_discs()[name][k] for k in ("exe",)):
            run(py + ["tools/disc.py", "extract", cue, f"build/{name}/disc", exe])
        run(py + ["tools/tarc.py", "extract", f"build/{name}/disc/GG/COM/FDAT.T", f"build/{name}/fdat"])
        run(py + ["tools/make_scene_configs.py", f"build/{name}/fdat", f"config/{name}/scene"])
        bar.add(W_READ)
        bar.show(f"{label}: finding the functions")
        cfg = HERE / "config" / name
        yaml = [cfg / "main.yaml"] + sorted(cfg.glob("engine20*.yaml")) + sorted(cfg.glob("scene/*.yaml"))
        pool(yaml, lambda y: run(py + ["-m", "splat", "split", y]), W_SPLIT)
        bar.show(f"{label}: translating")
        run(py + ["tools/recompile.py", name])
        bar.add(W_TRANSLATE)
        translated.write_text(stamp)
    else:
        bar.add(W_READ + W_SPLIT + W_TRANSLATE)
    bar.show(f"{label}: building")

    def compile_one(c):
        o = obj / (c.stem + ".o")
        if o.exists():
            return
        part = o.with_suffix(".part")
        run([CC, *FLAGS, "-I", HERE / "src" / "runtime", "-I", code, "-c", c, "-o", part])
        part.replace(o)

    files = sorted(code.glob("*.c"), key=lambda c: -c.stat().st_size)
    pool(files, compile_one, W_COMPILE)
    lib = HERE / "games" / f"{name}.a"
    lib.unlink(missing_ok=True)
    rsp = obj / "files.txt"
    rsp.write_text("\n".join('"%s"' % (obj / (c.stem + ".o")).as_posix() for c in files), encoding="utf-8")
    run([AR, "qcs", lib, f"@{rsp}"])
    lib.with_suffix(".ok").write_text(stamp)
    for d in (build, code, obj):                        # what the disc's code looked like in between
        shutil.rmtree(d, ignore_errors=True)
    log("%s ready after %d s" % (name, time.time() - t))


def link(names):
    bar.show("Putting everything together")
    ns = [n.replace("-", "_") for n in names]
    c = HERE / "games" / "games.c"
    c.write_text('#include "game.h"\n' + "".join(f"extern const GameInfo game_{n};\n" for n in ns) +
                 "const GameInfo *const recomp_games[] = {" + "".join(f"&game_{n}, " for n in ns) + "};\n" +
                 f"const unsigned recomp_game_count = {len(ns)};\n", encoding="utf-8")
    o = c.with_suffix(".o")
    run([CC, *FLAGS, "-I", HERE / "src" / "runtime", "-c", c, "-o", o])
    args = (HERE / "link" / "link.txt").read_text(encoding="utf-8").split()
    libs = [HERE / "games" / f"{n}.a" for n in names]
    out, new = SYSTEM / ("Trilogy" + EXE), SYSTEM / ("Trilogy-new" + EXE)
    run([CXX, *[a for a in args if a != "GAMES" ][:args.index("GAMES")], o, *libs, *args[args.index("GAMES") + 1:], "-o", new], cwd=HERE / "link")
    for wait in range(20):                              # the game may just be closing
        try:
            new.replace(out)
            break
        except PermissionError:
            time.sleep(0.5)
    else:
        raise Problem("Armored Core is still running. Close it and try again.")
    bar.add(W_LINK)


def main():
    if shutil.disk_usage(ROOT).free < 2_000_000_000:
        raise Problem("Less than 2 GB is free on this drive.")
    try:
        (HERE / "games").mkdir(exist_ok=True)
        (HERE / "games" / "try.txt").write_text("")
    except OSError:
        raise Problem("This folder can't be written to. Move the whole folder somewhere else, such as Documents.")
    bar.show("Looking at your discs")
    found = find_discs()
    names = [n for n in found if not (HERE / "games" / f"{n}.ok").exists() or (HERE / "games" / f"{n}.ok").read_text() != stamp_of(n)]
    drawn, style = SYSTEM / "art" / "made.txt", hashlib.sha1((HERE / "art.py").read_bytes()).hexdigest()
    new_style = not drawn.exists() or drawn.read_text() != style            # an update draws them differently
    arts = [n for n in found if new_style or not (SYSTEM / "art" / f"{n}.png").exists()]
    bar.total = len(names) * (W_READ + W_SPLIT + W_TRANSLATE + W_COMPILE) + W_LINK + W_ART * len(arts)
    for n in names:
        make_game(n, found[n], stamp_of(n))
    link(sorted(found))
    if arts:
        try:
            import art
            bar.show("Making the pictures for the menu")

            def one(n):
                art.make(n, found[n], SYSTEM / ("Trilogy" + EXE), SYSTEM / "art", HERE / "shots" / n, HIDE)
                bar.add(W_ART)
            with cf.ThreadPoolExecutor(len(arts)) as ex:
                list(ex.map(one, arts))
            drawn.write_text(style)
        except Exception:                               # nice to have, no more
            log(traceback.format_exc())
        shutil.rmtree(HERE / "shots", ignore_errors=True)
    say("D")


if __name__ == "__main__":
    (ROOT / "Saves").mkdir(exist_ok=True)
    LOG = open(ROOT / "Saves" / "setup.log", "w", encoding="utf-8", errors="replace")
    log("%s, %d processors, %s" % (time.strftime("%Y-%m-%d %H:%M"), JOBS, sys.version.split()[0]))
    try:
        main()
    except Problem as e:
        log(str(e))
        say("E", str(e))
        sys.exit(1)
    except Exception:
        log(traceback.format_exc())
        say("E", "Something went wrong. Saves\\setup.log says what.")
        sys.exit(1)
