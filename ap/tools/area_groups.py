#!/usr/bin/env python3
"""The enemy and boss randomizers' battle groups for an area, written into the decomp source.

Each subrel's main() ended with ApplyEnemyGroups(battleGroupList, kBtlGrpRange_<x>) and
ApplyBossGroups(kBossGrpRange_<x>): the mod rewrote the groups of the area REL that just loaded.
The area does that itself now. This tool writes:

  * into the battle database source that defines the groups: tables of the area's entries of the
    mod's battleGroupList / bossGroupList / bossSetupList (TTYDAP include/ttyd/battle_unit.h), in
    the mod's order, and `const ApAreaGroups ap_<area>_area_groups`;
  * rels/<area>/include/<area>_ap.h: its declaration;
  * the area's _prolog: ap_apply_area_groups(&ap_<area>_area_groups) (the mod, main.dol).

    python ap/tools/area_groups.py <area> --mod <TTYDAP rel dir> --enemy <range> [--boss <range>] [--apply]

<range> is the mod's range name without the prefix (e.g. las_las for kBtlGrpRange_las_las).
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BEGIN = "/* AP: battle groups for the enemy and boss randomizers (ap/tools/area_groups.py) */"
END = "/* AP: end of battle groups */"


def mod_tables(mod: Path):
    text = (mod / "include/ttyd/battle_unit.h").read_text(encoding="utf-8")

    def table(name):
        m = re.search(rf"\b{name}\[\w+\]\s*=\s*\{{(.*?)\}};", text, re.S)
        body = re.sub(r"//[^\n]*", "", m[1])
        return [x.strip().lstrip("&") for x in body.split(",") if x.strip()]

    def ranges(prefix):
        return {m[1]: (int(m[2]), int(m[3])) for m in
                re.finditer(rf"\b{prefix}_(\w+)\s*\{{\s*(\d+)\s*,\s*(\d+)\s*\}}", text)}
    return (table("battleGroupList"), table("bossGroupList"), table("bossSetupList"),
            ranges("kBtlGrpRange"), ranges("kBossGrpRange"))


def find_def(area: str, name: str) -> Path:
    hits = []
    for p in (ROOT / "rels" / area / "src").rglob("*.c"):
        if re.search(rf"^static\s+\w+\s+{re.escape(name)}\b", p.read_text(encoding="utf-8", errors="replace"), re.M):
            hits.append(p)
    if len(hits) != 1:
        sys.exit(f"{area}: {name} is defined in {len(hits)} files")
    return hits[0]


def set_block(text: str, block: str) -> str:
    if BEGIN in text:
        a = text.index(BEGIN)
        b = text.index(END, a) + len(END)
        return text[:a] + block + text[b:]
    return text.rstrip("\n") + "\n\n" + block + "\n"


def area_header(area: str) -> Path:
    return ROOT / "rels" / area / "include" / f"{area}_ap.h"


def ensure_header(area: str, decl: str) -> str:
    p = area_header(area)
    if p.exists():
        text = p.read_text(encoding="utf-8")
    else:
        text = (f"// The {area} area's AP code (rels/{area}/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and\n"
                f"// AP data, for the area's C sources.\n\n#pragma once\n\n#include \"ap/mod.h\"\n")
    if decl not in text:
        text = text.rstrip("\n") + "\n\n" + decl + "\n"
    return text


def add_include(text: str, header: str) -> str:
    if f'#include "{header}"' in text:
        return text
    last = list(re.finditer(r'^#include\s+"[^"]+"[^\n]*\n', text, re.M))
    at = last[-1].end() if last else 0
    return text[:at] + f'#include "{header}"\n' + text[at:]


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("area")
    ap.add_argument("--mod", type=Path, required=True)
    ap.add_argument("--enemy")
    ap.add_argument("--boss")
    ap.add_argument("--apply", action="store_true")
    a = ap.parse_args()
    groups, bosses, setups, eranges, branges = mod_tables(a.mod)

    lines = [BEGIN, '#include "ap/mod.h"', f'#include "{a.area}_ap.h"', ""]
    fields = []
    anchor = None
    if a.enemy:
        s, e = eranges[a.enemy]
        names = groups[s: e + 1]
        anchor = anchor or names[0]
        lines.append("static BattleGroupSetup* const ap_groups[] = {")
        lines += [f"    &{n}," for n in names]
        lines += ["};", ""]
        fields += ["ap_groups", str(s), str(e)]
    else:
        fields += ["NULL", "0", "-1"]
    if a.boss:
        s, e = branges[a.boss]
        anchor = anchor or bosses[s]
        lines.append("static BattleGroupSetup* const ap_boss_groups[] = {")
        lines += [f"    &{n}," for n in bosses[s: e + 1]]
        lines += ["};", ""]
        lines.append("static NpcBattleSelect* const ap_boss_setups[] = {")
        lines += [f"    {n}," for n in setups[s: e + 1]]
        lines += ["};", ""]
        fields += ["ap_boss_groups", "ap_boss_setups", str(s), str(e)]
    else:
        fields += ["NULL", "NULL", "0", "-1"]
    if anchor is None:
        sys.exit("nothing to do: give --enemy and/or --boss")
    lines.append(f"const ApAreaGroups ap_{a.area}_area_groups = {{{', '.join(fields)}}};")
    lines.append(END)
    block = "\n".join(lines)

    db = find_def(a.area, anchor)
    db_text = set_block(db.read_text(encoding="utf-8"), block)
    decl = f"/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */\n" \
           f"extern const ApAreaGroups ap_{a.area}_area_groups;"
    head_text = ensure_header(a.area, decl)

    # the _prolog: apply them first thing after the constructors
    prolog = next((p for p in (ROOT / "rels" / a.area / "src").glob("*.c")
                   if re.search(r"^void _prolog\(void\) \{", p.read_text(encoding="utf-8", errors="replace"), re.M)), None)
    if prolog is None:
        sys.exit(f"{a.area}: no _prolog")
    ptext = prolog.read_text(encoding="utf-8")
    call = f"ap_apply_area_groups(&ap_{a.area}_area_groups);"
    if call not in ptext:
        m = re.search(r"^void _prolog\(void\) \{.*?\n(\s*)for \(ctor = _ctors;[^\n]*\n.*?\n\s*\}\n", ptext, re.S | re.M)
        if not m:
            sys.exit(f"{a.area}: can't find the constructor loop in {prolog.name}")
        ptext = ptext[:m.end()] + f"    {call} // AP: the randomizers' battle groups\n" + ptext[m.end():]
        ptext = add_include(ptext, f"{a.area}_ap.h")
    print(f"{a.area}: {db.relative_to(ROOT)} ({len(lines)} lines), {prolog.name}, {area_header(a.area).name}")
    if a.apply:
        db.write_text(db_text, encoding="utf-8")
        area_header(a.area).write_text(head_text, encoding="utf-8")
        prolog.write_text(ptext, encoding="utf-8")


if __name__ == "__main__":
    main()
