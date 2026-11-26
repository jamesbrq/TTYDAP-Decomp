#!/usr/bin/env python3
"""Rewrite a DOL so the vanilla sections keep their vanilla file offsets and new sections go last.

dtk elf2dol writes all text sections before the data sections, so the AP build's extra text
section (.ap) would push every data section further into the file. The AP patcher (Rom.py)
patches main.dol by file offset (item table, heap sizes, seed data), so the AP DOL keeps the
vanilla file layout: same sections at the same offsets, extra sections appended at the end.

    python ap/tools/dol_tail.py <ap.dol> <vanilla.dol> [-o out.dol]   (default: in place)

Once the vanilla sections themselves change (the layout is free, ap/GUIDELINES.md), dtk's DOL is
kept as it is: .init stays first at file offset 0x100 (the low-memory block Rom.py writes by
offset), everything else Rom.py finds through data/dol_symbols.json and the DOL header.
"""

from __future__ import annotations

import argparse
import struct
from pathlib import Path


def header(b: bytes):
    offs = list(struct.unpack_from(">18I", b, 0))
    addrs = list(struct.unpack_from(">18I", b, 0x48))
    sizes = list(struct.unpack_from(">18I", b, 0x90))
    return offs, addrs, sizes


def keep_dtk(b: bytes, a) -> None:
    offs, addrs, sizes = header(b)
    first = min((offs[i], i) for i in range(18) if sizes[i])
    if first[0] != 0x100:
        raise SystemExit(f"the first section is at file offset {first[0]:#x}, not 0x100")
    if a.out:
        a.out.write_bytes(b)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("dol", type=Path)
    ap.add_argument("vanilla", type=Path)
    ap.add_argument("-o", "--out", type=Path)
    a = ap.parse_args()

    b = a.dol.read_bytes()
    offs, addrs, sizes = header(b)
    voffs, vaddrs, vsizes = header(a.vanilla.read_bytes())
    vanilla_at = {vaddrs[i]: (voffs[i], vsizes[i]) for i in range(18) if vsizes[i]}

    out = bytearray(b[:0x100])
    new_offs = [0] * 18
    # vanilla sections at their vanilla offsets (same address and size, or it isn't append-only)
    placed = []
    for i in range(18):
        if sizes[i] and addrs[i] in vanilla_at:
            voff, vsize = vanilla_at[addrs[i]]
            if vsize != sizes[i]:
                print(f"dol_tail: section 0x{addrs[i]:08X} changed size {vsize:#x} -> {sizes[i]:#x}; keeping dtk's layout")
                keep_dtk(b, a)
                return
            placed.append((voff, i))
    if any(vsizes[i] and vaddrs[i] not in {addrs[k] for k in range(18) if sizes[k]} for i in range(18)):
        print("dol_tail: vanilla sections moved; keeping dtk's layout")
        keep_dtk(b, a)
        return
    for voff, i in sorted(placed):
        if len(out) > voff:
            raise SystemExit(f"section 0x{addrs[i]:08X} overlaps the one before it")
        out += bytes(voff - len(out))
        out += b[offs[i]: offs[i] + sizes[i]]
        new_offs[i] = voff
    # new sections at the end, 32-byte aligned
    for i in range(18):
        if sizes[i] and addrs[i] not in vanilla_at:
            out += bytes(-len(out) % 0x20)
            new_offs[i] = len(out)
            out += b[offs[i]: offs[i] + sizes[i]]
    out += bytes(-len(out) % 0x20)
    struct.pack_into(">18I", out, 0, *new_offs)
    (a.out or a.dol).write_bytes(out)


if __name__ == "__main__":
    main()
