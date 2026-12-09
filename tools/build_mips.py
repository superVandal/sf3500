#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# WHAT THIS SCRIPT DOES (in plain English)
# Builds the same program for the handheld's processor (a MIPS chip), using the
# bundled Zig compiler. The result is a Linux program for the device rather
# than for a desktop machine.
# ---------------------------------------------------------------------------
"""Cross-build the portable port for the SF3500 (MIPS32r2, little-endian).

Same sources and shim as the host build, retargeted with `zig cc` to
mipsel-linux-gnueabihf pinned at glibc 2.17 (the device has 2.20) with the
FPXX float ABI, matching the device libc.

Note: on this target `sizeof(void*) == 4`, which is what the 3DO's own data
structures were written for - the MIPS build is closer to the original ABI than
the 64-bit host build is.

    python tools/build_mips.py [--compile]
"""
import argparse
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import stage_sources

SRC = ROOT / "build3do" / "src"
INC = ROOT / "devkit" / "include" / "3do"
OUT = ROOT / "build_mips"
OBJ = OUT / "obj"
ZIG = ROOT / "tools" / "zig-x86_64-windows-0.17.1" / "zig.exe"
SHIM = ROOT / "port" / "shim"

TARGET = "mipsel-linux-gnueabihf.2.17"

CFLAGS = ["-c", "-w", "-O2", "-std=gnu89", "-fno-strict-aliasing", "-mfpxx",
          "-Wno-implicit-int", "-Wno-implicit-function-declaration",
          "-Wno-int-conversion", "-Wno-incompatible-pointer-types",
          "-D__BIG_ENDIAN_HOST__", "-DSF_HOST_BUILD", "-DSF_NO_VIDEO",
          "-include", str(ROOT / "port" / "host_prelude.h")]

INCFLAGS = ["-I", str(SHIM), "-I", str(INC), "-I", str(SRC)]


def env():
    e = dict(os.environ)
    e["ZIG_GLOBAL_CACHE_DIR"] = str(ROOT / ".zigcache")
    e["ZIG_LOCAL_CACHE_DIR"] = str(ROOT / ".zigcache-local")
    return e


def sources():
    extra = [SHIM / "shim.c", SHIM / "shim_manual.c", SHIM / "shim_kernel.c",
             SHIM / "be_swap.c", SHIM / "asm_armlink.c", SHIM / "render.c", SHIM / "audio.c",
SHIM / "audio_folio.c",
SHIM / "fbdev.c",
             SHIM / "autostubs.c"]
    return sorted(SRC.rglob("*.c")) + [p for p in extra if p.exists()]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--compile", action="store_true")
    ap.add_argument("--no-stage", action="store_true")
    a = ap.parse_args()

    if not a.no_stage:
        stage_sources.stage()
    else:
        stage_sources.check_staged()

    OBJ.mkdir(parents=True, exist_ok=True)
    objs, fails = [], []
    for s in sources():
        o = OBJ / (s.name + ".o")
        cmd = [str(ZIG), "cc", "-target", TARGET, *CFLAGS, *INCFLAGS,
               str(s), "-o", str(o)]
        p = subprocess.run(cmd, capture_output=True, text=True,
                           errors="replace", env=env())
        if p.returncode == 0:
            objs.append(o)
        else:
            fails.append((s, (p.stdout + p.stderr)[:600]))
        print(f"  {'ok  ' if p.returncode == 0 else 'FAIL'} {s.name}")

    print(f"\ncompiled {len(objs)}/{len(objs)+len(fails)}")
    for s, msg in fails[:5]:
        print(f"\n### {s.name}\n{msg}")
    if fails or a.compile:
        return 0 if not fails else 1

    exe = OUT / "starfighter"
    # -s strips debug info: useless on the device, and Zig was emitting over
    # a megabyte of it, tripling the binary size.
    cmd = [str(ZIG), "cc", "-target", TARGET, "-s", "-o", str(exe),
           *[str(o) for o in objs]]
    p = subprocess.run(cmd, capture_output=True, text=True, errors="replace",
                       env=env())
    if p.returncode != 0:
        print("--- LINK FAILED ---")
        print((p.stdout + p.stderr)[-2500:])
        return 1
    print(f"\nBUILT {exe} ({exe.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
