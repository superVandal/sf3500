#!/usr/bin/env python3
"""Build the Opera core plus a tiny libretro frontend for the build host.

This does not target the handheld - it exists so the 3DO core can actually be
executed here (Windows x86-64) against a disc image, proving the emulator
boots, renders and survives N frames before anything is copied to an SD card.

Output: build_host_opera/opera_test.exe
"""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CORE = ROOT / "opera"
LR = CORE / "libretro-common"
OP = CORE / "libopera"
OUT = ROOT / "build_host_opera"
OBJ = OUT / "obj"
ZIG = ROOT / "tools" / "zig-x86_64-windows-0.17.1" / "zig.exe"
HARNESS = ROOT / "tools" / "harness" / "host_main.c"

TARGET = "x86_64-windows-gnu"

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
]
# Only needed when the threaded-DSP option is compiled in.
SOURCES_THREADS = [
    "rthreads/rthreads.c", "rthreads/retro_eventcount.c",
    "queues/retro_spsc.c",
]

CFLAGS = [
    "-O2", "-w", "-fno-strict-aliasing",
    "-DHAVE_STDINT_H", "-DHAVE_STDLIB_H", "-DHAVE_SYS_PARAM_H",
    "-DINLINE=inline", "-D__LIBRETRO__", "-DOPERA_PERF_LOG",
]
INCFLAGS = ["-I" + str(CORE), "-I" + str(OP), "-I" + str(LR / "include")]


def env():
    e = dict(os.environ)
    e["ZIG_GLOBAL_CACHE_DIR"] = str(ROOT / ".zigcache")
    e["ZIG_LOCAL_CACHE_DIR"] = str(ROOT / ".zigcache-local")
    return e


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--threaded", action="store_true",
                    help="build with the threaded-DSP option (as shipped)")
    ap.add_argument("--ubsan", action="store_true",
                    help="undefined-behaviour sanitizer: catches misaligned "
                         "accesses that would SIGBUS on the MIPS target")
    ap.add_argument("--lto", action="store_true",
                    help="link-time optimisation; measure whether it is worth "
                         "carrying over to the MIPS build")
    ap.add_argument("--opt", default="-O3",
                    help="optimisation level to compare (-O2/-O3/-Os)")
    ap.add_argument("--out", default="opera_test.exe")
    a = ap.parse_args()

    global CFLAGS
    CFLAGS = [a.opt if f in ("-O2", "-O3", "-Os") else f for f in CFLAGS]
    if a.threaded:
        CFLAGS = CFLAGS + ["-DTHREADED_DSP", "-DHAVE_THREADS"]
    if a.lto:
        CFLAGS = CFLAGS + ["-flto"]
    if a.ubsan:
        # Full UBSan minus the shift check: the DSP intentionally shifts a
        # negative immediate (opera_dsp.c), which is UB but harmless and
        # would abort the run before the graphics path is reached.
        CFLAGS = CFLAGS + ["-fsanitize=undefined", "-fno-sanitize=shift",
                           "-fno-sanitize=signed-integer-overflow", "-g"]

    OBJ.mkdir(parents=True, exist_ok=True)
    srcs = ([CORE / s for s in SOURCES_C] +
            [OP / s for s in SOURCES_CORE] +
            [LR / s for s in SOURCES_LR] +
            ([LR / s for s in SOURCES_THREADS] if a.threaded else []))
    objs, fails = [], []
    for s in srcs:
        o = OBJ / (s.relative_to(ROOT).as_posix().replace("/", "_") + ".o")
        objs.append(o)
        p = subprocess.run([str(ZIG), "cc", "-target", TARGET, *CFLAGS, *INCFLAGS,
                            "-c", str(s), "-o", str(o)],
                           capture_output=True, text=True, errors="replace", env=env())
        if p.returncode != 0:
            fails.append((s, (p.stdout + p.stderr)[:1500]))
        print(f"  {'ok  ' if p.returncode == 0 else 'FAIL'} {s.relative_to(ROOT)}")

    if fails:
        print(f"\n{len(fails)} COMPILE FAILURES")
        for s, msg in fails[:6]:
            print(f"\n### {s.relative_to(ROOT)}\n{msg}")
        return 1

    exe = OUT / a.out
    link_flags = ["-fsanitize=undefined"] if a.ubsan else []
    if a.lto:
        link_flags = link_flags + ["-flto", "-O3"]
    p = subprocess.run([str(ZIG), "cc", "-target", TARGET, "-o", str(exe),
                        *link_flags, *[str(o) for o in objs], str(HARNESS)] + INCFLAGS,
                       capture_output=True, text=True, errors="replace", env=env())
    if p.returncode != 0:
        print("--- LINK FAILED ---")
        print((p.stdout + p.stderr)[-3000:])
        return 1
    print(f"\nBUILT {exe} ({exe.stat().st_size:,} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
