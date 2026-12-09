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
#
# The layout follows the TreeFrogUI Ports Collection conventions, which are
# stricter than they look:
#   - config.json needs schema_version, id, launcher and launch.type
#   - boxart.png is REQUIRED - without it the port does not appear in the menu
#   - the device runs run.sh from the port folder, with the executable beside it
# Getting any of those wrong gives no error on the device, just a port that
# never shows up.
# ---------------------------------------------------------------------------
"""Assemble the native port's TreeFrogUI package.

Creates dist/starfighter-native/ containing:

    starfighter            the cross-built MIPS executable
    run.sh                 launcher (sets up paths, checks for game data)
    config.json            TreeFrogUI metadata (schema_version 1)
    boxart.png             menu artwork - required, or the port is not listed
    .requires_game_data    marker: the user must supply the game's files
    README.txt             what works, what does not, what to copy
    resources/             empty; you put SF_Resources here

Usage:
    python tools/package_native.py
"""
import shutil
import stat
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
DEV = ROOT / "port" / "device" / "native"
BINARY = ROOT / "build_mips" / "starfighter"
DIST = ROOT / "dist" / "starfighter-native"
ART = ROOT / "doc" / "screenshot-native-groundmission.png"

LAUNCHER = "Star Fighter 3000 Native.sh"

CONFIG = """{
  "schema_version": 1,
  "id": "starfighter-native",
  "name": "Star Fighter 3000 Native",
  "launcher": "%s",
  "launch": {
    "type": "native",
    "binary": "starfighter"
  },
  "required_file_sets": [
    ["resources/SF_Resources"]
  ],
  "setup_guide": "docs/setup/starfighter-native.md",
  "setup_guide_url": "https://github.com/superVandal/sf3500"
}
""" % LAUNCHER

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
  display        854x480 framebuffer, scaled 2x and pillarboxed

What does not
-------------
  missions       it runs the attract demo with a ground mission selected, not
                 the full mission progression
  music          the demo never loads music, so that path is untested
  mid-distance   the coarsest landscape level is not implemented

Installing
----------
1. Copy this whole folder to:  <SD card>/roms/ports/starfighter-native/
2. Copy the SF_Resources folder from your own Star Fighter 3000 disc into:
       <SD card>/roms/ports/starfighter-native/resources/SF_Resources/
   This package ships no game data - only code.
3. Copy the launcher "Star Fighter 3000 Native.sh" to <SD card>/roms/ports/
4. Start it from TreeFrogUI under Games -> Ports.

If you would rather not extract files from the disc, use the emulator port in
the sibling "starfighter" folder instead: it reads a disc image directly and
plays the whole game.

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
    (DIST / "resources").mkdir(parents=True)

    # the executable sits beside run.sh, which is where the device launch
    # command expects it
    shutil.copy2(BINARY, DIST / "starfighter")

    for name in ("run.sh",):
        shutil.copy2(DEV / name, DIST / name)
        mode = (DIST / name).stat().st_mode
        (DIST / name).chmod(mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
        # /bin/sh on the device fails on CRLF ('bad interpreter'), and Windows
        # checkouts and editors both introduce them - normalise, never trust.
        raw = (DIST / name).read_bytes()
        (DIST / name).write_bytes(raw.replace(b"\r\n", b"\n"))

    (DIST / "config.json").write_text(CONFIG, encoding="utf-8")
    (DIST / ".requires_game_data").write_bytes(b"")

    # boxart is mandatory: TreeFrogUI lists a port in the menu only if it has
    # artwork, and silently omits it otherwise
    if ART.exists():
        im = Image.open(ART).convert("RGB")
        im.thumbnail((320, 240))
        im.save(DIST / "boxart.png")
    else:
        raise SystemExit(f"missing boxart source: {ART}")

    (DIST / "README.txt").write_text(README, encoding="utf-8")
    (DIST / "resources" / "PUT_GAME_DATA_HERE.txt").write_text(
        "Copy SF_Resources from your own disc into this folder.\n"
        "The path should end up as: resources/SF_Resources/...\n",
        encoding="utf-8")

    size = sum(f.stat().st_size for f in DIST.rglob("*") if f.is_file())
    print(f"wrote {DIST}")
    print(f"  executable : {(DIST / 'starfighter').stat().st_size:,} bytes")
    print(f"  package    : {size:,} bytes (no game data included)")
    print(f"  launcher   : copy {LAUNCHER} to <SD>/roms/ports/")


if __name__ == "__main__":
    main()
