#!/usr/bin/env python3
"""Assemble a TreeFrogUI port package for Captain Quazar (3DO).

The 3DO release of Captain Quazar has no source code, so there is no native
port to build: the game runs under the Opera libretro core, cross-built for the
SF3500's MIPS32r2.  This script packages that core plus a launcher that finds
whatever disc image the user drops in.

Usage:
  python tools/package_quazar.py
  python tools/package_quazar.py --disc "D:\\roms\\Captain Quazar (USA).cue"
"""
import argparse
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEV = ROOT / "port" / "device" / "quazar"
CORE = ROOT / "build_opera" / "opera_libretro.so"
DIST = ROOT / "dist" / "captainquazar"

README = """Captain Quazar (3DO) for the SF3500
====================================

What this is
------------
The 1994/96 3DO game running under the Opera libretro core, cross-built for
this handheld (MIPS32r2, little-endian, hard-float, glibc 2.20).  There is no
source code for Captain Quazar, so this is the only way to run it on the
device: emulation, not a native recompile.

Install
-------
1. Copy the whole "captainquazar" folder to  <SD>/roms/ports/
2. Put your own 3DO disc image in that folder.  Recommended names (they are
   what the port metadata declares):
       Captain Quazar.cue  +  Captain Quazar.bin
       Captain Quazar.iso
       Captain Quazar.chd
   The launcher takes the first disc image it finds, in any name, so a
   differently-named dump still runs - it just may show as "missing files"
   in the menu until renamed.  A .cue must sit next to its .bin.
3. Launch  Games -> Ports -> Captain Quazar.
4. If it does not start, read  run.log  in this folder and share it.

No BIOS file is needed: Opera has its own 3DO boot ROM built in.

Fast settings (in-game menu: SELECT + START)
--------------------------------------------
The launcher seeds picoarch's per-game settings file on first run with:

    opera_dsp_threaded = enabled     (DSP on the second CPU core)
    opera_swi_hle      = enabled     (Portfolio OS call emulation)

Those are a speed win, but if the game hangs or the audio misbehaves, delete
    /mnt/sdcard/picoarch/captainquazar/<disc-name>.cfg
or drop an empty file named  compat  next to this README and relaunch, which
stops the launcher seeding anything.

Other settings worth knowing (in-game menu):

    Video -> High resolution ...... keep disabled (it is much slower)
    Video -> VDLP pixel format .... RGB565
    Advanced -> CPU overclock ..... keep 1.0x (raising it emulates a faster
                                    3DO and costs speed)

Performance notes
-----------------
Opera is an interpreter on every platform - there is no JIT to port - so speed
here is decided by raw MIPS throughput.  A 74Kc at ~1.2 GHz is in the same
class as the ARM chips that run this core at full speed, so the first report
from real hardware decides whether Captain Quazar is playable as-is or needs
frameskip/tuning.

What to report back
-------------------
The core logs its own throughput to  run.log  every 5 seconds:

    OPERA_PERF 5.0s  38.2 fps  core 26.2 ms/frame (85% of wall)  [arm 47% cel 29% line 2% clk 22%]  57 kInstr/frame 12.0 ns/instr

  * "fps" is real gameplay speed - 50-60 is full speed, 20 is choppy.
  * "core ms/frame" is how long one emulated frame takes. If it is near
    16.7 ms the core is keeping up; if it is near 1000/fps the core is the
    limit, and if it is much lower the frontend/audio pacing is.
  * "of wall" says how much of the elapsed time the core was busy.
  * [arm/cel/line/clk] is where that time went: the ARM60 interpreter, the
    sprite (CEL) engine, per-scanline video rendering, and the clock/timer/
    vblank bookkeeping. It decides what to optimise next, so please include
    one of these lines in your report.
  * "kInstr/frame" and "ns/instr" say how much guest code is being run and
    what one emulated instruction costs on this CPU.

The top of run.log also records the machine it ran on (uname, CPU model,
MemTotal, CPU governor) - that is what tells us which MIPS core and clock
the handheld really has.

Also report: whether the intro and the menu draw correctly, whether the
audio is continuous, and (if it fails) the last few lines of run.log.

Memory is not a constraint: the emulator's working set is ~7 MB and its
private commit ~29 MB, measured on the reference run.
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--disc", default=None,
                    help="3DO .iso/.cue/.chd to bundle (optional)")
    a = ap.parse_args()

    if not CORE.exists():
        raise SystemExit(f"missing core: {CORE}\nrun tools/build_opera_mips.py first")

    if DIST.exists():
        shutil.rmtree(DIST)
    DIST.mkdir(parents=True)

    shutil.copy2(CORE, DIST / "opera_libretro.so")
    shutil.copy2(DEV / "config.json", DIST / "config.json")
    shutil.copy2(DEV / "run.sh", DIST / "run.sh")
    (DIST / ".requires_game_data").write_text("")
    (DIST / "README.txt").write_text(README)

    # TreeFrogUI's documented layout puts a launcher shim at
    # roms/ports/<name>.sh and keeps the payload in roms/ports/<port-id>/.
    # Ship both so either install style works.
    shim = DIST.parent / "Captain Quazar.sh"
    shim.write_text(
        "#!/bin/sh\n"
        "# Captain Quazar (3DO) - TreeFrogUI launcher shim\n"
        "exec \"$(dirname \"$0\")/captainquazar/run.sh\" \"$@\"\n",
        newline="\n")

    if a.disc:
        src = Path(a.disc)
        shutil.copy2(src, DIST / src.name)
        if src.suffix.lower() == ".cue":
            for sib in src.parent.glob("*.bin"):
                shutil.copy2(sib, DIST / sib.name)

    total = sum(f.stat().st_size for f in DIST.rglob("*") if f.is_file())
    print(f"package: {DIST}")
    for f in sorted(DIST.rglob("*")):
        if f.is_file():
            print(f"  {f.stat().st_size:>10,}  {f.relative_to(DIST)}")
    print(f"  {total:>10,}  total")
    print("\nInstall: copy the 'captainquazar' folder to <SD>/roms/ports/,")
    print("drop your own Captain Quazar disc image inside, then")
    print("Games -> Ports -> Captain Quazar.")


if __name__ == "__main__":
    main()
