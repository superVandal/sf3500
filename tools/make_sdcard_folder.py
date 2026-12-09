"""Assemble an SD-card-shaped folder for copying via a USB stick.

Result:

    dist/sdcard/roms/ports/starfighter/...
    dist/sdcard/roms/ports/Star Fighter 3000.sh

Copy the contents of dist/sdcard onto a FAT32 USB stick, then use the
handheld's own file manager to copy roms/ from the stick to its SD card.  The
device reads its own card correctly; only Windows has trouble with it.
"""
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / "dist"
PORT = DIST / "starfighter"
OUT = DIST / "sdcard"

if not PORT.is_dir():
    raise SystemExit("dist/starfighter is missing - run tools/package_port.py")

ports = OUT / "roms" / "ports"
if OUT.exists():
    shutil.rmtree(OUT)
ports.mkdir(parents=True)

shutil.copytree(PORT, ports / "starfighter")

shim = DIST / "Star Fighter 3000.sh"
if shim.exists():
    shutil.copy2(shim, ports / "Star Fighter 3000.sh")

(ports / "starfighter" / "PUT-YOUR-DISC-IMAGE-HERE.txt").write_text(
    "Copy your Star Fighter 3000 disc image into this folder, named:\n"
    "    Star Fighter 3000.iso\n"
    "or a .cue file plus its .bin, or a .chd file.\n",
    encoding="utf-8",
)

print(f"wrote {OUT}")
for f in sorted(OUT.rglob("*")):
    if f.is_file():
        print(f"  {f.stat().st_size:>9,}  {f.relative_to(OUT)}")
