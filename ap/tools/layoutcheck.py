#!/usr/bin/env python3
"""Check that the AP build of main.dol keeps the vanilla layout (configure.py --ap-mod).

  1. every symbol of the vanilla MarioSt.elf has the same address and size in the AP build
     (statics compared per unit);
  2. the vanilla DOL's sections are byte-identical in the AP DOL, apart from an allowed list of
     words (the boot call in marioStInit);
  3. the AP DOL's extra sections lie after the vanilla ones.

    python ap/tools/layoutcheck.py build/ap_baseline/MarioSt.elf build/G8ME01/MarioSt.elf \
        build/ap_baseline/MarioSt.dol build/G8ME01/MarioSt.dol
"""

from __future__ import annotations

import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

# Words allowed to differ: (source file or "" for globals, symbol, offset into it).
#  * the bl in marioStInit now calls ap_boot;
#  * error_handler.c's crash-screen text scale (0.66f instead of 0.8f, AP_MOD).
ALLOWED = [("", "marioStInit", 0x308), ("error_handler.c", "@301", 0)]

# Linker-generated symbols that move: the stack and arena start after the mod's .ap section, and
# mwld's startup tables at the end of .init get one more entry (inside .init's 16 bytes of slack).
# Code may differ where it loads one of these (lis/addi/ori halves of the old -> new address).
LINKER_SYMBOLS = {"_stack_end", "_stack_addr", "_db_stack_addr", "_db_stack_end", "__ArenaLo",
                  "_rom_copy_info", "_bss_init_info", "_f_sbss2"}


def ha(x: int) -> int:
    return ((x >> 16) + ((x >> 15) & 1)) & 0xFFFF


def loads_moved_symbol(old: int, new: int, moves: list[tuple[int, int]]) -> bool:
    """old -> new is the same lis/addi/ori with the immediate following a moved symbol."""
    if (old ^ new) & 0xFFFF0000:
        return False
    op = old >> 26
    for a, b in moves:
        if op == 15 and (old & 0xFFFF, new & 0xFFFF) in ((ha(a), ha(b)), (a >> 16, b >> 16)):  # lis (@ha / @h)
            return True
        if op in (14, 24) and (old & 0xFFFF, new & 0xFFFF) == (a & 0xFFFF, b & 0xFFFF):  # addi/ori
            return True
    return False


def symbols(path: Path) -> dict[tuple[str, str], tuple[int, int]]:
    out = {}
    with open(path, "rb") as f:
        unit = ""
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            t = s["st_info"]["type"]
            if t == "STT_FILE":
                unit = s.name
                continue
            if not s.name or t == "STT_SECTION" or s["st_shndx"] == "SHN_UNDEF":
                continue
            key = (unit if s["st_info"]["bind"] == "STB_LOCAL" else "", s.name)
            out[key] = (s["st_value"], s["st_size"])
    return out


def dol_sections(path: Path) -> list[tuple[int, bytes]]:
    b = path.read_bytes()
    offs = struct.unpack_from(">18I", b, 0)
    addrs = struct.unpack_from(">18I", b, 0x48)
    sizes = struct.unpack_from(">18I", b, 0x90)
    return [(addrs[i], b[offs[i]: offs[i] + sizes[i]]) for i in range(18) if sizes[i]]


def main() -> None:
    v_elf, a_elf, v_dol, a_dol = map(Path, sys.argv[1:5])
    vs, as_ = symbols(v_elf), symbols(a_elf)
    moved_all = [(k, vs[k], as_.get(k)) for k in vs if as_.get(k) != vs[k]]
    moved = [m for m in moved_all if m[0][1] not in LINKER_SYMBOLS]
    moves = [(v[0], a[0]) for k, v, a in moved_all if k[1] in LINKER_SYMBOLS and a]
    print(f"symbols: {len(vs)} vanilla, {len(moved)} moved or missing "
          f"(+{len(moved_all) - len(moved)} linker-generated, expected), {len(set(as_) - set(vs))} new")
    for k, v, a in moved[:20]:
        print(f"  {k[0] + ':' if k[0] else ''}{k[1]}: 0x{v[0]:08X}/{v[1]:#x} -> "
              + (f"0x{a[0]:08X}/{a[1]:#x}" if a else "missing"))

    allowed = set()
    for unit, name, off in ALLOWED:
        addr = vs[(unit, name)][0] + off
        allowed.add(addr)
    # the startup tables, from _rom_copy_info to the start of .text
    tables_lo = vs[("", "_rom_copy_info")][0]
    tables_hi = min(addr for addr, _ in dol_sections(v_dol) if addr > tables_lo)
    vsec, asec = dol_sections(v_dol), dol_sections(a_dol)
    amap = {addr: data for addr, data in asec}
    diffs = []
    for addr, data in vsec:
        other = amap.get(addr)
        if other is None or len(other) < len(data):
            diffs.append(f"section 0x{addr:08X} missing or shorter in the AP DOL")
            continue
        for i in range(0, len(data), 4):
            w = addr + i
            if data[i: i + 4] == other[i: i + 4] or w in allowed or tables_lo <= w < tables_hi:
                continue
            if not loads_moved_symbol(int.from_bytes(data[i:i+4], "big"), int.from_bytes(other[i:i+4], "big"), moves):
                diffs.append(f"0x{addr + i:08X}: {data[i:i+4].hex()} -> {other[i:i+4].hex()}")
        if len(other) != len(data):
            diffs.append(f"section 0x{addr:08X} size {len(data):#x} -> {len(other):#x}")
    vend = max(addr + len(d) for addr, d in vsec)
    extra = [(addr, len(d)) for addr, d in asec if addr not in {a for a, _ in vsec}]
    early = [f"0x{a:08X}" for a, _ in extra if a < vend]
    print(f"DOL: {len(vsec)} vanilla sections, {len(diffs)} differences outside the allowed words; "
          f"extra sections {', '.join(f'0x{a:08X}+{n:#x}' for a, n in extra)}")
    for d in diffs[:60]:
        print(f"  {d}")
    if early:
        print(f"  extra sections before the end of the vanilla ones: {early}")
    sys.exit(1 if moved or diffs or early else 0)


if __name__ == "__main__":
    main()
