#!/usr/bin/env python3
"""Collect the DOL symbols an --ap build must keep when it dead-strips main.dol (configure.py --ap-strip).

mwld drops every DOL function/data no root reaches. The matching build's FORCEACTIVE list (dtk)
keeps far more than anything loaded needs; this writes the real root set instead:
  * every DOL global any area REL imports (their link inputs, from build.ninja) - the unit packs
    are built from those same objects;
  * the apworld's dol_symbols.keys;
  * every symbol in .init, .ctors, .dtors: startup code and the low-memory AP block (.init must not
    change size or the AP block would move).
The AP C (src/ap) is part of the DOL link, so what it uses is reached from the game's own roots.
Statics can't be listed (FORCEACTIVE takes names); the apworld's are only checked (dol_symbols.py fails
loudly if one is gone).

    python ap/tools/dol_roots.py [--apworld <worlds/ttyd>] -o ap/dol_roots.txt
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

sys.path.insert(0, str(Path(__file__).parent))
from dol_symbols import ROOT  # noqa: E402


def decomp_globals(objects: list[Path]) -> set[str]:
    out = set()
    for obj in objects:
        with open(obj, "rb") as f:
            symtab = ELFFile(f).get_section_by_name(".symtab")
            for s in symtab.iter_symbols() if symtab else []:
                if s.name and s["st_shndx"] != "SHN_UNDEF" and s["st_info"]["bind"] in ("STB_GLOBAL", "STB_WEAK"):
                    out.add(s.name)
    return out


def link_inputs() -> dict[str, list[str]]:
    lines = (ROOT / "build.ninja").read_text(encoding="utf-8").split("\n")
    out, i = {}, 0
    while i < len(lines):
        m = re.match(r"^build (\S+\.(?:elf|plf)): (?:ap_)?link (.*)$", lines[i])
        if m:
            target, rest, objs = m[1], m[2], []
            while True:
                cont = rest.endswith("$")
                part = rest.rstrip("$").strip()
                if "|" in part:
                    objs += part.split("|")[0].split()
                    break
                objs += part.split()
                if not cont:
                    break
                i += 1
                rest = lines[i]
            out[target] = [o.replace("$:", ":") for o in objs]
        i += 1
    return out


def undefined(path: Path) -> set[str]:
    with open(path, "rb") as f:
        st = ELFFile(f).get_section_by_name(".symtab")
        return {s.name for s in st.iter_symbols() if s.name and s["st_shndx"] == "SHN_UNDEF"} if st else set()


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--apworld", type=Path, default=ROOT.parents[1] / "ArchipelagoMainMLSS/worlds/ttyd")
    ap.add_argument("-o", "--out", type=Path, default=ROOT / "ap/dol_roots.txt")
    a = ap.parse_args()

    links = link_inputs()
    dol_link = next(k for k in links if k.endswith("MarioSt.elf"))
    dol_objs = [ROOT / p for p in links[dol_link]]
    globals_ = decomp_globals(dol_objs)
    roots: dict[str, str] = {}  # name -> why
    statics: dict[str, str] = {}

    # area RELs (and the unit packs, built from the same objects)
    for target, objs in links.items():
        if target == dol_link:
            continue
        for p in objs:
            for n in undefined(ROOT / p) & globals_:
                roots.setdefault(n, f"REL {Path(target).stem}")
    # the apworld (Rom.py, client)
    for line in (a.apworld / "data/dol_symbols.keys").read_text(encoding="utf-8").splitlines():
        key = line.split("#", 1)[0].strip()
        if key:
            (statics if ":" in key else roots).setdefault(key, "apworld")
    # startup code and the low-memory block: everything in .init/.ctors/.dtors
    for o in dol_objs:
        with open(o, "rb") as f:
            e = ELFFile(f)
            names = {i: s.name for i, s in enumerate(e.iter_sections())}
            for s in e.get_section_by_name(".symtab").iter_symbols():
                if (s.name and isinstance(s["st_shndx"], int) and s["st_info"]["bind"] != "STB_LOCAL"
                        and names.get(s["st_shndx"], "").startswith((".init", ".ctors", ".dtors"))):
                    roots.setdefault(s.name, names[s["st_shndx"]])
    roots.setdefault("__start", "entry")

    lines = ["# Roots of the --ap DOL link when dead-stripping (ap/tools/dol_roots.py). One global per line;",
             "# statics the apworld uses are listed as comments (checked, not forced)."]
    lines += [f"{n}  # {why}" for n, why in sorted(roots.items())]
    lines += [f"# static {k}  ({why})" for k, why in sorted(statics.items())]
    a.out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{len(roots)} roots, {len(statics)} statics to check -> {a.out}")


if __name__ == "__main__":
    main()
