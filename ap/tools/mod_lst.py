#!/usr/bin/env python3
"""Write the lst the mod's subrels link against when the mod is in main.dol.

From the base lst (ttyd.us.lst, or relmapper's temp.us.lst) and the AP build's linked MarioSt.elf:
  * DOL lines (`ADDR:name`) are moved with their symbol: the vanilla address is looked up in the
    vanilla MarioSt.elf (decomp symbol + offset) and written at that symbol's address in the AP
    build, so the lst stays right when the DOL's layout changes;
  * REL lines get the 0x elf2rel wants on the module id (ttyd.us.lst writes `A,1,...`); mod.rel's
    own lines (`0x1000,...`, relmapper) are dropped;
  * the mod's symbols are added as DOL addresses, then every decomp DOL global the lst doesn't name
    yet, then the apdol_<unit>__<symbol> names (include/ap_dol.h) listed in --refs.

    python ap/tools/mod_lst.py <ttyd.us.lst> <ap_mod.o> <MarioSt.elf> -o <temp.us.lst>
        [--refs <TTYDAP rel>/include/generated/ap_dol_refs.inc] [--rename snprintf=ap_snprintf ...]

--rename: symbols build_dol_obj.py renamed in ap_mod.o; subrels still import them by the old name.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

sys.path.insert(0, str(Path(__file__).parent))
from ap_ldscript import VANILLA_ELF, SymbolTable, parse_apdol  # noqa: E402


def defined_globals(path: Path) -> dict[str, int]:
    out = {}
    with open(path, "rb") as f:
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if (s.name and s["st_shndx"] != "SHN_UNDEF" and s["st_info"]["bind"] in ("STB_GLOBAL", "STB_WEAK")
                    and s["st_info"]["type"] not in ("STT_SECTION", "STT_FILE")):
                out[s.name] = s["st_value"]
    return out


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("base_lst", type=Path)
    ap.add_argument("obj", type=Path)
    ap.add_argument("dol_elf", type=Path)
    ap.add_argument("-o", "--out", type=Path, required=True)
    ap.add_argument("--refs", type=Path, help="generated/ap_dol_refs.inc: apdol_* names to add")
    ap.add_argument("--rename", nargs="*", default=[], help="old=new")
    a = ap.parse_args()

    mod_names = set(defined_globals(a.obj))
    dol = defined_globals(a.dol_elf)
    vanilla = SymbolTable(VANILLA_ELF)
    cur = SymbolTable(a.dol_elf)
    lines, moved, lost = [], 0, []
    for l in a.base_lst.read_text(encoding="utf-8", errors="replace").splitlines():
        s = l.strip()
        if s.lower().startswith("0x1000,"):
            continue  # mod.rel's own symbols (relmapper output)
        m = re.match(r"^([0-9A-Fa-f]{8}):(\S+)$", s)
        if m:
            addr = int(m[1], 16)
            where = vanilla.containing(addr)
            if where:
                key = (where[0], where[1])
                if key in cur.by_key:
                    new = cur.by_key[key] + where[2]
                    moved += new != addr
                    s = f"{new:08X}:{m[2]}"
                else:
                    lost.append(f"{m[2]} ({where[0]}:{where[1]})")
                    continue  # gone from the DOL (dead-stripped): leave it out
            lines.append(s)
            continue
        m = re.match(r"^([0-9A-Fa-f]+),(\d+),([0-9A-Fa-f]+):(\S+)$", s)
        if m and not s.lower().startswith("0x"):
            s = f"0x{m[1]},{m[2]},{m[3]}:{m[4]}"
        lines.append(s)
    lines.append("//")
    lines.append("// The Archipelago mod in main.dol (ap/tools/mod_lst.py)")
    for name in sorted(mod_names):
        lines.append(f"{dol[name]:08X}:{name}")
    named = {l.split(":", 1)[1] for l in lines if ":" in l and not l.startswith("//")}
    extra = 0
    for name, addr in sorted(dol.items()):
        if name not in named and name not in mod_names and not name.startswith(("@", "...", "_f_", "_e_")):
            lines.append(f"{addr:08X}:{name}")
            extra += 1
    for r in a.rename:
        old, new = r.split("=")
        lines.append(f"{dol[new]:08X}:{old}")
    refs = 0
    if a.refs:
        for name in re.findall(r"AP_DOL_DECL\((apdol_\w+)\)", a.refs.read_text(encoding="utf-8")):
            key = parse_apdol(name)
            if key not in cur.by_key:
                sys.exit(f"mod_lst: {name}: no {key[1]} in {key[0] or 'the globals'} of {a.dol_elf}")
            lines.append(f"{cur.by_key[key]:08X}:{name}")
            refs += 1
    a.out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{len(mod_names)} mod symbols, {extra} more decomp DOL names, {refs} apdol names; "
          f"{moved} lst DOL addresses moved, {len(lost)} gone -> {a.out}")
    if lost:
        print("  gone: " + ", ".join(lost[:20]))


if __name__ == "__main__":
    main()
