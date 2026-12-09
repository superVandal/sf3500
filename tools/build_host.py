#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# WHAT THIS SCRIPT DOES (in plain English)
# Builds a version of the game that runs on an ordinary desktop computer, so
# the port can be tested without any hardware. It is "headless": no window
# opens. Instead it can save individual frames as image files, which is how the
# screenshots in this repository were produced.
# ---------------------------------------------------------------------------
"""Host (desktop) build of the Star Fighter C sources.

Compiles the game's C against the *real* 3DO SDK headers by neutralising the
ARM-only `__swi()` attribute, then attempts to link.  The undefined symbols
reported by the link are precisely the API surface a POSIX shim must provide.

    python tools/build_host.py            # compile + link
    python tools/build_host.py --compile  # compile only
"""
import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage_sources

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "build3do" / "src"
INC = ROOT / "devkit" / "include" / "3do"
OUT = ROOT / "build_host"
OBJ = OUT / "obj"
ZIG = ROOT / "tools" / "zig-x86_64-windows-0.17.1" / "zig.exe"
TARGET = os.environ.get("SF_HOST_TARGET", "x86-windows-gnu")

DEFS = ["-D__swi(x)=", "-D__packed=", "-D__irq=", "-D__value_in_regs=",
        "-D__softfp=", "-D_DEBUG=0"]

# Big-endian is part of the 3DO ABI; keep it visible so the shim can adapt.
CFLAGS = ["-c", "-w", "-O1", "-std=gnu89", "-fno-strict-aliasing",
          "-ftrivial-auto-var-init=pattern",
          "-Wno-implicit-int", "-Wno-implicit-function-declaration",
          "-Wno-int-conversion", "-Wno-incompatible-pointer-types",
          "-D__BIG_ENDIAN_HOST__", "-DSF_HOST_BUILD", "-DSF_NO_VIDEO",
          "-include", str(ROOT / "port" / "host_prelude.h")]

ENDIAN = ["-DBIGEND"]  # informational only for now


def env():
    e = dict(__import__("os").environ)
    e["ZIG_GLOBAL_CACHE_DIR"] = str(ROOT / ".zigcache")
    e["ZIG_LOCAL_CACHE_DIR"] = str(ROOT / ".zigcache-local")
    return e


def sources():
    extra = [ROOT / "port" / "shim" / "shim.c",
             ROOT / "port" / "shim" / "shim_manual.c",
             ROOT / "port" / "shim" / "shim_kernel.c",
             ROOT / "port" / "shim" / "be_swap.c",
             ROOT / "port" / "shim" / "asm_armlink.c",
             ROOT / "port" / "shim" / "render.c",
             ROOT / "port" / "shim" / "audio.c",
ROOT / "port" / "shim" / "audio_folio.c",
ROOT / "port" / "shim" / "fbdev.c",
             ROOT / "port" / "shim" / "autostubs.c"]
    return sorted(SRC.rglob("*.c")) + [p for p in extra if p.exists()]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--compile", action="store_true")
    ap.add_argument("--no-stage", action="store_true",
                    help="reuse the existing build3do/src tree")
    a = ap.parse_args()

    if not a.no_stage:
        stage_sources.stage()
    else:
        stage_sources.check_staged()

    OBJ.mkdir(parents=True, exist_ok=True)
    objs, fails = [], []
    for s in sources():
        o = OBJ / (s.name + ".o")
        cmd = [str(ZIG), "cc", "-target", TARGET, *CFLAGS, *DEFS,
               "-I", str(ROOT / "port" / "shim"),
               "-I", str(INC), "-I", str(SRC), str(s), "-o", str(o)]
        p = subprocess.run(cmd, capture_output=True, text=True,
                           errors="replace", env=env())
        if p.returncode == 0:
            objs.append(o)
            print(f"  ok   {s.relative_to(ROOT)}")
        else:
            fails.append((s, (p.stdout + p.stderr)[:900]))
            print(f"  FAIL {s.relative_to(ROOT)}")

    print(f"\ncompiled {len(objs)}/{len(objs)+len(fails)}")
    for s, msg in fails[:6]:
        print(f"\n### {s.relative_to(ROOT)}\n{msg}")

    if a.compile or not objs:
        return 0 if not fails else 1

    exe = OUT / "starfighter.exe"
    cmd = [str(ZIG), "cc", "-target", TARGET, "-o", str(exe),
           *[str(o) for o in objs]]
    p = subprocess.run(cmd, capture_output=True, text=True,
                       errors="replace", env=env())
    text = p.stdout + p.stderr
    if p.returncode == 0:
        print(f"\nLINKED {exe}")
        return 0

    undef = sorted(set(re.findall(r"undefined symbol: (\w+)", text)))
    undef += sorted(set(re.findall(r"undefined reference to [`']([\w]+)", text)))
    undef = sorted(set(undef))
    print(f"\nlink failed; {len(undef)} distinct unresolved symbols")
    if not undef:
        # Not a missing-symbol failure (duplicate symbol, bad object, ...):
        # show the linker's own message, which is otherwise swallowed.
        print("\n".join(text.splitlines()[:12]))
    (ROOT / "analysis" / "host_undefined.txt").write_text(
        "\n".join(undef), encoding="utf-8")
    print("\n".join(undef[:60]))
    return 1


if __name__ == "__main__":
    sys.exit(main())
