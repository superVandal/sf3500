#!/usr/bin/env python3
"""Inventory the 26 ARM assembly files: exports, imports, size, and which
exported entry points are actually called from C.

The result is the transliteration work list for a native port: anything
exported and called from C must be reimplemented first; anything only used by
other .s files can be deferred.
"""
import re
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "build3do" / "src"
OUT = ROOT / "analysis" / "asm_inventory.txt"

MNEMONIC = re.compile(
    r"^\s*(ldr|str|mov|add|sub|cmp|b|bl|bx|ldm|stm|mul|mla|and|orr|eor|"
    r"tst|teq|rsb|adc|sbc|div|mvn|asr|lsl|lsr|ror|svc|swi|nop|mrs|msr|"
    r"smlal|umull|smull)\b", re.I)


def parse_file(p: Path):
    txt = p.read_text("latin-1", errors="replace")
    # join comma-continuation lines
    lines, buf = [], ""
    for raw in txt.splitlines():
        buf = (buf + " " + raw.strip()) if buf else raw
        if buf.rstrip().endswith(","):
            continue
        lines.append(buf)
        buf = ""
    if buf:
        lines.append(buf)

    exports, imports = [], []
    instrs, blanks, bytes_dcd = 0, 0, 0
    for ln in lines:
        s = ln.strip()
        if not s:
            blanks += 1
            continue
        m = re.match(r"(EXPORT|IMPORT)\s+(.*)", s, re.I)
        if m:
            names = [x.strip() for x in m.group(2).split(",") if x.strip()]
            (exports if m.group(1).upper() == "EXPORT" else imports).extend(names)
            continue
        if re.match(r"^\s*(DCD|DCB|DCW|DCQ|SPACE|%|ALIGN|AREA|END|GET|INCLUDE)\b",
                    s, re.I):
            if s.upper().startswith("DCD"):
                bytes_dcd += 1
            continue
        if s.startswith(";") or s.startswith("#"):
            continue
        if MNEMONIC.match(s):
            instrs += 1
    return exports, imports, instrs, len(lines)


def main():
    files = sorted(SRC.rglob("*.s"))
    csources = sorted(SRC.rglob("*.c"))
    ctext = "\n".join(f.read_text("latin-1", errors="replace") for f in csources)

    rows = []
    for f in files:
        ex, im, ins, total = parse_file(f)
        called = [e for e in ex if re.search(r"\b" + re.escape(e) + r"\s*\(", ctext)]
        rows.append({
            "file": f.name, "exports": ex, "imports": im,
            "instrs": ins, "lines": total, "called": called,
        })

    rows.sort(key=lambda r: -r["instrs"])
    total_ins = sum(r["instrs"] for r in rows)
    total_exp = sum(len(r["exports"]) for r in rows)
    total_called = sum(len(r["called"]) for r in rows)

    out = []
    add = out.append
    add(f"ARM assembly inventory - {len(files)} files, ~{total_ins} instructions")
    add(f"{total_exp} exported symbols, {total_called} of them called from C")
    add("")
    add(f"{'file':<22}{'instr':>7}{'exp':>5}{'imp':>5}{'fromC':>7}")
    add("-" * 46)
    for r in rows:
        add(f"{r['file']:<22}{r['instrs']:>7}{len(r['exports']):>5}"
            f"{len(r['imports']):>5}{len(r['called']):>7}")
    add("")
    add("## Exported symbols called from C (must be ported first)")
    for r in rows:
        if r["called"]:
            add(f"\n### {r['file']}  ({r['instrs']} instrs)")
            add("  " + ", ".join(sorted(r["called"])))
    add("")
    add("## Exported symbols with no C caller (asm-only, deferrable)")
    for r in rows:
        only = sorted(set(r["exports"]) - set(r["called"]))
        if only:
            add(f"\n### {r['file']}")
            add("  " + ", ".join(only))

    OUT.write_text("\n".join(out), encoding="utf-8")
    print("\n".join(out[:50]))
    print(f"\n... full report: {OUT}")


if __name__ == "__main__":
    main()
