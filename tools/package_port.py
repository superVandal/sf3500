#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# WHAT THIS SCRIPT DOES (in plain English)
# Gathers the built emulator, its configuration and a launch script into one
# folder that you can copy onto the handheld's SD card.
# ---------------------------------------------------------------------------
"""Assemble a TreeFrogUI port package for Star Fighter 3000.

Copies the cross-built Opera core plus launcher metadata into
dist/starfighter/, and optionally the user's disc image.

Usage:
  python tools/package_port.py
  python tools/package_port.py --disc "C:\\path\\Star Fighter 3000.iso"
"""
import argparse
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEV = ROOT / "port" / "device"
CORE = ROOT / "build_opera" / "opera_libretro.so"
DIST = ROOT / "dist" / "starfighter"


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
    shutil.copy2(DEV / "README.txt", DIST / "README.txt")
    # TreeFrogUI looks for a launcher named after the port at the ports
    # root, while this port keeps its files in a folder. Ship both.
    shim = ROOT / "dist" / "Star Fighter 3000.sh"
    shutil.copy2(DEV / "starfighter-launcher.sh", shim)
    for f in (shim, DIST / "run.sh"):
        try:
            f.chmod(0o755)
        except OSError:
            pass
    (DIST / ".requires_game_data").write_text("")

    if a.disc:
        src = Path(a.disc)
        shutil.copy2(src, DIST / src.name)
        # .cue files reference their .bin by name; copy siblings too
        if src.suffix.lower() == ".cue":
            for sib in src.parent.glob("*.bin"):
                shutil.copy2(sib, DIST / sib.name)

    total = sum(f.stat().st_size for f in DIST.rglob("*") if f.is_file())
    print(f"package: {DIST}")
    for f in sorted(DIST.rglob("*")):
        if f.is_file():
            print(f"  {f.stat().st_size:>10,}  {f.relative_to(DIST)}")
    print(f"  {total:>10,}  total")
    print("\nInstall: copy the 'starfighter' folder to <SD>/roms/ports/")


if __name__ == "__main__":
    main()
