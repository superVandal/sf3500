#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# WHAT THIS SCRIPT DOES (in plain English)
#
# Builds the folder you copy onto the handheld's SD card for the NATIVE port -
# the one that runs the game's own code instead of emulating a 3DO.
#
# It does not include the game's data files: those are copyrighted, and this
# package only ships code.  You put the SF_Resources folder from your own disc
# into resources/ after copying.
# ---------------------------------------------------------------------------
"""Assemble the native port's TreeFrogUI package.

Creates dist/starfighter-native/ containing:

    bin/starfighter        the cross-built MIPS binary
    run.sh                 launcher (sets up paths, checks for game data)
    config.json            TreeFrogUI metadata
    README.txt             what works, what does not, what to copy
    resources/             empty; you put SF_Resources here

Usage:
    python tools/package_native.py
"""
import shutil
import stat
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEV = ROOT / "port" / "device" / "native"
BINARY = ROOT / "build_mips" / "starfighter"
DIST = ROOT / "dist" / "starfighter-native"

README = """Star Fighter 3000 - native port
================================

This runs the game's own code on the handheld, instead of emulating a 3DO as
the emulator port does.  That makes it faster and it is the more interesting
piece of work, but it is NOT yet a complete game.

What works
----------
  landscape      ground, hills and water drawn from the game's height map
  sprites        planets, starfield and the game's sprites
  ships          fuselage, wings and per-face shading
  sound          the game's samples load and mix

What does not
-------------
  missions       the port runs the attract demo, which is a space mission,
                 with the landscape path forced on.  It cannot yet start a
                 real ground mission.
  music          untested
  horizon        the coarsest landscape levels are approximated

Installing
----------
1. Copy this whole folder to:  <SD card>/roms/ports/starfighter-native/
2. Copy the SF_Resources folder from your own Star Fighter 3000 disc into:
       <SD card>/roms/ports/starfighter-native/resources/SF_Resources/
   This package ships no game data - only code.
3. Start it from TreeFrogUI under Games -> Ports.

If you would rather not extract files from the disc, use the emulator port in
the sibling "starfighter" folder instead: it reads a disc image directly and
plays the whole game, at about 12 fps.

Building
--------
    python tools/build_mips.py
    python tools/package_native.py
"""


def main():
    if not BINARY.exists():
        raise SystemExit("build_mips/starfighter not found - run "
                         "tools/build_mips.py first")

    if DIST.exists():
        shutil.rmtree(DIST)

    (DIST / "bin").mkdir(parents=True)
    (DIST / "resources").mkdir(parents=True)

    shutil.copy2(BINARY, DIST / "bin" / "starfighter")
    # the card is often exFAT/FAT, which loses the executable bit on copy, so
    # the launcher is made executable here and the README says to re-check it
    for name in ("run.sh",):
        shutil.copy2(DEV / name, DIST / name)
        # The device runs these with /bin/sh, which fails on CRLF line endings
        # ('bad interpreter').  Windows' checkout and editors both introduce
        # them, so normalise rather than trust the source file.
        raw = (DIST / name).read_bytes()
        (DIST / name).write_bytes(raw.replace(b"\r\n", b"\n"))
        mode = (DIST / name).stat().st_mode
        (DIST / name).chmod(mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)

    shutil.copy2(DEV / "config.json", DIST / "config.json")
    (DIST / "README.txt").write_text(README, encoding="utf-8")
    (DIST / "resources" / "PUT_GAME_DATA_HERE.txt").write_text(
        "Copy SF_Resources from your own disc into this folder.\n"
        "The path should end up as: resources/SF_Resources/...\n",
        encoding="utf-8")

    size = sum(f.stat().st_size for f in DIST.rglob("*") if f.is_file())
    print(f"wrote {DIST}")
    print(f"  binary : {(DIST / 'bin' / 'starfighter').stat().st_size:,} bytes")
    print(f"  package: {size:,} bytes (no game data included)")
    print("Install: copy the 'starfighter-native' folder to <SD>/roms/ports/")


if __name__ == "__main__":
    main()
