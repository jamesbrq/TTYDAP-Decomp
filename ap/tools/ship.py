#!/usr/bin/env python3
"""Rebuild everything the AP build ships, and the apworld data made from it, every time.

Code and data move with every change (main.dol and the RELs are layout-free), and what's made from one
build is wrong for the next: REL and unit-pack relocations into main.dol are absolute addresses, the
apworld's item offsets and DOL symbols are file positions. So nothing here is incremental or skipped
when it "didn't change"; every step runs, in dependency order, then the result is checked:

   0. a checkout with no main.dol yet: placeholder unit tables (every stub in include/ap/unit_stubs.h) and 2;
   1. unit_packs.py: the unit tables (ap_unit_*.inc -> build/<version>/include/ap_generated/, for
      src/ap/ap_unit_packs.c) and include/ap/unit_stubs.h (they don't depend on addresses);
   2. configure.py --ap + ninja: main.dol (with src/ap), every area REL and the split areas' second RELs
      (ap/rel_splits.json);
   3. area_units.py: the unit objects each area leaves to the packs; rel_buffer.py: the area-REL buffer
      (and the default heap) sized from the largest area REL; if either changed, 2 again;
   4. unit_packs.py again: the packs, linked against this main.dol (its unit tables must not change);
   5. the apworld: main.dol.bsdiff4, a bsdiff4 patch for every REL on the disc and every split REL
      (against the disc REL of its area; + index.json),
      data/units/pack*.rel, dol_symbols.json, and json/locations.json from ap/item_anchors.json;
   6. checks: the patches reproduce the build from the disc files, every disc REL has one, the pack
      count is Rom.py's UNIT_PACK_COUNT, every item word Rom.py will overwrite is the expected one.

    python ap/tools/ship.py [--version G8ME01|G8MP01|G8MJ01] [--apworld <worlds/ttyd>]

The version (US by default) is passed to every tool as AP_VERSION (ap/tools/apversion.py). US writes the
apworld's data/ and json/locations.json; another version writes data/<version>/ and json/locations_<version>.json.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import bsdiff4

ROOT = Path(__file__).resolve().parents[2]
VERSION = "G8ME01"  # set by main() from --version
BUILD = ROOT / "build/G8ME01"
ORIG = ROOT / "orig/G8ME01"
BASELINE = ROOT / "build/ap_baseline"  # the vanilla RELs (US disc files) the patches apply to
PY = sys.executable
INCS = ("ap_unit_info.inc", "ap_unit_defense.inc", "ap_unit_stubs.inc", "ap_unit_stub_ptrs.inc")


def run(*cmd, cwd=ROOT):
    print("$", " ".join(str(c) for c in cmd), flush=True)
    subprocess.run([str(c) for c in cmd], cwd=cwd, check=True)


def build():
    run(PY, "configure.py", "--version", VERSION, "--ap")
    run("ninja")


def bootstrap():
    """A checkout with no main.dol yet: unit_packs.py needs main.dol's symbols and every area's REL and objects,
    and src/ap/ap_unit_packs.c needs the unit tables unit_packs.py makes from them. Placeholder tables that define
    every stub include/ap/unit_stubs.h declares (the area RELs' battle groups point at them; zero field data) let
    the whole first build compile and link; unit_packs.py and the build after it then make the real ones."""
    gen = BUILD / "include/ap_generated"
    gen.mkdir(parents=True, exist_ok=True)
    stubs = re.findall(r"^extern BattleUnitKind (ap_unit_stub_\w+);", (ROOT / "include/ap/unit_stubs.h")
                       .read_text(encoding="utf-8"), re.M)
    if not stubs:
        sys.exit("first build: no stubs in include/ap/unit_stubs.h")
    head = "// ship.py placeholder (first build only)\n"
    tables = {
        "ap_unit_info.inc": "".join(f'{{ 0, 0, 0, 0, 0, 0, 0, 0, 0, "", "", 0, 1 }}, // {s}\n' for s in stubs),
        "ap_unit_defense.inc": "{ 0, 0, 0, 0, 0 },\n",
        "ap_unit_stubs.inc": "".join(f"AP_UNIT_STUB({s})\n" for s in stubs),
        "ap_unit_stub_ptrs.inc": "".join(f"AP_UNIT_STUB_PTR({s})\n" for s in stubs),
    }
    for name, text in tables.items():
        if not (gen / name).is_file():
            (gen / name).write_text(head + text, encoding="utf-8")
    build()


def data_dir(world: Path) -> Path:
    return world / "data" if VERSION == "G8ME01" else world / "data" / VERSION


def locations_file(world: Path) -> Path:
    return world / "json" / ("locations.json" if VERSION == "G8ME01" else f"locations_{VERSION}.json")


def splits() -> list[tuple[str, str]]:
    """(area, its second REL) for each split area (ap/rel_splits.json)."""
    p = ROOT / "ap/rel_splits.json"
    return [(a, s["name"]) for a, s in json.loads(p.read_text(encoding="utf-8")).items()] if p.is_file() else []


def unit_packs() -> dict[str, bytes]:
    run(PY, "ap/tools/unit_packs.py")
    incs = {}
    # src/ap/ap_unit_packs.c includes them as "ap_generated/<name>": build/<version>/include is on the AP C
    # sources' include path, so each version builds with its own tables
    (BUILD / "include/ap_generated").mkdir(parents=True, exist_ok=True)
    for name in INCS:
        incs[name] = (BUILD / "ap_packs" / name).read_bytes()
        shutil.copyfile(BUILD / "ap_packs" / name, BUILD / "include/ap_generated" / name)
    return incs


def apworld_data(world: Path):
    data = data_dir(world)
    for sub_dir in ("rel_patches", "units"):
        (data / sub_dir).mkdir(parents=True, exist_ok=True)
    van_dol, new_dol = (ORIG / "sys/main.dol").read_bytes(), (BUILD / "MarioSt.dol").read_bytes()
    (data / "main.dol.bsdiff4").write_bytes(bsdiff4.diff(van_dol, new_dol))

    areas = sorted(p.stem for p in (ORIG / "files/rel").glob("*.rel"))
    index = {}
    for a in areas:
        van = (ORIG / f"files/rel/{a}.rel").read_bytes()
        if VERSION == "G8ME01" and van != (BASELINE / f"{a}.rel").read_bytes():
            sys.exit(f"build/ap_baseline/{a}.rel is not the disc's rel/{a}.rel")
        (data / f"rel_patches/{a}.rel.bsdiff4").write_bytes(
            bsdiff4.diff(van, (BUILD / f"{a}/{a}.rel").read_bytes()))
        index[a] = hashlib.sha1(van).hexdigest()
    for base, name in splits():  # a REL the disc doesn't have: patched from its area's (Rom.py NEW_RELS)
        van = (ORIG / f"files/rel/{base}.rel").read_bytes()
        (data / f"rel_patches/{name}.rel.bsdiff4").write_bytes(
            bsdiff4.diff(van, (BUILD / f"{name}/{name}.rel").read_bytes()))
        index[name] = {"base": base, "sha1": hashlib.sha1(van).hexdigest()}
    (data / "rel_patches/index.json").write_text(json.dumps(index, indent=2) + "\n", encoding="utf-8")
    for stale in (data / "rel_patches").glob("*.rel.bsdiff4"):
        if stale.name.split(".")[0] not in index:
            stale.unlink()

    for old in (data / "units").glob("pack*.rel"):
        old.unlink()
    packs = sorted((BUILD / "ap_packs").glob("pack*.rel"))
    for p in packs:
        shutil.copyfile(p, data / "units" / p.name)

    run(PY, "ap/tools/dol_symbols.py", BUILD / "MarioSt.elf", world / "data/dol_symbols.keys",
        "-o", data / "dol_symbols.json")
    locations = locations_file(world)
    if not locations.is_file():  # another version's: names, ids and logic from US's, offsets resolved below
        shutil.copyfile(world / "json/locations.json", locations)
    run(PY, "ap/tools/item_anchors.py", "resolve", "--locations", locations)
    return areas + [name for _, name in splits()], len(packs)


def check(world: Path, areas: list[str], packs: int):
    data = data_dir(world)
    van_dol = (ORIG / "sys/main.dol").read_bytes()
    assert bsdiff4.patch(van_dol, (data / "main.dol.bsdiff4").read_bytes()) == (BUILD / "MarioSt.dol").read_bytes()
    rels = {}
    base_of = {name: base for base, name in splits()}
    for a in areas:
        rels[a] = bsdiff4.patch((ORIG / f"files/rel/{base_of.get(a, a)}.rel").read_bytes(),
                                (data / f"rel_patches/{a}.rel.bsdiff4").read_bytes())
        assert rels[a] == (BUILD / f"{a}/{a}.rel").read_bytes(), a
    missing = [n for n in base_of if f"Rels.{n}:" not in (world / "Data.py").read_text(encoding="utf-8")
               and f"Rels.{n}: Rels." not in (world / "Data.py").read_text(encoding="utf-8")]
    if missing:
        sys.exit(f"the apworld's Data.py NEW_RELS lacks {missing}")
    m = re.search(r"^UNIT_PACK_COUNT = (\d+)", (world / "Rom.py").read_text(encoding="utf-8"), re.M)
    if VERSION == "G8ME01" and (not m or int(m[1]) != packs):
        sys.exit(f"Rom.py UNIT_PACK_COUNT is {m[1] if m else '?'}, the build has {packs} packs")
    words = 0
    for loc in json.loads(locations_file(world).read_text(encoding="utf-8")):
        for k, (off, want) in enumerate(zip(loc.get("offsets") or [], loc.get("expect") or [])):
            if want is None:
                continue
            # each offset's file (locations.json "files", as Rom.py writes them), else the location's REL
            files = loc.get("files")
            area = files[k] if files else ("pik" if "30 Coins" in loc["name"] and k == 1 else loc["rel"])
            got = struct.unpack_from(">I", rels[area], int(off, 16))[0]
            if got != int(want, 16):
                sys.exit(f"{loc['name']}: patched {area}.rel holds 0x{got:08X} at {off}, not {want}")
            words += 1
    print(f"ok ({VERSION}): main.dol + {len(areas)} REL patches reproduce the build, {packs} unit packs, "
          f"{words} item words as Rom.py expects")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--apworld", type=Path, default=ROOT.parents[1] / "ArchipelagoMainMLSS/worlds/ttyd")
    ap.add_argument("--version", choices=["G8ME01", "G8MP01", "G8MJ01"], default="G8ME01")
    a = ap.parse_args()
    global VERSION, BUILD, ORIG
    VERSION = a.version
    BUILD, ORIG = ROOT / "build" / VERSION, ROOT / "orig" / VERSION
    os.environ["AP_VERSION"] = VERSION  # every tool (ap/tools/apversion.py)

    if not (BUILD / "MarioSt.elf").is_file():  # unit_packs.py reads main.dol's symbols (a failed link deletes it)
        bootstrap()
    incs = unit_packs()                                        # 1
    build()                                                    # 2
    units_file = ROOT / ("ap/area_units.json" if VERSION == "G8ME01" else f"ap/area_units_{VERSION}.json")
    units = units_file.read_bytes() if units_file.is_file() else b""
    run(PY, "ap/tools/area_units.py")                          # 3
    buffer = subprocess.run([PY, "ap/tools/rel_buffer.py"], cwd=ROOT)
    if buffer.returncode not in (0, 2):
        sys.exit("rel_buffer.py failed")
    if units_file.read_bytes() != units or buffer.returncode == 2:
        build()
        if subprocess.run([PY, "ap/tools/rel_buffer.py"], cwd=ROOT).returncode != 0:
            sys.exit("the REL buffer size changed again after the rebuild")
    if unit_packs() != incs:                                   # 4
        sys.exit("the unit tables changed after the build: run ship.py again")
    areas, packs = apworld_data(a.apworld)                     # 5
    check(a.apworld, areas, packs)                             # 6


if __name__ == "__main__":
    main()
