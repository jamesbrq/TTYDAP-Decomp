#!/usr/bin/env python3
"""Show where one of the AP mod's raw DOL patches lands: the vanilla instructions of the function
around a word index, from the vanilla split object (build/G8ME01/obj, with relocations), so the
patched instruction can be found in the decomp's C.

    python ap/tools/patch_site.py <target> <index> [<index> ...] [-c N]
target: a mod lst name (main_winLogMain), a decomp name, or apdol:<unit>__<symbol>
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from dol_hooks import ELF, ROOT, lst_addresses  # noqa: E402
from ap_ldscript import SymbolTable, parse_apdol  # noqa: E402

OBJDUMP = ROOT / "build/binutils/powerpc-eabi-objdump.exe"
OBJ = ROOT / "build/G8ME01/obj"


def text_splits():
    out, cur = [], None
    for line in (ROOT / "config/G8ME01/splits.txt").read_text().splitlines():
        if line and not line[0].isspace() and line.endswith(":"):
            cur = line[:-1]
        m = re.match(r"\s+\.text\s+start:0x([0-9A-F]+) end:0x([0-9A-F]+)", line)
        if m and cur:
            out.append((cur, int(m[1], 16), int(m[2], 16)))
    return out


def locate(target: str, syms: SymbolTable, lst: dict[str, int]):
    if target.startswith("apdol:"):
        unit, sym = parse_apdol("apdol_" + target[6:])
        addr = syms.by_key.get((unit, sym)) or syms.by_key.get(("", sym))
    else:
        addr = lst.get(target) or syms.by_key.get(("", target))
    if addr is None:
        sys.exit(f"{target}: unknown")
    return addr, syms.containing(addr)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("target")
    ap.add_argument("index", nargs="*", type=int)
    ap.add_argument("-c", type=int, default=6)
    ap.add_argument("--all", action="store_true")
    a = ap.parse_args()
    syms = SymbolTable(ELF)
    addr, (unit, name, off) = locate(a.target, syms, lst_addresses())
    objs = [OBJ / (u[:-2] + ".o") for u, lo, hi in text_splits() if lo <= addr < hi]
    unit = objs[0].stem if objs else unit
    if len(objs) != 1:
        sys.exit(f"{unit} ({name}+0x{off:X}): {len(objs)} objects")
    out = subprocess.run([str(OBJDUMP), "-dr", "--no-show-raw-insn", str(objs[0])],
                         capture_output=True, text=True).stdout
    # the function's lines
    m = re.search(rf"^[0-9a-f]+ <{re.escape(name)}>:\n(.*?)(?=\n\n|\Z)", out, re.S | re.M)
    if not m:
        sys.exit(f"{name} not in {objs[0]}")
    insns = []  # (word offset in function, text incl. reloc lines)
    base = None
    for line in m[1].split("\n"):
        im = re.match(r"^\s*([0-9a-f]+):\s*(.*)$", line)
        if im and im[2].startswith("R_PPC"):
            insns[-1][1] += "    " + im[2].replace("	", " ")
        elif im:
            o = int(im[1], 16)
            if base is None:
                base = o
            insns.append([(o - base) // 4, im[2]])
        elif insns and line.strip():
            insns[-1][1] += "    " + line.strip()
    print(f"{a.target} = {unit}:{name}+0x{off:X} (0x{addr:08X}); {len(insns)} words")
    start = off // 4
    marks = {start + i for i in a.index}
    if a.all:
        show = set(range(len(insns)))
    else:
        show = set()
        for i in marks:
            show |= set(range(i - a.c, i + a.c + 1))
    prev = None
    for idx, text in insns:
        if idx not in show:
            continue
        if prev is not None and idx != prev + 1:
            print("   ...")
        mark = ">>" if idx in marks else "  "
        print(f"{mark} [{idx - start:4}] {text}")
        prev = idx


if __name__ == "__main__":
    main()
