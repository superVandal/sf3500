#!/usr/bin/env python3
"""Inventory the 3DO SDK surface used by Star Fighter.

Parses every function prototype in devkit/include/3do/*.h, then counts call
sites in the game sources. Output = the concrete work list for a POSIX shim.
"""
import re
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
INC = ROOT / "devkit" / "include" / "3do"
SRC = ROOT / "build3do" / "src"
OUT = ROOT / "analysis" / "sdk_surface.txt"

KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "do", "else",
            "case", "defined", "typedef", "struct", "union", "enum"}

PROTO = re.compile(r"([A-Za-z_]\w*)\s*\([^;{)]*\)\s*;")
CALL = re.compile(r"\b([A-Za-z_]\w*)\s*\(")


def scan_headers():
    decl = {}
    for h in sorted(INC.glob("*.h")):
        txt = h.read_text("latin-1", errors="replace")
        # strip comments to avoid matching prose
        txt = re.sub(r"/\*.*?\*/", " ", txt, flags=re.S)
        txt = re.sub(r"//[^\n]*", " ", txt)
        for m in PROTO.finditer(txt):
            name = m.group(1)
            if name in KEYWORDS or len(name) < 3:
                continue
            decl.setdefault(name, h.name)
    return decl


def scan_sources():
    uses = defaultdict(Counter)   # name -> Counter(file -> count)
    files = sorted(SRC.rglob("*.c"))
    for f in files:
        txt = f.read_text("latin-1", errors="replace")
        txt = re.sub(r"/\*.*?\*/", " ", txt, flags=re.S)
        txt = re.sub(r"//[^\n]*", " ", txt)
        for m in CALL.finditer(txt):
            uses[m.group(1)][f.name] += 1
    return uses, files


def main():
    decl = scan_headers()
    uses, files = scan_sources()

    hit = {n: c for n, c in uses.items() if n in decl}
    unknown = {n: c for n, c in uses.items() if n not in decl}

    by_header = defaultdict(list)
    for name, cnt in hit.items():
        by_header[decl[name]].append((name, sum(cnt.values()), len(cnt)))

    lines = []
    add = lines.append
    add(f"3DO SDK surface used by Star Fighter ({len(files)} C files)")
    add(f"headers parsed: {len(decl)} prototypes | distinct SDK functions called: {len(hit)}")
    add("")
    for hdr in sorted(by_header, key=lambda h: -sum(x[1] for x in by_header[h])):
        rows = sorted(by_header[hdr], key=lambda x: -x[1])
        add(f"## {hdr}  ({len(rows)} functions, {sum(r[1] for r in rows)} calls)")
        for name, cnt, nfiles in rows:
            add(f"   {cnt:5d}  {name:<32} ({nfiles} files)")
        add("")

    add("## Called but not declared in any SDK header (shim/custom)")
    for name, cnt in sorted(unknown.items(), key=lambda x: -sum(x[1].values())):
        total = sum(cnt.values())
        if total >= 2 and not name.startswith("_"):
            add(f"   {total:5d}  {name:<32} ({len(cnt)} files)")
    add("")

    # per-file dependency ranking
    add("## Per-file SDK call count (top 25)")
    per = []
    for f in files:
        n = 0
        for name, cnt in hit.items():
            n += cnt.get(f.name, 0)
        per.append((n, f.name))
    for n, name in sorted(per, reverse=True)[:25]:
        add(f"   {n:5d}  {name}")

    OUT.write_text("\n".join(lines), encoding="utf-8")
    print("\n".join(lines[:40]))
    print(f"\n... full report: {OUT}")


if __name__ == "__main__":
    main()
