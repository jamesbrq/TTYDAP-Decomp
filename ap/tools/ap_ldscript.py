#!/usr/bin/env python3
"""Make the AP build's DOL linker script from the one dtk generates (configure.py --ap-mod).

  * the mod's section (.ap, from ap_mod.o) goes after the last vanilla section;
  * the stack and the arena start after it instead of after .sbss2;
  * names the mod imports that no DOL object defines globally become absolute aliases:
      - apdol_<unit>__<symbol> (include/ap_dol.h in the mod): that decomp symbol, static or global;
      - names from the mod's lst (`ADDR:name`): the decomp symbol at that vanilla address, plus the
        offset into it.
    Their values come from a linked MarioSt.elf (`current`): the vanilla build at first, then the
    ELF the link produced, so they follow the symbols when the DOL layout changes. ap_relink.py
    links again if the first link moved one (aliases take no space, so the layout stays put).

    python ap/tools/ap_ldscript.py <ldscript.lcf> <ap_mod.o> <ttyd.us.lst> @<dol objects.rsp> -o <out.lcf>
"""

from __future__ import annotations

import argparse
import bisect
import re
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[2]
VANILLA_ELF = ROOT / "build/ap_baseline/MarioSt.elf"

# One section: mwld adds a 12-byte _rom_copy_info entry per section at the end of .init, and the
# vanilla .init has only 16 bytes of slack before .text (TTYDAP rel/ap_mod.ld)
AP_SECTIONS = [".ap ALIGN(0x20):{}"]
ALIAS_MARK = "/* ap_mod.o imports the decomp doesn't define globally */"


def referenced_undefined(obj: Path) -> set[str]:
    """Undefined symbols of the object that a relocation uses (a bare `.global x` doesn't count)."""
    with open(obj, "rb") as f:
        elf = ELFFile(f)
        syms = list(elf.get_section_by_name(".symtab").iter_symbols())
        used = set()
        for sec in elf.iter_sections():
            if sec["sh_type"] in ("SHT_RELA", "SHT_REL"):
                for r in sec.iter_relocations():
                    s = syms[r["r_info_sym"]]
                    if s["st_shndx"] == "SHN_UNDEF" and s.name:
                        used.add(s.name)
    return used


def decomp_globals(objects: list[Path]) -> set[str]:
    out = set()
    for obj in objects:
        if obj.name == "ap_mod.o":
            continue
        with open(obj, "rb") as f:
            symtab = ELFFile(f).get_section_by_name(".symtab")
            for s in symtab.iter_symbols() if symtab else []:
                if s.name and s["st_shndx"] != "SHN_UNDEF" and s["st_info"]["bind"] in ("STB_GLOBAL", "STB_WEAK"):
                    out.add(s.name)
    return out


def lst_dol_addresses(lst: Path) -> dict[str, int]:
    out = {}
    for line in lst.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.match(r"^([0-9A-Fa-f]{8}):(\S+)$", line.strip())
        if m:
            out[m[2]] = int(m[1], 16)
    return out


class SymbolTable:
    """(unit, name) -> address of a linked MarioSt.elf (unit '' for globals), and address lookup."""

    def __init__(self, elf: Path):
        self.by_key: dict[tuple[str, str], int] = {}
        self.sized = []
        unit = ""
        with open(elf, "rb") as f:
            for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
                if s["st_info"]["type"] == "STT_FILE":
                    unit = Path(s.name).stem
                    continue
                if not s.name or s["st_shndx"] == "SHN_UNDEF" or s["st_info"]["type"] == "STT_SECTION":
                    continue
                local = s["st_info"]["bind"] == "STB_LOCAL"
                self.by_key.setdefault((unit if local else "", s.name), s["st_value"])
                if s["st_size"] and s["st_info"]["type"] in ("STT_FUNC", "STT_OBJECT"):
                    self.sized.append((s["st_value"], s["st_size"], s.name, unit if local else ""))
        self.sized.sort()
        self.starts = [x[0] for x in self.sized]

    def containing(self, addr: int):
        i = bisect.bisect_right(self.starts, addr) - 1
        if i >= 0 and self.sized[i][0] <= addr < self.sized[i][0] + self.sized[i][1]:
            v, _, name, unit = self.sized[i]
            return unit, name, addr - v
        return None


def lookup(table: "SymbolTable", unit: str, name: str):
    """A decomp symbol's address: the unit's static, else the global of that name (a static the AP port made
    global, ap/PLAN-mod-port.md), else None."""
    if (unit, name) in table.by_key:
        return table.by_key[(unit, name)]
    return table.by_key.get(("", name))


def parse_apdol(name: str) -> tuple[str, str]:
    rest = name[len("apdol_"):]
    i = rest.index("__")
    return rest[:i], rest[i + 2:]


def alias_values(obj: Path, lst: Path, objects: list[Path], current: Path) -> tuple[dict[str, int], list[str]]:
    """Alias name -> value from the `current` linked ELF, and names that couldn't be resolved."""
    undefined = referenced_undefined(obj)
    globals_ = decomp_globals(objects)
    lst_addrs = lst_dol_addresses(lst)
    vanilla = SymbolTable(VANILLA_ELF)
    cur = vanilla if current.resolve() == VANILLA_ELF.resolve() else SymbolTable(current)
    values, missing = {}, []
    for name in sorted(undefined - globals_):
        if name.startswith("apdol_"):
            addr = lookup(cur, *parse_apdol(name))
            if addr is not None:
                values[name] = addr
            else:
                missing.append(name)
        elif name in lst_addrs:
            addr = lst_addrs[name]
            where = vanilla.containing(addr)
            if where is None:
                values[name] = addr  # no symbol there (e.g. the .init block): doesn't move
            elif lookup(cur, where[0], where[1]) is not None:
                values[name] = lookup(cur, where[0], where[1]) + where[2]
            else:
                missing.append(f"{name} ({where[0]}:{where[1]})")
        else:
            missing.append(name)
    return values, missing


def read_roots(path: Path) -> list[str]:
    return [l.split("#", 1)[0].strip() for l in path.read_text(encoding="utf-8").splitlines()
            if l.split("#", 1)[0].strip()]


def replace_aliases(text: str, values: dict[str, int]) -> str:
    """The same linker script with new alias values (ap_relink.py's second pass)."""
    nl = "\r\n" if "\r\n" in text else "\n"
    lines = text.split(nl)
    start = next(i for i, l in enumerate(lines) if ALIAS_MARK in l)
    end = start + 1
    while end < len(lines) and re.match(r"^\s*\S+ = 0x[0-9A-Fa-f]{8};", lines[end]):
        end += 1
    lines[start + 1:end] = [f"    {n} = 0x{v:08X};" for n, v in sorted(values.items())]
    return nl.join(lines)


def write_ldscript(src: Path, out: Path, values: dict[str, int], roots: list[str] | None = None) -> None:
    text = src.read_text(encoding="utf-8")
    nl = "\r\n" if "\r\n" in text else "\n"
    lines = text.split(nl)

    # 0. dead-stripping: only the real roots stay forced (ap/tools/dol_roots.py)
    if roots is not None:
        f = next(i for i, l in enumerate(lines) if l.strip() == "FORCEACTIVE")
        close = next(i for i in range(f, len(lines)) if lines[i].strip() == "}")
        lines[f + 2:close] = [f"    {n}" for n in roots]

    # 0b. DOL names the AP RELs import that this version's vanilla RELs don't (so dtk doesn't force them):
    # ap/dol_force_active.txt. A name the build doesn't define only draws mwld's "doesn't exist" warning.
    extra = ROOT / "ap/dol_force_active.txt"
    if extra.is_file():
        f = next(i for i, l in enumerate(lines) if l.strip() == "FORCEACTIVE")
        close = next(i for i in range(f, len(lines)) if lines[i].strip() == "}")
        have = {l.strip() for l in lines[f + 2:close]}
        lines[close:close] = [f"    {n}" for n in read_roots(extra) if n not in have]

    # 1. the mod's section after the last vanilla one (the line before .stack)
    stack = next(i for i, l in enumerate(lines) if l.strip().startswith(".stack "))
    indent = lines[stack][: len(lines[stack]) - len(lines[stack].lstrip())]
    lines[stack:stack] = [indent + s for s in AP_SECTIONS]

    # 2. stack after the mod
    i = next(i for i, l in enumerate(lines) if l.strip().startswith("_stack_end ="))
    lines[i] = lines[i][: lines[i].index("_stack_end")] + "_stack_end = ADDR(.ap) + SIZEOF(.ap);"

    # 3. aliases, inside SECTIONS (after __ArenaHi)
    j = next(i for i, l in enumerate(lines) if l.strip().startswith("__ArenaHi"))
    alias_lines = ["    " + ALIAS_MARK] + [f"    {n} = 0x{v:08X};" for n, v in sorted(values.items())]
    lines[j + 1: j + 1] = alias_lines
    out.write_text(nl.join(lines), encoding="utf-8")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("ldscript", type=Path)
    ap.add_argument("obj", type=Path)
    ap.add_argument("lst", type=Path)
    ap.add_argument("objects", help="@file listing the DOL's object files")
    ap.add_argument("-o", "--out", type=Path, required=True)
    ap.add_argument("--current", type=Path, default=VANILLA_ELF, help="linked ELF to take alias values from")
    ap.add_argument("--roots", type=Path, help="dead-strip: FORCEACTIVE only these (ap/dol_roots.txt)")
    a = ap.parse_args()
    objects = [Path(x) for x in Path(a.objects.lstrip("@")).read_text(encoding="utf-8").split()]
    values, missing = alias_values(a.obj, a.lst, objects, a.current)
    if missing:
        print(f"ap_ldscript: unresolved: {', '.join(missing[:20])}", file=sys.stderr)
    write_ldscript(a.ldscript, a.out, values, read_roots(a.roots) if a.roots else None)


if __name__ == "__main__":
    main()
