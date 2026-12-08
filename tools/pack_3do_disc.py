#!/usr/bin/env python3
"""Pack a directory into a bootable 3DO disc image.

A 3DO disc needs the Portfolio OS that opera-boot loads, so this stages the
devkit's OS (devkit/takeme/System) alongside the game files and calls 3dt.
The result boots in the Opera core without any retail BIOS.

Usage:
  python tools/pack_3do_disc.py test/stardisc -o test/star_os.iso
  python tools/pack_3do_disc.py <dir> -o <out.iso> --label MYDISC

The source directory must contain LaunchMe (the executable the OS starts).
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OS_DIR = ROOT / "devkit" / "takeme" / "System"
DT = ROOT / "devkit" / "bin" / "tools" / "win" / "3dt.exe"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("srcdir")
    ap.add_argument("-o", "--output", required=True)
    ap.add_argument("--label", default="CD-ROM")
    ap.add_argument("--no-os", action="store_true",
                    help="pack without the Portfolio OS (not bootable)")
    ap.add_argument("--keep", action="store_true",
                    help="leave the staged System/ in the source directory")
    a = ap.parse_args()

    src = Path(a.srcdir).resolve()
    if not (src / "LaunchMe").exists():
        raise SystemExit(f"{src}/LaunchMe missing - that is the boot executable")
    if not DT.exists():
        raise SystemExit(f"missing {DT}")

    staged = False
    if not a.no_os:
        dst = src / "System"
        if not dst.exists():
            shutil.copytree(OS_DIR, dst)
            staged = True

    try:
        cmd = [str(DT), "pack", str(src), "-o", str(Path(a.output).resolve()),
               "--unsigned", "--volume-label", a.label]
        print(" ".join(cmd))
        sys.exit(subprocess.run(cmd).returncode)
    finally:
        if staged and not a.keep:
            shutil.rmtree(src / "System", ignore_errors=True)


if __name__ == "__main__":
    main()
