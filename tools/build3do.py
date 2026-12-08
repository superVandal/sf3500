#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# WHAT THIS SCRIPT DOES (in plain English)
# Rebuilds the ORIGINAL 1995 version of the game from its source, using the
# original 3DO compiler. This is a reference build: if the port behaves
# differently from this, the port is wrong.
# ---------------------------------------------------------------------------
"""Rebuild the original 3DO Star Fighter binary from the released source.

Produces build3do/Star3000 (AIF executable, modbin'd) using the 1994
Norcroft toolchain shipped in devkit/.

Usage:  python tools/build3do.py [--clean] [--keep-base]
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC_BASE = ROOT / "sf" / "SF3000"
UPD1 = ROOT / "sf" / "StarUpdates" / "NEWLIBS"
UPD2 = ROOT / "sf" / "StarUpdates2" / "NEWLIBS"
DEVKIT = ROOT / "devkit"
CC = DEVKIT / "bin" / "compiler" / "win" / "armcc.exe"
AS = DEVKIT / "bin" / "compiler" / "win" / "armasm.exe"
LD = DEVKIT / "bin" / "compiler" / "win" / "armlink.exe"
MODBIN = DEVKIT / "bin" / "tools" / "win" / "modbin.exe"
INC = DEVKIT / "include" / "3do"
LIB = DEVKIT / "lib" / "3do"
BUILD = ROOT / "build3do"
WORK = BUILD / "src"
OBJ = BUILD / "obj"

# Source list taken verbatim from SF3000/Star3000.make
SOURCES = """
Star3000.c
SFlib/Bit_Control.c
SFlib/Bonus_Control.c
SFlib/PlayCPakStream.c
SFlib/PrepareStream.c
SFlib/Collision.s
SFlib/Update_Frame.c
SFlib/Draw_Frame.c
SFlib/Draw_Land.c
SFlib/Explosion.c
SFlib/Ground_Control.c
SFlib/Laser_Control.c
SFlib/Maths_Stuff.s
SFlib/Plot_Graphic.s
SFlib/Plot_Land.s
SFlib/Rotate_Land.c
SFlib/Setup_Tables.c
SFlib/SF_Access.c
SFlib/SF_NVRam.c
SFlib/SF_ARMAnim.s
SFlib/SF_ARMBurn.s
SFlib/SF_ARMCell.s
SFlib/SF_ARMLink.s
SFlib/SF_ARMSky.s
SFlib/SF_ARMUtils.s
SFlib/SF_Bonus.c
SFlib/SF_Celutils.c
SFlib/SF_Control.c
SFlib/SF_Font.c
SFlib/SF_Io.c
SFlib/SF_Map.c
SFlib/SF_Menu.c
SFlib/SF_Message.c
SFlib/SF_Music.c
SFlib/SF_Palette.c
SFlib/SF_Pyramid.c
SFlib/SF_Screenutils.c
SFlib/SF_Sound.c
SFlib/SF_Status.c
SFlib/SF_Utility.c
SFlib/SF_Video.c
SFlib/SF_War.c
SFlib/Ship_Control.c
SFlib/Smoke_Control.c
SFlib/Sound_Control.c
SFlib/Weapons.c
SFlib/Collision_Update.c
SFlib/Laser_Plot.s
SFlib/Smoke_Plot.s
SFlib/Ship_Command.c
SFlib/Graphics_Set.c
SFlib/bs_joystick.c
SFlib/broker_shell.c
SFlib/sf_joystick.c
SFlib/test_prog.c
compat3do.c
""".split()

# Original compiler flags from the MPW makefile
CFLAGS = ["-bigend", "-fa", "-zps1", "-za1", "-zpj1", "-zpm1", "-zpz1"]
ASFLAGS = ["-bi"]
LDFLAGS = ["-aif", "-reloc", "-ro-base", "0", "-match", "0x1",
           "-nodebug", "-noscanlib", "-nozeropad", "-remove", "-dupok"]
LIBS = ["Subscriber.lib", "DataAcq.lib", "DS.lib", "codec.lib", "lib3do.lib",
        "audio.lib", "music.lib", "operamath.lib", "filesystem.lib",
        "graphics.lib", "input.lib", "clib.lib", "swi.lib"]


def stage_sources():
    """Copy base tree, then overlay the two update sets (later wins)."""
    if WORK.exists():
        shutil.rmtree(WORK)
    shutil.copytree(SRC_BASE / "SFlib", WORK / "SFlib")
    shutil.copy2(SRC_BASE / "Star3000.c", WORK / "Star3000.c")
    shutil.copy2(ROOT / "port" / "compat3do.c", WORK / "compat3do.c")

    applied = []
    for upd in (UPD1, UPD2):
        if not upd.is_dir():
            continue
        for f in upd.rglob("*"):
            if not f.is_file():
                continue
            rel = f.relative_to(upd)
            dst = WORK / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(f, dst)
            applied.append(str(rel))
    print(f"staged {len(applied)} overlay files from updates")
    apply_fixes()


# Minimal source repairs needed to build with the released toolchain.
# (The original 1995 build relied on compiler extensions / a Mac-era typedef.)
FIXES = [
    ("SFlib/SF_Message.c", "languages [3] []", "*languages [3]"),
    ("SFlib/PlayCPakStream.c", "Boolean", "boolean"),
]


def apply_fixes():
    for rel, old, new in FIXES:
        p = WORK / rel
        if not p.exists():
            continue
        raw = p.read_bytes()
        for enc in ("utf-8", "latin-1"):
            try:
                txt = raw.decode(enc)
                break
            except UnicodeDecodeError:
                continue
        if old in txt:
            p.write_bytes(txt.replace(old, new).encode(enc))
            print(f"  patched {rel} ({old!r} -> {new!r})")


def run(cmd, cwd, quiet=False):
    p = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True,
                       errors="replace")
    return p.returncode, (p.stdout or "") + (p.stderr or "")


def build(only_errors=True):
    OBJ.mkdir(parents=True, exist_ok=True)
    if not WORK.exists():
        stage_sources()

    objs, failures = [], []
    for src in SOURCES:
        s = WORK / src
        if not s.exists():
            failures.append((src, "MISSING SOURCE"))
            continue
        base = Path(src).name
        o = OBJ / (base + ".o")
        if src.endswith(".s"):
            cmd = [str(AS), *ASFLAGS, str(s), "-o", str(o)]
        else:
            cmd = [str(CC), "-c", *CFLAGS, "-J" + str(INC), str(s), "-o", str(o)]
        rc, out = run(cmd, WORK)
        if rc != 0:
            failures.append((src, out.strip()[:1500]))
        else:
            objs.append(str(o))
        print(f"  {'FAIL' if rc else 'ok  '} {src}")
        if rc == 0 and o.exists() is False:
            failures.append((src, "no object produced"))

    print(f"\ncompiled {len(objs)}/{len(SOURCES)}")
    if failures:
        print(f"\n--- {len(failures)} FAILURES ---")
        for src, msg in failures:
            print(f"\n### {src}\n{msg}")
        return False

    exe = BUILD / "Star3000"
    exe.unlink(missing_ok=True)
    cmd = [str(LD), "-o", str(exe), *LDFLAGS,
           str(LIB / "cstartup.o")] + [str(LIB / l) for l in LIBS] + objs
    rc, out = run(cmd, BUILD)
    if rc != 0:
        print("--- LINK FAILED ---")
        print(out[-4000:])
        return False

    rc, out = run([str(MODBIN), "--name=Star3000", "--time", "--stack=8192",
                   str(exe), str(exe)], BUILD)
    if rc != 0:
        print("--- MODBIN FAILED ---")
        print(out[-2000:])
        return False

    print(f"\nBUILT {exe} ({exe.stat().st_size} bytes)")
    return True


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--clean", action="store_true")
    ap.add_argument("--keep-base", action="store_true")
    a = ap.parse_args()
    if a.clean:
        shutil.rmtree(BUILD, ignore_errors=True)
    if not a.keep_base or not WORK.exists():
        stage_sources()
    sys.exit(0 if build() else 1)
