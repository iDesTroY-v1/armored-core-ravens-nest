"""Puts the download together (run by us, on Linux): python3 pack.py WINBUILD LLVM_ZIP LLVM_LINUX PYTHON_DIR WHEELS OUT
WINBUILD: a finished CMake build with llvm-mingw. No file made from a game's disc goes in: the
folders copied from are listed one by one, and the result is searched at the end."""
import re, shutil, subprocess, sys, zipfile, tarfile, os
from pathlib import Path

wb, llvm_zip, llvm, pydir, wheels, out = map(Path, sys.argv[1:7])
ra = Path(__file__).resolve().parent.parent
NAME = "Armored Core Gen 1 Trilogy"
shutil.rmtree(out, ignore_errors=True)
sysd = out / "system"; b = sysd / "builder"; comp = sysd / "compiler"
for d in (out / "game", b / "link", b / "tools/recomp", b / "src/runtime", comp, sysd / "python/packages", sysd / "licenses"): d.mkdir(parents=True)

# ---- our part, compiled
objs = {"main.o": "CMakeFiles/player.dir/src/main.c.obj", "menu.o": "CMakeFiles/player.dir/src/menu.cpp.obj",
        "setup.o": "CMakeFiles/player.dir/src/setup.cpp.obj", "icon.o": "CMakeFiles/player.dir/res/trilogy.rc.res",
        "libruntime.a": "libruntime.a", "libSDL3.a": "_deps/sdl3-build/libSDL3.a", "libimgui.a": "libimgui.a"}
for n, src in objs.items(): shutil.copy(wb / src, b / "link" / n)
SYS = "-lm -lkernel32 -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 -lversion -luuid -ladvapi32 -lsetupapi -lshell32 -ldinput8 -lwinspool -lcomdlg32"
link = f"-mwindows -static -s main.o menu.o setup.o icon.o libruntime.a libSDL3.a libimgui.a libSDL3.a GAMES libruntime.a libSDL3.a {SYS}"
(b / "link/link.txt").write_text(link + "\n")
for h in ("recomp.h", "game.h", "hooks.h"): shutil.copy(ra / "src/runtime" / h, b / "src/runtime")

# ---- the exe without a game; what the linker reads for it is what the compiler folder needs
import tempfile
tmp = Path(tempfile.mkdtemp())
(tmp / "none.c").write_text('#include "game.h"\nconst GameInfo *const recomp_games[1] = {0};\nconst unsigned recomp_game_count = 0;\n')
cc = str(llvm / "bin/x86_64-w64-mingw32-clang")
subprocess.run([cc, "-O3", "-I", str(ra / "src/runtime"), "-c", str(tmp / "none.c"), "-o", str(tmp / "none.o")], check=True)
args = link.replace("GAMES", str(tmp / "none.o")).split()
r = subprocess.run([cc + "++", *args, "-Wl,--verbose", "-o", str(out / f"{NAME}.exe")], cwd=b / "link", check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
used = {Path(m).resolve() for m in re.findall(r"(/\S+?\.(?:a|o))(?=[\s:(]|$)", r.stdout, re.M)}
used = {u.relative_to(llvm.resolve()) for u in used if llvm.resolve() in u.parents}
# the linker names only archives it took something from; the driver asks for these by name
lib = Path("x86_64-w64-mingw32/lib")
asked = re.findall(r"-l(\S+)", SYS) + ["mingw32", "moldname", "mingwex", "msvcrt", "ucrt", "ucrtbase", "pthread", "winpthread", "c++", "unwind", "c++abi", "ucrtapp"]
for a in asked:
    if (llvm / lib / f"lib{a}.a").exists(): used.add(lib / f"lib{a}.a")
for o in ("crt2.o", "crt2u.o", "crtbegin.o", "crtend.o"):
    if (llvm / lib / o).exists(): used.add(lib / o)
inc = set()
for std in ("",):
    d = subprocess.run([cc, "-M", "-I", str(ra / "src/runtime"), str(tmp / "none.c"), "-include", "recomp.h"], check=True, stdout=subprocess.PIPE, text=True).stdout
    for m in d.replace("\\\n", " ").split():
        p = Path(m).resolve()
        if llvm.resolve() in p.parents: inc.add(p)
keep = {str(u) for u in used}
z = zipfile.ZipFile(llvm_zip)
top = z.namelist()[0].split("/")[0]
have = {n[len(top) + 1:]: n for n in z.namelist()}
want = set()
BIN = r"bin/(clang(\+\+)?(-\d+)?\.exe|ld\.lld\.exe|llvm-ar\.exe|libLLVM-\d+\.dll|libclang-cpp\.dll|libc\+\+\.dll|libunwind\.dll|libwinpthread-1\.dll|.*\.cfg)$"
names = {Path(i).name for i in inc}
for n in have:
    if n.endswith("/"): continue
    if re.match(BIN, n): want.add(n)
    elif n in keep: want.add(n)
    elif re.match(r"lib/clang/\d+/include/[^/]+\.h$", n) and (Path(n).name in names or Path(n).name.startswith("__std")): want.add(n)
    elif re.match(r"lib/clang/\d+/lib/windows/.*builtins-x86_64\.a$", n): want.add(n)
    elif re.match(r"((x86_64|generic)-w64-mingw32/)?include/[^/]+\.h$", n) and Path(n).name in names: want.add(n)
missing = keep - set(have)
print("compiler files:", len(want), "not in the zip:", sorted(missing))
for n in sorted(want):
    p = comp / n; p.parent.mkdir(parents=True, exist_ok=True); p.write_bytes(z.read(have[n]))
(sysd / "licenses/LLVM.txt").write_bytes(z.read(have["LICENSE.TXT"]))

# ---- Python and the packages
for f in pydir.iterdir():
    if f.name in ("LICENSE.txt",): shutil.copy(f, sysd / "licenses/Python.txt")
    elif f.is_file() and f.name not in ("_sqlite3.pyd", "sqlite3.dll", ".installed", "python.cat", "winsound.pyd", "libssl-3.dll", "_ssl.pyd"): shutil.copy(f, sysd / "python" / f.name)
(sysd / "python/python313._pth").write_text("python313.zip\n.\npackages\n..\\builder\n..\\builder\\tools\n")
pk = sysd / "python/packages"
for w in sorted(wheels.iterdir()):
    if w.suffix == ".whl":
        with zipfile.ZipFile(w) as wz: wz.extractall(pk)
    else:
        with tarfile.open(w) as t:
            for m in t.getmembers():
                parts = Path(m.name).parts
                if len(parts) > 1 and parts[1] in ("intervaltree", "pylibyaml.py", "pylibyaml", "src") and m.isfile() and m.name.endswith(".py"):
                    rel = Path(*parts[2:]) if parts[1] == "src" else Path(*parts[1:])
                    q = pk / rel; q.parent.mkdir(parents=True, exist_ok=True); q.write_bytes(t.extractfile(m).read())
for d in pk.rglob("*"):
    if d.is_dir() and d.name in ("tests", "test", "__pycache__"): shutil.rmtree(d, ignore_errors=True)
for d in pk.glob("*.dist-info"):
    for f in d.rglob("*"):
        if f.is_file() and re.match(r"(LICEN[SC]E|COPYING)", f.name, re.I): shutil.copy(f, sysd / "licenses" / (d.name.split("-")[0] + "-" + f.name))
# (dist-info stays: splat asks for versions)

# ---- the builder
for f in ("build.py", "art.py"): shutil.copy(ra / "download" / f, b)
for f in ("disc.py", "tarc.py", "make_scene_configs.py", "recompile.py", "recomp/recomp.py"): shutil.copy(ra / "tools" / f, b / "tools" / f)
for disc in ("ac1-us", "ac1-eu", "acpp-us", "moa-us"):
    d = b / "config" / disc; d.mkdir(parents=True)
    for f in (ra / "config" / disc).iterdir():
        if f.is_file(): shutil.copy(f, d)
version = subprocess.run("cat $(find . -type f | sort) | sha1sum", shell=True, cwd=b, stdout=subprocess.PIPE, text=True).stdout[:12]
(b / "version.txt").write_text(f"1.0 {version}\n")
shutil.copy(ra / "LICENSE", sysd / "licenses/Re-Armored Core.txt")
for n, src in (("SDL.txt", wb / "_deps/sdl3-src/LICENSE.txt"), ("Dear ImGui.txt", wb / "_deps/imgui-src/LICENSE.txt")): shutil.copy(src, sysd / "licenses" / n)
(out / "game/Put your discs here.txt").write_text((ra / "download/Put your discs here.txt").read_text(), newline="\r\n")
(out / "READ ME.txt").write_text((ra / "download/READ ME.txt").read_text(), newline="\r\n")
