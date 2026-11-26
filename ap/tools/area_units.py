#!/usr/bin/env python3
"""Which unit objects each area REL can leave out (ap/area_units.json, read by tools/project.py).

The battle groups point at the mod's unit stubs (include/ap/unit_stubs.h) and battles load the units
from unit packs (ap/tools/unit_packs.py), so an area keeps only the unit objects something it still
links refers to: the units without a randomizer id the groups name (the tutorials' lecture units,
Mario's act unit) and whatever those refer to. Run after the area objects are built:

    python ap/tools/area_units.py
"""

from __future__ import annotations

import json
from pathlib import Path

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[2]
from apversion import BUILD, suffixed  # noqa: E402  (AP_VERSION; US by default)


def symbols(o: Path):
    defined, undefined = set(), set()
    with open(o, "rb") as f:
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if not s.name or s["st_info"]["type"] in ("STT_SECTION", "STT_FILE"):
                continue
            if s["st_shndx"] == "SHN_UNDEF":
                undefined.add(s.name)
            elif s["st_info"]["bind"] != "STB_LOCAL":
                defined.add(s.name)
    return defined, undefined


def main() -> None:
    ids = {u["symbol"] for u in json.loads((ROOT / "ap/unit_ids.json").read_text(encoding="utf-8"))["units"].values()}
    out = {}
    for area_dir in sorted(p for p in BUILD.iterdir() if (p / "src" / "unit").is_dir()):
        area = area_dir.name
        objs = {o: symbols(o) for o in (area_dir / "src").rglob("*.o")}
        for extra in area_dir.glob(f"ap_{area}.o"):
            objs[extra] = symbols(extra)
        definer = {n: o for o, (d, _) in objs.items() for n in d}
        is_unit = {o: "unit" in o.relative_to(area_dir / "src").parts[:1] for o in objs if o.is_relative_to(area_dir / "src")}
        keep = [o for o in objs if not is_unit.get(o)]
        seen = set()
        while keep:
            o = keep.pop()
            if o in seen:
                continue
            seen.add(o)
            keep += [definer[n] for n in objs[o][1] if n in definer]
        dropped = sorted(o.relative_to(area_dir / "src").as_posix()[:-2] for o in objs if is_unit.get(o) and o not in seen)
        if dropped:
            out[area] = dropped
    suffixed(ROOT / "ap/area_units.json").write_text(json.dumps(out, indent=1) + "\n", encoding="utf-8")
    print(f"{sum(len(v) for v in out.values())} unit objects left out of {len(out)} area RELs")
    for a, v in out.items():
        print(f"  {a}: {len(v)}")


if __name__ == "__main__":
    main()
