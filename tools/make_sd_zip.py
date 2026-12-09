"""Build a ready-to-extract zip for the SF3500 SD card.

The archive already contains the roms/ports/... structure, so extracting it at
the root of the card puts every file where TreeFrogUI expects it.
"""
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / "dist"
PORT = DIST / "starfighter"
OUT = DIST / "sf3500-starfighter.zip"

# Files that go inside roms/ports/starfighter/
INNER = ["run.sh", "config.json", "opera_libretro.so", "README.txt",
         ".requires_game_data"]

if not PORT.is_dir():
    raise SystemExit("dist/starfighter is missing - run tools/package_port.py")

with zipfile.ZipFile(OUT, "w", zipfile.ZIP_DEFLATED) as z:
    for name in INNER:
        f = PORT / name
        if not f.exists():
            print("missing, skipped:", name)
            continue
        z.write(f, f"roms/ports/starfighter/{name}")

    shim = DIST / "Star Fighter 3000.sh"
    if shim.exists():
        z.write(shim, "roms/ports/Star Fighter 3000.sh")

    # A short note at the card root, so the folder is self-explanatory.
    z.writestr(
        "roms/ports/starfighter/HOW-TO-PLAY.txt",
        "Star Fighter 3000 for the SF3500\n"
        "===============================\n\n"
        "1. Put your Star Fighter 3000 disc image in THIS folder:\n"
        "      Star Fighter 3000.iso\n"
        "   or a .cue plus its .bin, or a .chd\n\n"
        "2. On the handheld, open Ports and start Star Fighter 3000.\n\n"
        "The game data is not included - use your own disc image.\n",
    )

size = OUT.stat().st_size
print(f"wrote {OUT} ({size:,} bytes)")
with zipfile.ZipFile(OUT) as z:
    for i in z.infolist():
        print(f"  {i.file_size:>9,}  {i.filename}")
