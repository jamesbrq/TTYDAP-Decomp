#!/usr/bin/env python3
"""Link the mod's ttyd.<ver>.lst names to decomp symbols, and regenerate the lst.

The mod (TTYDAP/rel) imports REL symbols through lines of the form
    <module id>,<section>,<offset>:<name>
written against the original game. The decomp gives the same objects their
original names (usually without the area prefix, and often static), so the
link is made on (section, offset) in the *vanilla* build. After a REL is
rebuilt from modified source, `regen` rewrites that module's lines with the
offsets from the modded build.

    python ap/tools/lstmap.py show  <lst> <module id> <vanilla.plf> [names...]
    python ap/tools/lstmap.py regen <lst> <module id> <vanilla.plf> <modded.plf> -o <out.lst>
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

# "9,5,00001B78:name" (include/ttyd.us.lst) or "0x9,5,1b78:name" (the build's temp.us.lst)
LINE = re.compile(r"^((?:0x)?[0-9A-Fa-f]+),(\d+),([0-9A-Fa-f]+):(\S+)\s*$")  # module id is hex


def plf_symbols(path: Path) -> tuple[dict[tuple[int, int], list[str]], dict[str, tuple[int, int, int]]]:
    """(section, offset) -> names, and name -> (section, offset, size), section numbers as in the REL."""
    with open(path, "rb") as f:
        elf = ELFFile(f)
        at: dict[tuple[int, int], list[str]] = {}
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
            # statics are qualified by their unit: the same name can be local to several units
            name = f"{unit}:{sym.name}" if sym["st_info"]["bind"] == "STB_LOCAL" else sym.name
            at.setdefault((sh, sym["st_value"]), []).append(name)
            by_name[name] = (sh, sym["st_value"], sym["st_size"])
    return at, by_name


def read_lst(path: Path):
    for raw in path.read_text(encoding="utf-8").splitlines():
        m = LINE.match(raw)
        yield raw, (m and (int(m[1], 16), int(m[2]), int(m[3], 16), m[4]))


def link(lst: Path, module: int, vanilla: Path) -> dict[str, str]:
    """lst name -> decomp name, for one module."""
    at, _ = plf_symbols(vanilla)
    out: dict[str, str] = {}
    for _, p in read_lst(lst):
        if p and p[0] == module:
            names = at.get((p[1], p[2]))
            if names:
                # prefer the name that matches the lst name's tail
                names = sorted(names, key=lambda n: (not p[3].endswith(n.split(":")[-1]), n))
                out[p[3]] = names[0]
    return out


def main() -> None:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("show")
    s.add_argument("lst", type=Path)
    s.add_argument("module", type=lambda x: int(x, 16), help="module id (hex, as in the lst)")
    s.add_argument("vanilla", type=Path)
    s.add_argument("names", nargs="*")
    r = sub.add_parser("regen")
    r.add_argument("lst", type=Path)
    r.add_argument("module", type=lambda x: int(x, 16), help="module id (hex, as in the lst)")
    r.add_argument("vanilla", type=Path)
    r.add_argument("modded", type=Path)
    r.add_argument("-o", "--out", type=Path, required=True)
    a = ap.parse_args()

    mapping = link(a.lst, a.module, a.vanilla)
    if a.cmd == "show":
        for _, p in read_lst(a.lst):
            if p and p[0] == a.module and (not a.names or p[3] in a.names):
                print(f"{p[3]:50s} {mapping.get(p[3], '<unmatched>')}")
        return

    _, modded = plf_symbols(a.modded)
    v_at, v_by = plf_symbols(a.vanilla)

    def section_bytes(path: Path, shndx: int) -> bytes:
        with open(path, "rb") as f:
            return ELFFile(f).get_section(shndx).data()

    def by_neighbour(sec: int, off: int):
        """An anonymous object (a string literal): place it at the same distance from the nearest
        named vanilla symbol before it, and accept that only if the bytes there are the same."""
        vb, mb = section_bytes(a.vanilla, sec), section_bytes(a.modded, sec)
        end = vb.index(b"\0", off) + 1 if b"\0" in vb[off:off + 256] else off + 4
        want = vb[off:end]
        prev = max(((o, n) for (sh, o), ns in v_at.items() for n in ns if sh == sec and o <= off and n in modded),
                   default=None)
        if prev is not None:
            new_off = modded[prev[1]][1] + (off - prev[0])
            if mb[new_off:new_off + len(want)] == want:
                return sec, new_off
        # no usable neighbour (.rodata string pools have no names): take the bytes if they occur
        # exactly once in both builds
        if len(want) >= 4 and vb.count(want) == 1 and mb.count(want) == 1:
            return sec, mb.index(want)
        return None

    lines, missing = [], []
    for raw, p in read_lst(a.lst):
        if not p or p[0] != a.module:
            lines.append(raw)
            continue
        dname = mapping.get(p[3])
        new = modded.get(dname) if dname else by_neighbour(p[1], p[2])
        if new is None:
            missing.append(p[3])
            lines.append(raw)
            continue
        if (new[0], new[1]) == (p[1], p[2]):
            lines.append(raw)  # unchanged: keep the line as written
        else:
            if raw.startswith("0x"):
                lines.append(f"0x{p[0]:x},{new[0]},{new[1]:x}:{p[3]}")
            else:
                lines.append(f"{p[0]:X},{new[0]},{new[1]:08X}:{p[3]}")
    a.out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    if missing:
        print(f"{len(missing)} module-{a.module} names left at their vanilla offsets:", file=sys.stderr)
        for n in missing:
            print(f"  {n}", file=sys.stderr)


if __name__ == "__main__":
    main()
