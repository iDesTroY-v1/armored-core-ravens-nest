#!/usr/bin/env python3
"""Builds the Android app: one .apk without any game in it. The app makes the games' code on the
device, from the player's own discs (src/translate).

Double-click "Build Android app.cmd", or: .venv\\Scripts\\python.exe -I tools\\build_android.py

Needs no Android Studio. The first run downloads, from Google and Microsoft, exactly what is
used here (about 1 GB; 4 GB unpacked) into %LOCALAPPDATA%\\AC Android tools, a folder of its own
that can be deleted at any time:
  - Android NDK          the C compiler for Android
  - Android build tools  packing and signing
  - Android platform     what Java code is compiled against
  - Microsoft OpenJDK    the Java compiler
Then: C code -> libmain.so (CMake, as on Windows), android/java and SDL's own Java -> classes.dex,
android/res and the manifest -> all packed into one signed .apk.
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import textwrap
import time
import urllib.error
import urllib.request
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build" / "android"
NAME = "Armored Core Gen 1 Trilogy"
VERSION = "1.0"
WIN = os.name == "nt"
EXE = ".exe" if WIN else ""

GOOGLE = "https://dl.google.com/android/repository/"
PACKAGES = {                     # what the script uses -> its name in Google's list
    "ndk": "ndk;28.2.13676358",
    "build-tools": "build-tools;35.0.0",
    "platform": "platforms;android-35",
}
JDK = "https://aka.ms/download-jdk/microsoft-jdk-17-windows-x64.zip"
MIN_API, TARGET_API = 30, 35     # Android 11 and up


class Stop(Exception):
    """The build cannot go on; the text says why."""


def step(text):
    print(f"\n== {text}", flush=True)


def run(*cmd, quiet=False, **kw):
    cmd = [str(c) for c in cmd]
    if quiet:
        r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", **kw)
        if r.returncode:
            print(r.stdout)
    else:
        r = subprocess.run(cmd, **kw)
    if r.returncode:
        raise Stop(f"{Path(cmd[0]).name} failed (code {r.returncode}); the lines above say why.")


# ---- downloads -----------------------------------------------------------------------------

def fetch(url, to=None):
    """The contents of url, or with `to` a file: downloaded with a progress line, resumed after a break."""
    if to is None:
        with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "ac-trilogy-build"}), timeout=60) as r:
            return r.read()
    part = to.with_name(to.name + ".part")
    part.unlink(missing_ok=True)
    for attempt in range(6):
        have = part.stat().st_size if part.exists() else 0
        head = {"User-Agent": "ac-trilogy-build"}
        if have:
            head["Range"] = f"bytes={have}-"
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers=head), timeout=60) as r:
                if have and r.status != 206:
                    have = 0                           # it starts again from the beginning
                total = have + int(r.headers.get("Content-Length") or 0)
                shown = 0.0
                with open(part, "ab" if have else "wb") as f:
                    while chunk := r.read(1 << 20):
                        f.write(chunk)
                        have += len(chunk)
                        if time.monotonic() - shown > 0.5:
                            shown = time.monotonic()
                            print(f"\r   {have >> 20} of {total >> 20} MB   ", end="", flush=True)
            if total and have < total:
                raise ConnectionError("the download ended early")
            print(f"\r   {have >> 20} MB            ")
            part.replace(to)
            return None
        except (OSError, urllib.error.URLError) as e:
            if isinstance(e, urllib.error.HTTPError) and e.code in (403, 404):
                raise Stop(f"{url} is not there (code {e.code}).") from e
            print(f"\n   interrupted ({e}); trying again")
            time.sleep(3 * (attempt + 1))
    raise Stop(f"Could not download {url}. Check the internet connection and run this again.")


def digest(path, kind):
    h = hashlib.new(kind)
    with open(path, "rb") as f:
        while chunk := f.read(1 << 20):
            h.update(chunk)
    return h.hexdigest()


def unpack(archive, to):
    """Unpack an archive whose contents are in one folder as the folder `to`."""
    tmp = to.with_name(to.name + ".new")
    shutil.rmtree(tmp, ignore_errors=True)
    print("   unpacking (this can take a few minutes)", flush=True)
    with zipfile.ZipFile(archive) as z:
        z.extractall(tmp)
    inside = list(tmp.iterdir())
    top = inside[0] if len(inside) == 1 and inside[0].is_dir() else tmp
    shutil.rmtree(to, ignore_errors=True)
    for attempt in range(10):          # a virus scanner may still be reading the new files
        try:
            top.rename(to)
            break
        except PermissionError:
            if attempt == 9:
                raise
            time.sleep(2)
    shutil.rmtree(tmp, ignore_errors=True)
    archive.unlink()


def tag(e):
    return e.tag.rsplit("}", 1)[-1]


def child(e, name):
    return next((c for c in e if tag(c) == name), None)


def read_list(xml):
    """Google's list: the packages by name, and the licence texts."""
    root = ET.fromstring(xml)
    packages, licences = {}, {}
    for e in root:
        if tag(e) == "license":
            licences[e.get("id")] = (e.text or "").strip()
        elif tag(e) == "remotePackage":
            packages[e.get("path")] = e
    return packages, licences


def archive_of(package, host="windows"):
    """(address, size, kind of checksum, checksum) of the package's file for this system."""
    for a in child(package, "archives"):
        os_ = child(a, "host-os")
        if os_ is not None and os_.text.strip() != host:
            continue
        c = child(a, "complete")
        if c is None:
            continue
        s = child(c, "checksum")
        url = child(c, "url").text.strip()
        return (url if "://" in url else GOOGLE + url), int(child(c, "size").text), s.get("type", "sha1").replace("-", ""), s.text.strip()
    raise Stop(f"Google's list has no Windows file for {package.get('path')}.")


def agree(texts, base):
    """Google's licence is the player's to accept, not this script's: show it and ask, once."""
    known = base / "licence accepted.txt"
    mark = hashlib.sha256("\n".join(texts).encode()).hexdigest()
    if known.exists() and mark in known.read_text(encoding="utf-8"):
        return
    step("Google's licence for these tools")
    for t in texts:
        for line in t.splitlines():
            print(textwrap.fill(line, 100) if line.strip() else "")
    print("\n" + "-" * 78)
    print("That was Google's licence. It is about Google's tools, not about your games.")
    if input("Do you accept it? Type yes and press Enter: ").strip().lower() not in ("yes", "y"):
        raise Stop("Nothing was downloaded: the tools need that licence accepted.")
    known.write_text(f"{time.strftime('%Y-%m-%d %H:%M')} {mark}\n", encoding="utf-8")


def get_tools(base):
    """Download what is missing; returns where each tool is."""
    base.mkdir(parents=True, exist_ok=True)
    where = {k: base / v.replace(";", "-") for k, v in PACKAGES.items()}
    jdk = base / "jdk-17"
    missing = [k for k in PACKAGES if not where[k].is_dir()]
    if missing:
        step("Getting Google's Android tools")
        packages, licences = read_list(fetch(GOOGLE + "repository2-3.xml"))
        todo, texts = [], []
        for k in missing:
            p = packages.get(PACKAGES[k])
            if p is None:
                raise Stop(f"Google no longer offers {PACKAGES[k]}.")
            todo.append((k, *archive_of(p)))
            ref = child(p, "uses-license")
            text = licences.get(ref.get("ref"), "") if ref is not None else ""
            if text and text not in texts:
                texts.append(text)
        need = sum(t[2] for t in todo)
        free = shutil.disk_usage(base).free
        if free < need * 5:
            raise Stop(f"Not enough room on {base.anchor}: about {need * 5 >> 30} GB free is needed, there is {free >> 30} GB.")
        agree(texts, base)
        for k, url, size, kind, checksum in todo:
            print(f"\n{PACKAGES[k]} ({size >> 20} MB)")
            file = base / url.rsplit("/", 1)[-1]
            fetch(url, file)
            if digest(file, kind) != checksum.lower():
                file.unlink()
                raise Stop("The download was damaged. Run this again.")
            unpack(file, where[k])
    if not jdk.is_dir():
        step("Getting the Java compiler (Microsoft OpenJDK 17)")
        file = base / "jdk.zip"
        fetch(JDK, file)
        expected = fetch(JDK + ".sha256sum.txt").decode("utf-8-sig", "replace").split()[0].lower()
        if digest(file, "sha256") != expected:
            file.unlink()
            raise Stop("The download was damaged. Run this again.")
        unpack(file, jdk)
    return where["ndk"], where["build-tools"], where["platform"] / "android.jar", jdk / "bin"


def python_tools():
    """CMake and Ninja from the project's own Python packages."""
    scripts = Path(sys.executable).parent
    cmake, ninja = scripts / f"cmake{EXE}", scripts / f"ninja{EXE}"
    if not (cmake.exists() and ninja.exists()):
        step("Getting CMake and Ninja")
        run(sys.executable, "-m", "pip", "install", "-q", "--disable-pip-version-check", "cmake>=3.25,<4", "ninja")
    return cmake, ninja


# ---- building ------------------------------------------------------------------------------

def build_libraries(cmake, ninja, ndk):
    step("Compiling the app (the longest step, a few minutes the first time)")
    toolchain = ndk / "build" / "cmake" / "android.toolchain.cmake"
    run(cmake, "-S", ROOT, "-B", BUILD / "c", "-G", "Ninja", f"-DCMAKE_MAKE_PROGRAM={ninja.as_posix()}",
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain.as_posix()}", "-DANDROID_ABI=arm64-v8a", f"-DANDROID_PLATFORM=android-{MIN_API}",
        "-DANDROID_STL=c++_static", "-DCMAKE_BUILD_TYPE=Release", "-DACRECOMP_TRANSLATE=ON", quiet=True)
    run(ninja, "-C", BUILD / "c", "main", "SDL3-shared")
    libs = BUILD / "lib"
    shutil.rmtree(libs, ignore_errors=True)
    libs.mkdir(parents=True)
    strip = next((ndk / "toolchains" / "llvm" / "prebuilt").glob(f"*/bin/llvm-strip{EXE}"))
    out = []
    for name in ("libSDL3.so", "libmain.so"):
        built = [p for p in (BUILD / "c").rglob(name) if p.is_file()]
        if not built:
            raise Stop(f"{name} was not built.")
        run(strip, "--strip-unneeded", "-o", libs / name, built[0].resolve())
        out.append(libs / name)
    return out


def sdl_java():
    cache = (BUILD / "c" / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace")
    m = re.search(r"^SDL3_SOURCE_DIR:\w+=(.+)$", cache, re.M)
    java = Path(m.group(1).strip()) / "android-project" / "app" / "src" / "main" / "java" if m else None
    if not java or not java.is_dir():
        raise Stop("SDL's Java code was not found next to its source.")
    return java


def to_dex(java, tools, classes, android_jar, out):
    """Compiled Java -> Android's own format."""
    jar = BUILD / "classes.jar"
    with zipfile.ZipFile(jar, "w") as z:
        for p in sorted(classes.rglob("*.class")):
            z.write(p, p.relative_to(classes).as_posix())
    run(java, "-cp", tools / "lib" / "d8.jar", "com.android.tools.r8.D8", "--release", "--min-api", MIN_API,
        "--lib", android_jar, "--output", out, jar)


def build_java(bin_, tools, android_jar):
    step("Compiling the Java part")
    classes, dex = BUILD / "classes", BUILD / "dex"
    for d in (classes, dex):
        shutil.rmtree(d, ignore_errors=True)
        d.mkdir(parents=True)
    sources = sorted((ROOT / "android" / "java").rglob("*.java")) + sorted(sdl_java().rglob("*.java"))
    listing = BUILD / "java.txt"      # paths with spaces go into the list in quotes, with / in them
    listing.write_text("\n".join(f'"{p.as_posix()}"' for p in sources), encoding="utf-8")
    run(bin_ / f"javac{EXE}", "-encoding", "UTF-8", "-nowarn", "-Xlint:-options", "-source", "8", "-target", "8",
        "-bootclasspath", android_jar, "-d", classes, f"@{listing}", quiet=True)
    to_dex(bin_ / f"java{EXE}", tools, classes, android_jar, dex)
    return dex / "classes.dex"


def pack(bin_, tools, android_jar, dex, libs, key, out):
    step("Packing and signing the app")
    res, base = BUILD / "res.zip", BUILD / "base.apk"
    now = time.localtime()
    code = (now.tm_year - 2020) * 100_000_000 + int(time.strftime("%m%d%H%M", now))   # each build counts as newer
    run(tools / f"aapt2{EXE}", "compile", "--dir", ROOT / "android" / "res", "-o", res)
    run(tools / f"aapt2{EXE}", "link", "-o", base, "-I", android_jar, "--manifest", ROOT / "android" / "AndroidManifest.xml",
        "--min-sdk-version", MIN_API, "--target-sdk-version", TARGET_API, "--version-code", code,
        "--version-name", VERSION, res)
    with zipfile.ZipFile(base, "a", zipfile.ZIP_DEFLATED) as z:
        z.write(dex, "classes.dex")
        z.write(ROOT / "android" / "assets" / "licenses.txt", "assets/licenses.txt")
        for lib in libs:
            z.write(lib, f"lib/arm64-v8a/{lib.name}")
    aligned = BUILD / "aligned.apk"
    run(tools / f"zipalign{EXE}", "-f", "4", base, aligned)
    if not key.exists():       # one's own key: an update must be signed with the same one
        run(bin_ / f"keytool{EXE}", "-genkeypair", "-keystore", key, "-storetype", "PKCS12", "-storepass", "android",
            "-alias", "own", "-keyalg", "RSA", "-keysize", "2048", "-validity", "20000", "-dname", "CN=Own build", quiet=True)
    out.parent.mkdir(parents=True, exist_ok=True)
    signed = BUILD / "signed.apk"
    signer = tools / "lib" / "apksigner.jar"
    run(bin_ / f"java{EXE}", "-jar", signer, "sign", "--ks", key, "--ks-pass", "pass:android", "--min-sdk-version", MIN_API,
        "--out", signed, aligned)
    run(bin_ / f"java{EXE}", "-jar", signer, "verify", "--min-sdk-version", MIN_API, signed)
    shutil.copyfile(signed, out)


def main():
    ap = argparse.ArgumentParser(description="Build the Android app.")
    ap.add_argument("--tools", type=Path, help="where the downloaded tools go")
    a = ap.parse_args()
    sys.stdout.reconfigure(errors="replace")      # a console without some of the letters
    sys.stderr.reconfigure(errors="replace")
    if not WIN:
        raise Stop("This script is for Windows: it downloads the Windows tools.")
    base = a.tools or Path(os.environ.get("LOCALAPPDATA", str(Path.home()))) / "AC Android tools"
    cmake, ninja = python_tools()
    ndk, tools, android_jar, bin_ = get_tools(base)
    libs = build_libraries(cmake, ninja, ndk)
    dex = build_java(bin_, tools, android_jar)
    beside = ROOT.parent / NAME               # the play folder, when the projects folder has one
    out = (ROOT.parent if beside.is_dir() else ROOT) / "Android app" / f"{NAME}.apk"
    pack(bin_, tools, android_jar, dex, libs, base / "signing key.p12", out)
    print(f"\nDone: {out}  ({out.stat().st_size >> 20} MB)")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Stop as e:
        print(f"\n{e}", file=sys.stderr)
        sys.exit(1)
    except KeyboardInterrupt:
        sys.exit("\nStopped.")
