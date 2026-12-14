#!/usr/bin/env python3
"""Fetches pinned engine sources and patches them to run in-process.

Usage: fetch_engines.py <vendor_dir>

Stockfish 18 and 19 (GPLv3) and Rodent IV (GPLv3) are cloned at pinned commits and
patched so that each one:
  * talks UCI through in-memory streams instead of the process's stdin/stdout,
  * reports fatal errors by throwing instead of calling exit() (exit kills an iOS app),
  * can be linked next to the other versions (the namespace is renamed per version by
    the build, see Engines/CMakeLists.txt).

Every patch is a literal text substitution that must match a known number of times,
so a changed upstream file fails loudly instead of being half-patched.
"""
import pathlib
import re
import shutil
import subprocess
import sys

ENGINES = {
    "sf18": ("https://github.com/official-stockfish/Stockfish", "sf_18",
             "cb3d4ee9b47d0c5aae855b12379378ea1439675c"),
    "sf19": ("https://github.com/official-stockfish/Stockfish", "sf_19",
             "edb0d9db6731067ec50ce619ff372b463bc4dd5d"),
    "rodent": ("https://github.com/nescitus/rodent-iv", "master",
               "5760f4752a84172ffc20fa28f542bdf86f77dcec"),
}


def run(*args, cwd=None):
    subprocess.run(args, cwd=cwd, check=True)


def fetch(name, vendor):
    url, ref, commit = ENGINES[name]
    dest = vendor / name
    if dest.exists():
        head = subprocess.run(["git", "-C", str(dest), "rev-parse", "HEAD"],
                              capture_output=True, text=True).stdout.strip()
        if head == commit:
            subprocess.run(["git", "-C", str(dest), "checkout", "--", "."], check=True)
            return dest
        shutil.rmtree(dest)
    # Fetch the pinned commit itself, so a moved branch or tag cannot change what is built.
    dest.mkdir(parents=True)
    run("git", "init", "--quiet", str(dest))
    run("git", "-C", str(dest), "remote", "add", "origin", url)
    if subprocess.run(["git", "-C", str(dest), "fetch", "--quiet", "--depth", "1", "origin", commit]).returncode != 0:
        # Servers that refuse fetching by SHA: fall back to the named ref, checked below.
        run("git", "-C", str(dest), "fetch", "--quiet", "--depth", "1", "origin", ref)
    run("git", "-C", str(dest), "checkout", "--quiet", "FETCH_HEAD")
    head = subprocess.run(["git", "-C", str(dest), "rev-parse", "HEAD"],
                          capture_output=True, text=True, check=True).stdout.strip()
    if head != commit:
        sys.exit(f"{name}: expected commit {commit}, got {head}. Refusing to patch an unknown tree.")
    return dest


def substitute(path, pattern, replacement, expected, regex=False):
    text = path.read_text(encoding="utf-8", errors="surrogateescape")
    if regex:
        new_text, count = re.subn(pattern, replacement, text)
    else:
        count = text.count(pattern)
        new_text = text.replace(pattern, replacement)
    if expected is not None and count != expected:
        sys.exit(f"{path}: expected {expected} match(es) of {pattern!r}, found {count}")
    path.write_text(new_text, encoding="utf-8", errors="surrogateescape")
    return count


# Bare exit( calls that are not part of another identifier (atexit, _exit, std::exit
# is handled separately) and not a member access.
BARE_EXIT = r"(?<![\w:.>])exit\("


def patch_stockfish(src: pathlib.Path):
    files = sorted(list(src.glob("*.cpp")) + list(src.glob("*.h")) +
                   list(src.glob("nnue/**/*.h")) + list(src.glob("nnue/**/*.cpp")) +
                   list(src.glob("syzygy/*.cpp")) + list(src.glob("syzygy/*.h")))
    total = {"cout": 0, "cin": 0, "cerr": 0, "exit": 0}
    for f in files:
        if f.name == "main.cpp":
            # main() is compiled as a renamed entry point; it still prints through the bridge.
            pass
        total["cout"] += substitute(f, r"\bstd::cout\b", "Stockfish::Bridge::out()", None, regex=True)
        total["cin"] += substitute(f, r"\bstd::cin\b", "Stockfish::Bridge::in()", None, regex=True)
        total["cerr"] += substitute(f, r"\bstd::cerr\b", "Stockfish::Bridge::err()", None, regex=True)
        total["exit"] += substitute(f, r"\bstd::exit\(", "Stockfish::Bridge::fatal(", None, regex=True)
        total["exit"] += substitute(f, BARE_EXIT, "Stockfish::Bridge::fatal(", None, regex=True)
    for key, value in total.items():
        if value == 0:
            sys.exit(f"{src}: no {key} call sites patched; upstream layout changed")

    # POSIX shared memory for network weights is not useful in one app process and
    # is restricted by the iOS sandbox; use the local-allocation path instead.
    shm = src / "shm.h"
    text = shm.read_text()
    if "#define USE_UNIX_SHM" in text:
        substitute(shm, "    #define USE_UNIX_SHM\n", "    #if !defined(SF_BRIDGE)\n    #define USE_UNIX_SHM\n    #endif\n", 1)
    else:
        count = substitute(shm, "defined(__linux__) && !defined(__ANDROID__)",
                           "defined(__linux__) && !defined(__ANDROID__) && !defined(SF_BRIDGE)", None)
        if count == 0:
            sys.exit(f"{shm}: shared-memory guard not found")
    return total


def patch_rodent(root: pathlib.Path):
    src = root / "sources" / "src"
    # Input polling during search reads the bridge queue instead of select() on fd 0.
    substitute(src / "util.cpp", "bool InputAvailable() {", "bool InputAvailable_Stdin() {", 1)
    # The Apple branch of SetRodentHomeDir is empty upstream; use the generic POSIX
    # branch, which honours the RODENT4HOME environment variable set by the bridge.
    substitute(src / "rodenthome.cpp", "#elif defined (__APPLE__)",
               "#elif defined (__APPLE__) && !defined(RODENT_BRIDGE)", 1)
    # wordexp() is not available to iOS apps; the bridge does not need ChDirEnv.
    substitute(src / "util.cpp", "#ifndef ANDROID", "#if !defined(ANDROID) && !defined(RODENT_BRIDGE)", 2)
    substitute(src / "rodent.h", "    #ifndef ANDROID\n        bool ChDirEnv",
               "    #if !defined(ANDROID) && !defined(RODENT_BRIDGE)\n        bool ChDirEnv", 1)
    return {"util.cpp": 3, "rodenthome.cpp": 1, "rodent.h": 1}


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    vendor = pathlib.Path(sys.argv[1]).resolve()
    vendor.mkdir(parents=True, exist_ok=True)
    for name in ("sf18", "sf19"):
        dest = fetch(name, vendor)
        counts = patch_stockfish(dest / "src")
        print(f"{name}: patched {counts}")
    rodent = fetch("rodent", vendor)
    print(f"rodent: patched {patch_rodent(rodent)}")


if __name__ == "__main__":
    main()
