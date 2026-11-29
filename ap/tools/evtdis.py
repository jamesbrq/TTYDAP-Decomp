#!/usr/bin/env python3
"""Disassemble event scripts from a decomp PLF (partially linked REL ELF).

Prints every command of a script with the word index of its header (word N of `script[N]`).

    python ap/tools/evtdis.py build/G8ME01/gor/gor.plf garawaru_init mony_init_00
    python ap/tools/evtdis.py build/G8ME01/gor/gor.plf --at 0x1b78
"""

from __future__ import annotations

import argparse
import re
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

ROOT = Path(__file__).resolve().parents[2]


def load_opcodes() -> dict[int, str]:
    text = (ROOT / "include/manager/evtmgr.h").read_text(encoding="utf-8")
    return {int(v): n for n, v in re.findall(r"OPCODE_(\w+)\s*=\s*(\d+)", text)}


OPCODES = load_opcodes()

# (base, name) for the variable encodings, from include/evt/evt_cmd.h
VAR_BASES = [
    (30, "LW"), (50, "GW"), (70, "LF"), (90, "GF"), (110, "LSWF"),
    (130, "GSWF"), (150, "LSW"), (170, "GSW"), (190, "UW"), (210, "UF"),
]


def fmt_value(v: int) -> str:
    s = struct.unpack(">i", struct.pack(">I", v))[0]
    if s <= -250_000_000 and s > -270_000_000:
        return "NULLPTR" if s == -250_000_000 else f"PTR?{s}"
    if -250_000_000 < s <= -220_000_000:
        return f"FLOAT({(s + 230_000_000) / 1024.0:g})"
    for base, name in reversed(VAR_BASES):
        lo = -(base + 10) * 1_000_000
        if lo < s <= -(base - 10) * 1_000_000:
            return f"{name}({s + base * 1_000_000})"
    if -0x10000 < s < 0x10000:
        return str(s)
    return f"0x{v:08X}"


class Plf:
    def __init__(self, path: Path):
        self.f = open(path, "rb")
        self.elf = ELFFile(self.f)
        self.secs = {s.name: s for s in self.elf.iter_sections()}
        self.symtab = self.secs[".symtab"]
        self.syms = []  # (shndx, value, size, name)
        for sym in self.symtab.iter_symbols():
            if sym["st_info"]["type"] in ("STT_OBJECT", "STT_FUNC", "STT_NOTYPE") and isinstance(
                sym["st_shndx"], int
            ) and sym.name:
                self.syms.append((sym["st_shndx"], sym["st_value"], sym["st_size"], sym.name))
        self.by_name: dict[str, tuple] = {}
        for s in self.syms:
            self.by_name.setdefault(s[3], s)
        self.data_cache: dict[int, bytes] = {}
        self.relocs: dict[int, dict[int, tuple[str, int, int]]] = {}
        for sec in self.elf.iter_sections():
            if isinstance(sec, RelocationSection):
                target = sec["sh_info"]
                table = self.relocs.setdefault(target, {})
                for r in sec.iter_relocations():
                    sym = self.symtab.get_symbol(r["r_info_sym"])
                    table[r["r_offset"]] = (sym, r["r_addend"], r["r_info_type"])

    def data(self, shndx: int) -> bytes:
        if shndx not in self.data_cache:
            self.data_cache[shndx] = self.elf.get_section(shndx).data()
        return self.data_cache[shndx]

    def sym_at(self, shndx: int, off: int):
        best = None
        for s in self.syms:
            if s[0] == shndx and s[1] <= off < s[1] + max(s[2], 1):
                if best is None or s[2] < best[2]:
                    best = s
        return best

    def describe_reloc(self, shndx: int, off: int) -> str | None:
        r = self.relocs.get(shndx, {}).get(off)
        if r is None:
            return None
        sym, addend, _ = r
        tsec = sym["st_shndx"]
        target = sym["st_value"] + addend
        if sym.name and sym["st_info"]["type"] != "STT_SECTION":
            name = sym.name if addend == 0 else f"{sym.name}+0x{addend:X}"
        elif isinstance(tsec, int):
            inner = self.sym_at(tsec, target)
            name = (
                (inner[3] if target == inner[1] else f"{inner[3]}+0x{target - inner[1]:X}")
                if inner
                else f"{self.elf.get_section(tsec).name}+0x{target:X}"
            )
        else:
            name = f"?{sym.name}+0x{addend:X}"
        # Show string literals
        if isinstance(tsec, int):
            sec = self.elf.get_section(tsec)
            if sec.name.startswith((".rodata", ".data")) and (not sym.name or sym["st_info"]["type"] == "STT_SECTION" or name.startswith("@")):
                raw = self.data(tsec)[target : target + 64]
                end = raw.find(b"\0")
                if end > 0:
                    try:
                        txt = raw[:end].decode("shift_jis")
                        if txt.isprintable():
                            return f'"{txt}"'
                    except UnicodeDecodeError:
                        pass
        return f"&{name}"

    def words(self, shndx: int, off: int, size: int) -> list[int]:
        raw = self.data(shndx)[off : off + size]
        return list(struct.unpack(f">{len(raw) // 4}I", raw[: len(raw) // 4 * 4]))


def disasm(plf: Plf, shndx: int, off: int, size: int, out=sys.stdout) -> None:
    words = plf.words(shndx, off, size)
    i = 0
    depth = 0
    while i < len(words):
        hdr = words[i]
        op, argc = hdr & 0xFFFF, hdr >> 16
        name = OPCODES.get(op, f"OP_{op}")
        if name in ("END_IF", "END_SWITCH", "WHILE", "END_INLINE", "END_BROTHER", "ELSE", "CASE_END") or name.startswith("CASE_"):
            depth = max(depth - 1, 0)
        args = []
        for k in range(argc):
            if i + 1 + k >= len(words):
                break
            r = plf.describe_reloc(shndx, off + 4 * (i + 1 + k))
            args.append(r if r else fmt_value(words[i + 1 + k]))
        print(f"  [{i:4d}] {'  ' * depth}{name}({', '.join(args)})", file=out)
        if name.startswith(("IF_", "IFF_", "DO", "SWITCH", "INLINE_EVT", "BROTHER_EVT", "ELSE")) and name != "DO_BREAK" and name != "DO_CONTINUE" or name.startswith("CASE_") and name != "CASE_END":
            depth += 1
        i += 1 + argc
        if name == "END_SCRIPT":
            break


def qualified_symbols(path: Path) -> dict[str, tuple[int, int, int]]:
    """name -> (section, offset, size); statics as "<unit>:<name>" (the same name can be local to several units)."""
    with open(path, "rb") as f:
        elf = ELFFile(f)
        by_name: dict[str, tuple[int, int, int]] = {}
        unit = None
        for sym in elf.get_section_by_name(".symtab").iter_symbols():
            if sym["st_info"]["type"] == "STT_FILE":
                unit = sym.name
                continue
            sh = sym["st_shndx"]
            if not isinstance(sh, int) or not sym.name or sym["st_info"]["type"] == "STT_SECTION":
                continue
            if sym.name.startswith(("@", "...")):
                continue
            name = f"{unit}:{sym.name}" if sym["st_info"]["bind"] == "STB_LOCAL" else sym.name
            by_name[name] = (sh, sym["st_value"], sym["st_size"])
    return by_name


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("plf", type=Path)
    ap.add_argument("symbols", nargs="*", help="names, or <unit>:<name> for statics")
    ap.add_argument("--at", help="section offset (hex) inside .data")
    a = ap.parse_args()
    plf = Plf(a.plf)
    data_idx = plf.elf.get_section_index(".data")
    qualified = qualified_symbols(a.plf)
    targets = []
    for n in a.symbols:
        if n in qualified:
            sh, off, size = qualified[n]
            targets.append((sh, off, size, n))
            continue
        s = plf.by_name.get(n)
        if s is None:
            sys.exit(f"no symbol {n}")
        targets.append(s)
    if a.at:
        s = plf.sym_at(data_idx, int(a.at, 16))
        targets.append(s)
    for shndx, value, size, name in targets:
        print(f"{name}  @ {plf.elf.get_section(shndx).name}+0x{value:X}  size 0x{size:X} ({size // 4} words)")
        disasm(plf, shndx, value, size)


if __name__ == "__main__":
    main()
