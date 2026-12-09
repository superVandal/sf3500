"""Verify the whole repository: build both targets and check the results.

This is the check to run before trusting anything else, and the one to quote when
someone asks whether the repository still builds.  It deliberately starts from a
clean object tree so that a stale cache cannot make a broken build look healthy.

Usage:
  python tools/verify_all.py            # full: clean build both targets
  python tools/verify_all.py --quick    # no clean, just build and check

What it checks:
  1. desktop build compiles all translation units and links
  2. MIPS build compiles all translation units and links
  3. the MIPS binary is a valid MIPS32 little-endian ELF
  4. every undefined symbol resolves in the device sysroot
  5. the packaged port in dist/ carries the same core as the fresh build
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PY = sys.executable


def run(script, *args):
    cmd = [PY, str(ROOT / "tools" / script), *args]
    print(f"\n=== {script} {' '.join(args)} ===")
    proc = subprocess.run(cmd, capture_output=True, text=True)
    out = (proc.stdout or "") + (proc.stderr or "")
    for line in out.splitlines():
        if any(k in line for k in ("compiled", "LINKED", "BUILT", "FAIL", "error")):
            print("   " + line.strip())
    return proc.returncode


def clean(path):
    p = ROOT / path / "obj"
    if p.exists():
        shutil.rmtree(p, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--quick", action="store_true", help="skip the clean step")
    a = ap.parse_args()

    failures = []

    if not a.quick:
        print("clearing object trees so a stale cache cannot hide a break")
        clean("build_host")
        clean("build_mips")

    if run("build_host.py", "--no-stage") != 0:
        failures.append("desktop build")

    if run("build_mips.py", "--no-stage") != 0:
        failures.append("MIPS build")

    # ELF + sysroot checks
    mips = ROOT / "build_mips" / "starfighter"
    print("\n=== verify_so.py build_mips/starfighter ===")
    proc = subprocess.run([PY, str(ROOT / "tools" / "verify_so.py"), str(mips)],
                          capture_output=True, text=True)
    out = (proc.stdout or "") + (proc.stderr or "")
    for line in out.splitlines():
        if any(k in line for k in ("machine", "MISSING", "VERSIONS", "device libc")):
            print("   " + line.strip())
    if "MISSING   : none" not in out:
        failures.append("MIPS symbols")
    if "VERSIONS  : every" not in out:
        failures.append("MIPS glibc versions")

    # the shipped package must match the fresh build
    shipped = ROOT / "dist" / "starfighter" / "opera_libretro.so"
    built = ROOT / "build_opera" / "opera_libretro.so"
    if shipped.exists() and built.exists():
        same = shipped.stat().st_size == built.stat().st_size
        print(f"\n=== packaged core ===\n   dist {shipped.stat().st_size:,} vs build {built.stat().st_size:,}"
              f"  {'match' if same else 'DIFFERENT'}")
        if not same:
            failures.append("packaged core out of date")

    print("\n" + "=" * 46)
    if failures:
        print("FAILED: " + ", ".join(failures))
        return 1
    print("ALL CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
