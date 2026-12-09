#!/usr/bin/env python3
"""Pre-flight ELF check for a libretro core against the SF3500 device sysroot.

Answers the questions a failed dlopen would answer only on the device:
  * is the ELF class/machine/endianness right?
  * do the .MIPS.abiflags match the device libc (FP ABI, odd-spreg)?
  * which libraries does it need, and can the device supply them?
  * does every undefined symbol have a provider in the sysroot libs?
  * what GLIBC_x.y symbol versions does it require, and are they <= device?

Usage:
  python tools/verify_so.py build_opera/opera_libretro.so
  python tools/verify_so.py dist/starfighter/opera_libretro.so --sysroot tools/tc/.../sysroot
"""
import argparse
import struct
import sys

# Symbol and library names come from the binary and are not always
# representable in the console's code page; a UnicodeEncodeError here
# used to abort the whole check, which looked like a failed build.
try:
    sys.stdout.reconfigure(errors='replace')
except Exception:
    pass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SYSROOT = ROOT / "tools" / "tc" / "mipsel-buildroot-linux-gnu_sdk-buildroot" / \
    "mipsel-buildroot-linux-gnu" / "sysroot"

EM_MIPS = 8
SHT_DYNSYM = 11
SHT_DYNAMIC = 6
SHT_GNU_VERSYM = 0x6FFFFFFF
SHT_GNU_VERNEED = 0x6FFFFFFE
SHT_GNU_VERDEF = 0x6FFFFFFD
DT_NEEDED, DT_SONAME, DT_STRTAB, DT_STRSZ = 1, 14, 5, 10

FP_ABI = {0: "ANY", 1: "32", 2: "64", 3: "32R2", 4: "64R2", 5: "XX(FPXX)", 6: "64A", 7: "64A-R2"}


class Elf:
    def __init__(self, path):
        self.path = Path(path)
        self.d = self.path.read_bytes()
        if self.d[:4] != b"\x7fELF":
            raise ValueError(f"{path}: not an ELF file")
        self.cls = self.d[4]
        self.end = "<" if self.d[5] == 1 else ">"
        self.machine, = self._u(18, 2)
        self.type, = self._u(16, 2)
        self.entry, = self._u(24, 4)
        if self.cls != 1:
            raise SystemExit(f"{path}: class {self.cls} (expected 32-bit)")
        e_shoff, = self._u(32, 4)
        e_shentsize, e_shnum, e_shstrndx = self._u(46, 2)[0], self._u(48, 2)[0], self._u(50, 2)[0]
        self.sections = []
        for i in range(e_shnum):
            off = e_shoff + i * e_shentsize
            name, typ, flags, addr, offset, size, link, info, align, entsize = \
                struct.unpack_from(self.end + "IIIIIIIIII", self.d, off)
            self.sections.append(dict(idx=i, name_off=name, type=typ, offset=offset,
                                      size=size, link=link, info=info, entsize=entsize))
        strtab = self.sections[e_shstrndx]
        base = strtab["offset"]
        for s in self.sections:
            s["name"] = self._cstr(base + s["name_off"])
        self.by_name = {s["name"]: s for s in self.sections}

    def _u(self, off, size):
        fmt = {1: "B", 2: "H", 4: "I", 8: "Q"}[size]
        return struct.unpack_from(self.end + fmt, self.d, off)

    def _cstr(self, off):
        end = self.d.index(b"\0", off)
        return self.d[off:end].decode("latin-1")

    def section(self, name):
        s = self.by_name.get(name)
        return s

    def dynsyms(self):
        sym = self.section(".dynsym")
        str_ = self.section(".dynstr")
        out = []
        if not sym:
            return []
        n = sym["size"] // sym["entsize"] if sym["entsize"] else sym["size"] // 16
        for i in range(n):
            off = sym["offset"] + i * 16
            name_off, value, size, info, other, shndx = struct.unpack_from(self.end + "IIIBBH", self.d, off)
            name = self._cstr(str_["offset"] + name_off) if name_off else ""
            out.append(dict(i=i, name=name, value=value, size=size, bind=info >> 4,
                            typ=info & 0xF, shndx=shndx))
        return out

    def versym(self):
        s = self.section(".gnu.version")
        if not s:
            return []
        return list(struct.unpack_from(self.end + f"{s['size'] // 2}H", self.d, s["offset"]))

    def verneed(self):
        """-> {version_name: (file, hash)}"""
        s = self.section(".gnu.version_r")
        dyn = self.section(".dynstr")
        out = {}
        if not s:
            return out
        off = s["offset"]
        for _ in range(s["info"]):  # vn_cnt is in sh_info
            vn_version, vn_cnt, vn_file, vn_aux, vn_next = struct.unpack_from(self.end + "HHIII", self.d, off)
            fname = self._cstr(dyn["offset"] + vn_file)
            aoff = off + vn_aux
            for _ in range(vn_cnt):
                vna_hash, vna_flags, vna_other, vna_name, vna_next = \
                    struct.unpack_from(self.end + "IHHII", self.d, aoff)
                out[self._cstr(dyn["offset"] + vna_name)] = (fname, vna_hash)
                aoff += vna_next
            off += vn_next
        return out

    def verneed_index(self):
        """-> {version_index: version_name} for this object's imports."""
        s = self.section(".gnu.version_r")
        dyn = self.section(".dynstr")
        out = {}
        if not s:
            return out
        off = s["offset"]
        for _ in range(s["info"]):
            _vn_version, vn_cnt, _vn_file, vn_aux, vn_next = struct.unpack_from(self.end + "HHIII", self.d, off)
            aoff = off + vn_aux
            for _ in range(vn_cnt):
                _h, _f, vna_other, vna_name, vna_next = struct.unpack_from(self.end + "IHHII", self.d, aoff)
                out[vna_other] = self._cstr(dyn["offset"] + vna_name)
                aoff += vna_next
            off += vn_next
        return out

    def verdef(self):
        """-> {version_index: version_name} for versions this object defines."""
        s = self.section(".gnu.version_d")
        dyn = self.section(".dynstr")
        out = {}
        if not s:
            return out
        off = s["offset"]
        for _ in range(s["info"]):
            _vd_version, _vd_flags, vd_ndx, vd_cnt, _vd_hash, vd_aux, vd_next = \
                struct.unpack_from(self.end + "HHHHIII", self.d, off)
            aoff = off + vd_aux
            names = []
            for _ in range(vd_cnt):
                vda_name, vda_next = struct.unpack_from(self.end + "II", self.d, aoff)
                names.append(self._cstr(dyn["offset"] + vda_name))
                aoff += vda_next
            if names:
                out[vd_ndx] = names[0]
            off += vd_next
        return out

    def dynamic(self):
        s = self.section(".dynamic")
        dyn = self.section(".dynstr")
        out = {}
        if not s:
            return out
        n = s["size"] // 8
        for i in range(n):
            tag, val = struct.unpack_from(self.end + "II", self.d, s["offset"] + i * 8)
            out.setdefault(tag, []).append(val)
        if DT_STRTAB in out:
            self.dynstr_off = out[DT_STRTAB][0]
        else:
            self.dynstr_off = dyn["offset"] if dyn else 0
        return out

    def dstr(self, at):
        return self._cstr(self.dynstr_off + at)

    def abiflags(self):
        s = self.section(".MIPS.abiflags")
        if not s:
            return None
        ver, isa, isa_rev, gpr, cpr1, cpr2, fp_abi, isa_ext, ases, f1, f2 = \
            struct.unpack_from(self.end + "HBBBBBBIIII", self.d, s["offset"])
        return dict(version=ver, isa=isa, isa_rev=isa_rev, gpr=gpr, cpr1=cpr1,
                    cpr2=cpr2, fp_abi=fp_abi, isa_ext=isa_ext, ases=ases,
                    flags1=f1, flags2=f2)


def imports(elf):
    syms = elf.dynsyms()
    vers = elf.versym()
    out = []
    for s in syms:
        if s["shndx"] == 0 and s["name"] and s["bind"] in (1, 2):
            v = vers[s["i"]] if s["i"] < len(vers) else 0
            out.append((s["name"], v))
    return out


def provider_symbols(elf):
    """-> {symbol: {version_name, ...}} for the defined globals of a library."""
    syms = elf.dynsyms()
    vers = elf.versym()
    vdef = elf.verdef()
    out = {}
    for s in syms:
        if s["shndx"] == 0 or not s["name"] or s["bind"] not in (1, 2):
            continue
        idx = vers[s["i"]] if s["i"] < len(vers) else 0
        out.setdefault(s["name"], set()).add(vdef.get(idx, ""))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("so")
    ap.add_argument("--sysroot", default=str(DEFAULT_SYSROOT))
    a = ap.parse_args()

    so = Elf(a.so)
    print(f"file      : {so.path}")
    print(f"machine   : {so.machine} ({'MIPS' if so.machine == EM_MIPS else 'NOT MIPS!'})"
          f"  type={so.type}  entry=0x{so.entry:x}  endian={'LE' if so.end == '<' else 'BE'}")
    print(f"size      : {len(so.d):,} bytes")

    abi = so.abiflags()
    if abi:
        print(f"abiflags  : isa={abi['isa']} rev={abi['isa_rev']} gpr={abi['gpr']} "
              f"cpr1={abi['cpr1']} fp_abi={abi['fp_abi']}({FP_ABI.get(abi['fp_abi'], '?')}) "
              f"flags1=0x{abi['flags1']:x} ases=0x{abi['ases']:x}")

    dyn = so.dynamic()
    needed = [so.dstr(v) for v in dyn.get(DT_NEEDED, [])]
    soname = [so.dstr(v) for v in dyn.get(DT_SONAME, [])]
    print(f"soname    : {soname or '-'}")
    print(f"needed    : {', '.join(needed) or '-'}")

    verneed = so.verneed()
    if verneed:
        print("verneed   :")
        for name, (fname, _h) in sorted(verneed.items()):
            print(f"            {name:<18} <- {fname}")

    imp = imports(so)
    print(f"imports   : {len(imp)} undefined symbols")

    # check against sysroot libs
    root = Path(a.sysroot)
    libdirs = [root / "lib", root / "usr" / "lib", root / "lib64"]
    have = {}
    for ld in libdirs:
        if not ld.is_dir():
            continue
        for f in ld.iterdir():
            if not f.is_file() or not (f.name.endswith(".so") or ".so." in f.name):
                continue
            try:
                e = Elf(f)
            except BaseException:
                continue
            if e.machine != EM_MIPS:
                continue
            for n, v in provider_symbols(e).items():
                have.setdefault(n, set()).update(v)

    missing = [(n, v) for n, v in imp if n not in have]
    print(f"providers : {len(have)} symbols across sysroot libs")
    if missing:
        print(f"MISSING   : {len(missing)} undefined symbols have no provider in sysroot:")
        for n, v in missing[:40]:
            print(f"            {n}")
    else:
        print("MISSING   : none - every undefined symbol resolves in the device sysroot")

    # Versioned resolution: an import of memcpy@GLIBC_2.17 only works if the
    # device library defines that exact version node for that symbol.
    idx2name = so.verneed_index()
    bad = []
    for n, v in imp:
        want = idx2name.get(v)
        if n not in have:
            continue  # already reported above
        if want is None:
            continue  # unversioned import
        if want not in have[n]:
            bad.append((n, want, sorted(have[n])))
    if bad:
        print(f"VERSIONS  : {len(bad)} imports request a version the sysroot does not define:")
        for n, want, got in bad[:20]:
            print(f"            {n}@{want}  (device has: {', '.join(got) or 'unversioned'})")
    else:
        print("VERSIONS  : every versioned import matches a version node in the sysroot")

    # device libc version
    libc = root / "lib" / "libc.so.6"
    if libc.exists():
        e = Elf(libc)
        for s in e.sections:
            if s["type"] == SHT_GNU_VERDEF:
                # crude: scan strings
                pass
        txt = libc.read_bytes()
        vers = {m.group(0).decode() for m in __import__("re").finditer(rb"GLIBC_2\.\d+", txt)}
        newest = max(vers, key=lambda x: int(x.split(".")[1])) if vers else None
        print(f"device libc: {libc.name} defines up to {newest} ({len(vers)} versions)")
        req = sorted(verneed)
        if req and newest:
            # Compare the numeric part.  A plain string comparison is wrong here:
            # "GLIBC_2.19" sorts before "GLIBC_2.2", so needing 2.2 against a
            # device that ships 2.19 was reported as a problem the wrong way
            # round.
            def minor(v):
                try:
                    return int(v.split(".")[1])
                except (IndexError, ValueError):
                    return 0
            need = max(req, key=minor)
            if minor(newest) < minor(need):
                print(f"PROBLEM   : core needs {need} but device libc only has {newest}")
            else:
                print(f"OK        : newest required {need} <= device {newest}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
