#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# WHAT THIS SCRIPT DOES (in plain English)
# Builds the EMULATOR for the handheld. This is the other route: instead of
# translating the game, the emulator pretends to be the whole 1995 console and
# the original game runs inside it, unmodified.
# ---------------------------------------------------------------------------
"""Cross-build opera-libretro for the SF3500 (mipsel, hard-float, Linux).

Bypasses the core's Makefile: the source list is taken from Makefile.common
and every file is compiled directly with `zig cc`, which can target
mipsel-linux-gnueabihf without a Linux host or a native toolchain.

Output: build_opera/opera_libretro.so
"""
import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CORE = ROOT / "opera"
LR = CORE / "libretro-common"
OP = CORE / "libopera"
OUT = ROOT / "build_opera"
OBJ = OUT / "obj"
ZIG = ROOT / "tools" / "zig-x86_64-windows-0.17.1" / "zig.exe"

TARGET = "mipsel-linux-gnueabihf.2.17"   # device libc is 2.20; keep symbols <=2.17

SOURCES_C = [
    "cuefile.c", "libretro.c", "libretro_core_options.c", "opera_lr_nvram.c",
    "opera_lr_callbacks.c", "opera_lr_opts.c", "opera_lr_dsp.c", "lr_input.c",
    "lr_input_crosshair.c", "lr_input_descs.c", "retro_cdimage.c",
]
SOURCES_CORE = [
    "prng16.c", "prng32.c", "opera_3do.c", "opera_arm.c", "opera_bios.c",
    "opera_bitop.c", "opera_cdrom.c", "opera_clio.c", "opera_clock.c",
    "opera_diag_port.c", "opera_dsp.c", "opera_fixedpoint_math.c",
    "opera_log.c", "opera_madam.c", "opera_mem.c", "opera_nvram.c",
    "opera_pbus.c", "opera_region.c", "opera_sport.c", "opera_state.c",
    "opera_vdlp.c", "opera_xbus.c", "opera_xbus_cdrom_plugin.c",
]
SOURCES_LR = [
    "streams/file_stream.c", "streams/memory_stream.c",
    "streams/interface_stream.c", "encodings/encoding_utf.c",
    "encodings/encoding_crc32.c", "encodings/encoding_deflate.c",
    "features/features_cpu.c", "vfs/vfs_implementation.c",
    "compat/compat_strcasestr.c", "compat/compat_posix_string.c",
    "compat/compat_strl.c", "compat/compat_snprintf.c",
    "compat/fopen_utf8.c", "string/stdstring.c", "string/rstrtod.c",
    "file/file_path.c", "file/file_path_io.c", "file/retro_dirent.c",
    "lists/dir_list.c", "lists/string_list.c", "memmap/memalign.c",
    "time/rtime.c",
    "rthreads/rthreads.c", "rthreads/retro_eventcount.c",
    "queues/retro_spsc.c",
]

CFLAGS = [
    "-O3", "-fomit-frame-pointer", "-fPIC", "-fno-semantic-interposition", "-fno-strict-aliasing", "-w", "-mfpxx",
    # The DSP emulator relies on two's-complement wraparound (it shifts
    # negative immediates and multiplies DSP words that overflow). That is UB
    # in C, so pin the semantics instead of letting -O3 assume it away.
    "-fwrapv",
    # SF3500 is a MIPS 74Kc: dual-issue, in-order, DSP2 ASE. LLVM has no 74kc
    # model, so tune for the closest pipeline it knows. -mno-odd-spreg matches
    # the device libc's .MIPS.abiflags (flags1=0).
    "-march=mips32r2", "-mtune=mips32r2", "-mno-odd-spreg",
    "-DHAVE_STDINT_H", "-DHAVE_STDLIB_H", "-DHAVE_SYS_PARAM_H",
    # Same as the core's unix platform: lets the VFS map frequently-read
    # disc files, so CD sector reads avoid a copy per block.
    "-DHAVE_MMAP",
    "-DINLINE=inline", "-DTHREADED_DSP", "-DHAVE_THREADS",
    # NOTE: no -D_FILE_OFFSET_BITS=64 here on purpose.  With it, glibc's
    # <sys/resource.h> redirects getrlimit -> getrlimit64, and Zig's 2.17
    # symbol table versions that symbol GLIBC_2.2 while the device libc only
    # defines it at GLIBC_2.19 - the dynamic loader would refuse the core.
    # 3DO disc images are < 2 GiB, so 32-bit off_t is enough; libretro-common
    # uses its own 64-bit fseeko64/lseek64 paths where it matters.
    "-DOPERA_PERF_LOG",
]
INCFLAGS = ["-I" + str(CORE), "-I" + str(OP), "-I" + str(LR / "include")]

LDFLAGS = ["-shared", "-s", "-Wl,-Bsymbolic", "-mfpxx", "-Wl,--no-undefined", "-Wl,--version-script=" +
           str(CORE / "link.T"), "-lpthread", "-lm"]


def all_sources():
    return ([CORE / s for s in SOURCES_C] +
            [OP / s for s in SOURCES_CORE] +
            [LR / s for s in SOURCES_LR])


def ensure_patches():
    """The SF3500 fixes are a local patch (perf logging + CUE-relative image
    paths). Apply it to a fresh clone so the build is reproducible."""
    src = CORE / "libretro.c"
    cd = CORE / "retro_cdimage.c"
    if not src.exists() or not cd.exists():
        return
    if ("OPERA_PERF_LOG" in src.read_text(errors="replace")
            and "cue_resolve_relative" in cd.read_text(errors="replace")):
        return
    patch = ROOT / "port" / "patches" / "opera-sf3500.patch"
    if patch.exists():
        r = subprocess.run(["git", "-C", str(CORE), "apply", str(patch)],
                           capture_output=True, text=True)
        print(("patched " if r.returncode == 0 else "PATCH FAILED ")
              + str(patch.relative_to(ROOT)))
        if r.returncode != 0:
            print(r.stderr[:800])


def env():
    e = dict(os.environ)
    e["ZIG_GLOBAL_CACHE_DIR"] = str(ROOT / ".zigcache")
    e["ZIG_LOCAL_CACHE_DIR"] = str(ROOT / ".zigcache-local")
    return e


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default=None, help="compile only files matching")
    ap.add_argument("--link", action="store_true", help="link only")
    a = ap.parse_args()

    OBJ.mkdir(parents=True, exist_ok=True)
    ensure_patches()
    srcs = all_sources()
    missing = [s for s in srcs if not s.exists()]
    if missing:
        print("MISSING:", *[str(m.relative_to(ROOT)) for m in missing], sep="\n  ")
        return 1

    objs, fails = [], []
    for s in srcs:
        if a.only and a.only.lower() not in str(s).lower():
            continue
        rel = s.relative_to(ROOT)
        o = OBJ / (rel.as_posix().replace("/", "_") + ".o")
        objs.append(o)
        if a.link:
            continue
        cmd = [str(ZIG), "cc", "-target", TARGET, *CFLAGS, *INCFLAGS,
               "-c", str(s), "-o", str(o)]
        p = subprocess.run(cmd, capture_output=True, text=True, errors="replace",
                           env=env())
        ok = p.returncode == 0
        print(f"  {'ok  ' if ok else 'FAIL'} {rel}")
        if not ok:
            fails.append((rel, (p.stdout + p.stderr)[:1200]))

    if fails:
        print(f"\n{len(fails)} COMPILE FAILURES")
        for rel, msg in fails[:8]:
            print(f"\n### {rel}\n{msg}")
        return 1
    if a.only:
        return 0

    so = OUT / "opera_libretro.so"
    cmd = [str(ZIG), "cc", "-target", TARGET, "-o", str(so), *LDFLAGS,
           *[str(o) for o in objs]]
    p = subprocess.run(cmd, capture_output=True, text=True, errors="replace",
                       env=env())
    if p.returncode != 0:
        print("--- LINK FAILED ---")
        print((p.stdout + p.stderr)[-4000:])
        return 1
    print(f"\nBUILT {so} ({so.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
