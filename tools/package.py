# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. See LICENSE and NOTICE.md.
# Makes the download and checks it (the same file in the FPS Unlocks for Elden Ring and for Dark Souls III):
#   python -I tools/package.py               runs "build.bat release" and makes build/release/<name>-v<version>.zip
#   python -I tools/package.py --check ZIP   checks one that is there and leaves it
# Exit 0: nothing found. Exit 1: every finding on a line of its own, and the new zip is deleted.
#
#   * the zip holds the files it should and no other, their folders written with "/" (for Linux and the Steam Deck);
#   * the binaries are a release build (no text that only a test build has) of standalone/version.h's version, and the INI
#     has no [Diagnostics] and no test key;
#   * the README names every key of the INI, with the default the INI gives it;
#   * nothing personal is in any file: this PC's user and computer name, a path of a user's folder or of another drive,
#     a Steam id, an e-mail address (the names come from the PC that builds, so none is written here);
#   * the texts keep the project's rules: no emojis, no "what's new", other mods under the names the project uses.
import os
import re
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
with open(os.path.join(ROOT, "standalone", "version.h"), encoding="utf-8") as f:
    GAME, VERSION = re.search(r'define (ER|DS3)_FPS_UNLOCK_VERSION "([0-9.]+)"', f.read()).groups()
NAME = GAME + "-FPS-Unlock"
if GAME == "ER":
    BINARIES = ["ER-FPS-Unlock.exe", "ER-FPS-Unlock-" + "Seam" + "less.exe", "FPSUnlock/er_fps_unlock.dll"]
    INI = "FPSUnlock/ER-FPS-Unlock.ini"
    SCRIPTS = {"launch_elden_ring.sh": "linux/launch_elden_ring.sh"}  # for Linux and the Steam Deck
else:
    BINARIES = ["dinput8.dll"]
    INI = "DS3-FPS-Unlock.ini"
    SCRIPTS = {}
PAPERS = {"README.md": "README.md", "NOTICE.md": "NOTICE.md", "LICENSE.txt": "LICENSE",
          "FPS-Unlock-LICENSE.txt": "src/common/LICENSE",
          "dearxan-LICENSE-MIT.txt": "third_party/dearxan/LICENSE-MIT",
          "dearxan-LICENSE-APACHE.txt": "third_party/dearxan/LICENSE-APACHE",
          "dearxan-THIRD-PARTY.txt": "third_party/dearxan/THIRD-PARTY.txt",
          "SafetyHook-LICENSE.txt": "third_party/safetyhook/LICENSE",
          "Zydis-LICENSE.txt": "third_party/zydis/LICENSE",
          "Zycore-LICENSE.txt": "third_party/zydis/LICENSE-zycore"}
OURS = [INI, "README.md", "NOTICE.md"]
# Texts that only a test build has: its line in the log, its remote control's file, the tests' achievement guard.
TEST_ONLY = ["(diagnostics build)", "fpsu-remote", "with the test's achievement swallow", "with the tests' guards"]
# Built elsewhere: dearxan's and Rust's own build machines, in the panic messages of the library.
OTHERS_PATHS = [r"C:\Users\runneradmin"]

found = []


def finding(text):
    found.append(text)


def strings(data):
    """Every run of 5 or more printable characters, one byte or two bytes each."""
    for m in re.finditer(rb"[\x20-\x7e]{5,}", data):
        yield m.group().decode("ascii")
    for m in re.finditer(rb"(?:[\x20-\x7e]\x00){5,}", data):
        yield m.group().decode("utf-16-le")


def without_code(data):
    """A program's bytes with its machine code blanked: no text of ours lies there, and among a megabyte of
    instructions a few bytes can look like an e-mail address by chance ('d@85.LX' was a compare and a jump)."""
    if data[:2] != b"MZ":
        return data
    out = bytearray(data)
    pe = int.from_bytes(data[0x3C:0x40], "little")
    first = pe + 24 + int.from_bytes(data[pe + 20:pe + 22], "little")
    for i in range(int.from_bytes(data[pe + 6:pe + 8], "little")):
        head = data[first + 40 * i:first + 40 * i + 40]
        size, start = int.from_bytes(head[16:20], "little"), int.from_bytes(head[20:24], "little")
        if int.from_bytes(head[36:40], "little") & 0x20000000:  # may be executed
            out[start:start + size] = bytes(size)
    return bytes(out)


def mail(name, texts):
    for s in texts:
        for m in re.finditer(r"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+\.[A-Za-z]{2,}", s):
            finding(f"{name}: an e-mail address: {m.group()!r}")


def personal(name, texts):
    names = {os.environ.get("USERNAME", ""), os.environ.get("COMPUTERNAME", ""),
             os.path.basename(os.path.expanduser("~"))}
    names = [n for n in names if len(n) >= 3]
    for s in texts:
        for n in names:
            if re.search(r"(?<![A-Za-z0-9])" + re.escape(n) + r"(?![A-Za-z0-9])", s, re.I):
                finding(f"{name}: a name of this PC: {s[:120]!r}")
        for m in re.finditer(r"(?<![A-Za-z])[A-Za-z]:[\\/](?:Users[\\/][A-Za-z0-9._-]+|[A-Za-z0-9._ -]+[\\/])", s):
            if not any(m.group().lower().startswith(o.lower()) for o in OTHERS_PATHS):
                finding(f"{name}: a path: {s[:160]!r}")
        if re.search(r"(?<!\d)7656119\d{10}(?!\d)", s):
            finding(f"{name}: a Steam id: {s[:120]!r}")


def make(path):
    if subprocess.call(["cmd", "/c", os.path.join(ROOT, "build.bat"), "release"], cwd=ROOT) != 0:
        finding("build.bat release failed")
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in BINARIES + [INI]:
            z.write(os.path.join(ROOT, "build", "out", *name.split("/")), name)
        for name, source in {**PAPERS, **SCRIPTS}.items():
            z.write(os.path.join(ROOT, *source.split("/")), name)


def check(path):
    if os.path.basename(path) != f"{NAME}-v{VERSION}.zip":
        finding(f"the zip's name is not {NAME}-v{VERSION}.zip")
    with zipfile.ZipFile(path) as z:
        held = {i.orig_filename: z.read(i) for i in z.infolist()}
    files = set(BINARIES) | {INI} | set(PAPERS) | set(SCRIPTS)
    for name in sorted(files - set(held)):
        finding(f"missing: {name}")
    for name in sorted(set(held) - files):
        finding(f"not one of the package's files: {name}")
    if found:
        return len(held), 0

    for name, data in held.items():
        if name in SCRIPTS and b"\r" in data:
            finding(f"{name}: Windows' line ends, bash cannot run it")
        if name not in BINARIES:
            lines = data.decode("utf-8", "replace").splitlines()
            personal(name, lines)
            if name in OURS:
                mail(name, lines)
            continue
        texts = list(strings(data))
        low = "\n".join(texts).lower()
        for word in TEST_ONLY:
            if word in low:
                finding(f"{name}: {word!r} is in it: this is not a release build")
        if VERSION.encode("utf-16-le") not in data:
            finding(f"{name}: version {VERSION} is not in its resources")
        personal(name, texts)
        mail(name, strings(without_code(data)))

    ini = held[INI].decode("utf-8-sig")
    readme = held["README.md"].decode("utf-8")
    if f"v{VERSION}" not in ini.splitlines()[0]:
        finding(f"the INI's first line does not say v{VERSION}")
    if re.search(r"^\s*\[Diagnostics\]", ini, re.M | re.I):
        finding("the INI has a [Diagnostics] section")
    keys = re.findall(r"^([A-Za-z]\w*)[ \t]*=[ \t]*(.*?)[ \t\r]*(?:[#;].*)?$", ini, re.M)
    rows = [r for r in readme.splitlines() if r.startswith("| `")]
    for key, value in keys:
        if key.startswith("Test"):
            finding(f"the INI has the test key {key}")
        if f"`{key}`" not in readme:
            finding(f"README.md: the INI's {key} is not in it")
        row = next((r for r in rows if f"`{key}`" in r.split("|")[1]), None)
        if not row:
            continue
        names = re.findall(r"`(\w+)`", row.split("|")[1])
        defaults = [d.strip().strip("`") for d in row.split("|")[2].split(",")]
        default = defaults[names.index(key)] if len(defaults) == len(names) else defaults[0]
        if default != (value or "empty"):
            finding(f"README.md: {key}'s default is given as {default!r}, the INI has {value!r}")
    for name in OURS:
        text = held[name].decode("utf-8-sig")
        # The other mod's name, spelled as it is, its folder, our program for it and the link to its section: the only uses.
        others = re.sub("Seam" + r"less(?: Co-op|Coop(?=\\)|\.exe)|(?<=\(#with-)seam" + "less(?=-co-op)", "", text)
        for bad in ("seam" + "less", "what's new", "what\u2019s new", "Luke" + "Yui"):
            if bad.lower() in others.lower():
                finding(f"{name}: {bad!r} is in it")
        for c in sorted(set(text)):
            if ord(c) >= 0x2190 and not 0x3000 <= ord(c) < 0xD7B0:
                finding(f"{name}: the character U+{ord(c):04X} is in it")
    return len(held), len(keys)


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--check":
        path = sys.argv[2]
    elif len(sys.argv) == 1:
        path = os.path.join(ROOT, "build", "release", f"{NAME}-v{VERSION}.zip")
        make(path)
    else:
        print("usage: package.py | --check <zip>")
        return 1
    files, keys = check(path) if not found else (0, 0)
    for f in found:
        print("  " + f)
    print(f"package: {NAME} {VERSION}, {files} files, {keys} INI keys, {len(found)} finding(s)")
    if found and len(sys.argv) == 1:
        if os.path.exists(path):
            os.remove(path)
            print(f"{path} did not pass and was deleted.")
        return 1
    if not found:
        print(path)
    return 1 if found else 0


sys.exit(main())
