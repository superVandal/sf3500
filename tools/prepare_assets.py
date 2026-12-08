#!/usr/bin/env python3
"""Prepare the released assets for the portable build.

Currently handles line endings only.

Line endings: the archive was normalised to Unix endings and git checks it out
as CRLF.  Star Fighter's text decoder scans for 0x0d and stops at '#', so with
LF or CRLF it walks off the buffer.  This restores CR.

Byte order is NOT handled here.  The 3DO is big-endian and the structures are
stored as big-endian words, but a blanket 32-bit swap corrupts the `char`
arrays embedded in those same structures (mission.planettype becomes "capS").
Converting requires a type-aware pass driven by the struct definitions - see
PORT_STATUS.md.

Run after a fresh clone:  python tools/prepare_assets.py
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEXT = ROOT / "sf" / "SF_Resources" / "Text"


def main():
    if not TEXT.is_dir():
        raise SystemExit(f"missing {TEXT}")
    changed = total = 0
    for p in sorted(TEXT.rglob("*")):
        if not p.is_file():
            continue
        total += 1
        b = p.read_bytes()
        if b"\r" not in b and b"\n" not in b:
            continue
        n = b.replace(b"\r\n", b"\n").replace(b"\r", b"\n").replace(b"\n", b"\r")
        if n != b:
            p.write_bytes(n)
            changed += 1
    print(f"normalised {changed}/{total} text assets to CR line endings")


if __name__ == "__main__":
    main()
