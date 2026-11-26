#!/usr/bin/env python3
"""The AP world's item locations as anchors into the build, not file offsets.

Rom.py writes each location's item id into main.dol or an area REL at file offsets
(worlds/ttyd/json/locations.json). Offsets move whenever code or data moves, and a stale one
overwrites some other word (a script command: the area crashes on load). So the offsets are
derived from the build every time from ap/item_anchors.json, which names each item word by the
object holding it and its word index:

    {"<location name>": [{"file": "gor", "obj": "gor_00.c:suifubomb_a_talk", "word": 37,
                          "value": "0x0000000B"}, ...]}

  * file: "dol" (main.dol, symbols from MarioSt.elf) or an area (its REL, symbols from its PLF);
  * obj: a global symbol, or "<source file>:<symbol>" for a static one;
  * value: the word the build must hold there (the vanilla item id); checked on every resolve.
  * main.dol's fixed AP block (file offsets below FIXED_DOL_END: RAM 0x80003100 up, reserved in
    __exception.s, never moves) is named by offset instead: {"file": "dol", "fixed": "0x400", ...}.

    python ap/tools/item_anchors.py resolve --locations <worlds/ttyd/json/locations.json>
        sets every location's offsets (and "expect", the value) from the current build; fails
        (and writes nothing) if an anchor is missing or its word differs: the source moved the
        item, so fix the anchor (create can help).
    python ap/tools/item_anchors.py create --locations <json with offsets valid for this build>
        writes ap/item_anchors.json from offsets (the smallest named object holding each one).
"""

from __future__ import annotations

import argparse
import bisect
import json
import re
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[2]
from apversion import BUILD, VERSION, US, ROOT as _R, suffixed  # noqa: E402  (AP_VERSION; US by default)
US_BUILD = _R / "build/G8ME01"
ANCHORS = ROOT / "ap/item_anchors.json"
# Locations whose k-th offset is in another file than the location's "rel"
OTHER_FILE = {("Excess Express Front Passenger Car: 30 Coins", 1): "pik"}
# A split area's RELs (ap/rel_splits.json): an anchor is in whichever of them links its object, so a
# change to which REL gets a map's objects moves the item with them (resolve updates the anchor)
_SPLITS = json.loads((ROOT / "ap/rel_splits.json").read_text(encoding="utf-8"))     if (ROOT / "ap/rel_splits.json").is_file() else {}
PARTNERS: dict[str, list[str]] = {}
for _area, _split in _SPLITS.items():
    PARTNERS.setdefault(_area, []).append(_split["name"])
    PARTNERS.setdefault(_split["name"], []).append(_area)
# The REL that loads each split map (seq_mapchange getAreaName): an object both RELs of a split link (shared,
# because the other's maps use part of it) is live in the one that loads its map
SPLIT_MAP_REL = {m: split["name"] for split in _SPLITS.values() for m in split["maps"]}


def live_rel(obj: str, files: list[str]) -> str | None:
    """Of the RELs linking obj (a split's shared object), the one its map loads; None if obj names no map."""
    m = re.search(r"([a-z]{3}_\d\d)", obj)
    if m is None:
        return None
    rel = SPLIT_MAP_REL.get(m.group(1), m.group(1)[:3])
    return rel if rel in files else None


FIXED_DOL_END = 0x1000  # main.dol file offsets of the fixed AP block (RAM 0x80003100 + offset - 0x100)


class Image:
    """A built file (main.dol or an area REL) with its symbols at file offsets."""

    def __init__(self, file: str, build: Path = BUILD):
        self.file = file
        self.objs: list[tuple[int, int, str]] = []  # (file offset, size, qualified name)
        if file == "dol":
            self.data = (build / "MarioSt.dol").read_bytes()
            self._load(build / "MarioSt.elf", self._dol_offset)
        else:
            self.data = (build / file / f"{file}.rel").read_bytes()
            n, table = struct.unpack_from(">II", self.data, 0x0C)
            self.secs = [struct.unpack_from(">II", self.data, table + 8 * i)[0] & ~1 for i in range(n)]
            self._load(build / file / f"{file}.plf", None)
        self.objs.sort()
        self.starts = [o for o, _, _ in self.objs]
        self.by_name: dict[str, list[int]] = {}
        self.size_of: dict[str, int] = {}
        for o, size, name in self.objs:
            self.by_name.setdefault(name, []).append(o)
            self.size_of[name] = size

    def _dol_offset(self, addr: int) -> int | None:
        for i in range(18):
            off, a, size = (struct.unpack_from(">I", self.data, k)[0] for k in (4 * i, 0x48 + 4 * i, 0x90 + 4 * i))
            if size and a <= addr < a + size:
                return off + addr - a
        return None

    def _load(self, path: Path, dol_offset):
        with open(path, "rb") as f:
            elf = ELFFile(f)
            unit = None
            for s in elf.get_section_by_name(".symtab").iter_symbols():
                kind = s["st_info"]["type"]
                if kind == "STT_FILE":
                    unit = s.name
                    continue
                if kind not in ("STT_OBJECT", "STT_FUNC") or not s.name or s.name.startswith("@"):
                    continue
                name = s.name if s["st_info"]["bind"] != "STB_LOCAL" else f"{unit}:{s.name}"
                if dol_offset:
                    off = dol_offset(s["st_value"])
                else:
                    sh = s["st_shndx"]
                    off = (self.secs[sh] + s["st_value"]) if isinstance(sh, int) and 0 < sh < len(self.secs) \
                        and self.secs[sh] else None
                if off is not None:
                    self.objs.append((off, s["st_size"], name))

    def word(self, off: int) -> int:
        return struct.unpack_from(">I", self.data, off)[0]

    def anchor(self, off: int) -> tuple[str, int] | None:
        i = bisect.bisect_right(self.starts, off) - 1
        cands = [x for x in self.objs[max(0, i - 64):i + 1] if x[0] <= off < x[0] + max(x[1], 1)]
        cands = [x for x in cands if len(self.by_name[x[2]]) == 1 and (off - x[0]) % 4 == 0]
        if not cands:
            return None
        o, _, name = min(cands, key=lambda x: x[1])
        return name, (off - o) // 4

    def resolve(self, obj: str, word: int) -> int | None:
        hits = self.by_name.get(obj, [])
        return hits[0] + 4 * word if len(hits) == 1 else None


def load_images():
    cache: dict[str, Image] = {}

    def get(file: str) -> Image:
        if file not in cache:
            cache[file] = Image(file)
        return cache[file]
    return get


def files_of(loc) -> list[str]:
    return [OTHER_FILE.get((loc["name"], k), loc["rel"]) for k in range(len(loc.get("offsets") or []))]


def create(locations: Path) -> int:
    image = load_images()
    anchors, bad = {}, 0
    for loc in json.loads(locations.read_text(encoding="utf-8")):
        out = []
        for off_s, file in zip(loc.get("offsets") or [], files_of(loc)):
            img = image(file)
            off = int(off_s, 16)
            if file == "dol" and off < FIXED_DOL_END:
                out.append({"file": file, "fixed": f"0x{off:X}", "size": 2 if off % 4 else 4})
                continue
            a = img.anchor(off)
            if a is None:
                print(f"!! {loc['name']}: {file} 0x{off:X} is in no uniquely named object")
                bad += 1
                continue
            out.append({"file": file, "obj": a[0], "word": a[1], "value": f"0x{img.word(off):08X}"})
        if out:
            anchors[loc["name"]] = out
    if bad:
        print(f"{bad} offsets without an anchor; nothing written")
        return 1
    ANCHORS.write_text(json.dumps(anchors, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{sum(len(v) for v in anchors.values())} anchors for {len(anchors)} locations -> {ANCHORS}")
    return 0


_US_IMAGES: dict[str, "Image"] = {}
REALIGNED = []


def value_of(a: dict) -> str:
    """The anchor's expected word on this version: its "values" entry (a release whose vanilla script holds another
    item there, as JP's dou_05 chest), else US's "value"."""
    return a.get("values", {}).get(VERSION, a["value"])


def version_word(image, a: dict, file: str) -> int:
    """The anchor's word index in this version's file: its "words" entry, US's "word", or (when US's misses here)
    the word holding the expected value whose neighbours best match US's script; recorded in "words"."""
    w = a.get("words", {}).get(VERSION, a["word"])
    if US:
        return w
    img = image(file)
    hits = img.by_name.get(a["obj"], [])
    if len(hits) != 1:
        return w
    base, want = hits[0], int(value_of(a), 16)
    size = img.size_of.get(a["obj"], 0) // 4
    if w < size and img.word(base + 4 * w) == want:
        return w
    us_file = a["file"]
    if us_file not in _US_IMAGES:
        _US_IMAGES[us_file] = Image(us_file, US_BUILD)
    us = _US_IMAGES[us_file]
    uh = us.by_name.get(a["obj"], [])
    if len(uh) != 1:
        return w
    ub, usize = uh[0], us.size_of.get(a["obj"], 0) // 4
    ctx = {k: us.word(ub + 4 * (a["word"] + k)) for k in range(-8, 9) if k and 0 <= a["word"] + k < usize}
    best = []
    for j in range(size):
        if img.word(base + 4 * j) != want:
            continue
        score = sum(1 for k, v in ctx.items() if 0 <= j + k < size and img.word(base + 4 * (j + k)) == v)
        best.append((score, -abs(j - w), j))
    best.sort(reverse=True)
    if not best or best[0][0] < len(ctx) // 2 or (len(best) > 1 and best[1][0] == best[0][0]):
        return w
    j = best[0][2]
    a.setdefault("words", {})[VERSION] = j
    REALIGNED.append((a["obj"], a["word"], j, best[0][0], len(ctx)))
    return j


def resolve(locations: Path) -> int:
    image = load_images()
    anchors = json.loads(ANCHORS.read_text(encoding="utf-8"))
    locs = json.loads(locations.read_text(encoding="utf-8"))
    bad = moved = 0
    for loc in locs:
        if not loc.get("offsets") and loc["name"] not in anchors:
            continue
        if loc["name"] not in anchors:
            print(f"!! {loc['name']}: has offsets but no anchor")
            bad += 1
            continue
        offsets, expect, files = [], [], []
        for a in anchors[loc["name"]]:
            if "fixed" in a:
                offsets.append(a["fixed"])
                expect.append(None)
                files.append(a["file"])
                continue
            found = [(f, image(f).resolve(a["obj"], version_word(image, a, f)))
                     for f in [a["file"], *PARTNERS.get(a["file"], [])]]
            found = [(f, o) for f, o in found if o is not None]
            if len(found) > 1 and live_rel(a["obj"], [f for f, _ in found]) is not None:
                live = live_rel(a["obj"], [f for f, _ in found])
                found = [(f, o) for f, o in found if f == live]
            if not found:
                print(f"!! {loc['name']}: {a['obj']} is in none of {[a['file'], *PARTNERS.get(a['file'], [])]}")
                bad += 1
                continue
            # in several RELs of a split and no map's own (a script the shared code calls from either): every copy
            # is live, so the item goes in each (the extra copies after this anchor's own offset)
            extra = [(f, o) for f, o in found if f != a["file"]] if len(found) > 1 else []
            found = [(f, o) for f, o in found if f == a["file"]] if len(found) > 1 else found
            if found[0][0] != a["file"]:
                print(f"   {loc['name']}: {a['obj']} now in {found[0][0]}.rel (was {a['file']})")
                a["file"] = found[0][0]
                moved += 1
            img, off = image(found[0][0]), found[0][1]
            files.append(img.file)
            if img.word(off) != int(value_of(a), 16):
                print(f"!! {loc['name']}: {a['obj']}[{a['word']}] is 0x{img.word(off):08X}, not {value_of(a)}")
                bad += 1
            offsets.append(f"0x{off:X}")
            expect.append(value_of(a))
            for f, o in extra:
                if image(f).word(o) != int(value_of(a), 16):
                    print(f"!! {loc['name']}: {a['obj']}[{a['word']}] in {f}.rel is 0x{image(f).word(o):08X}, not {value_of(a)}")
                    bad += 1
                files.append(image(f).file)
                offsets.append(f"0x{o:X}")
                expect.append(value_of(a))
        loc["offsets"] = offsets
        loc["expect"] = expect
        main_files = {f for k, f in enumerate(files) if (loc["name"], k) not in OTHER_FILE}
        if len(main_files) == 1:
            loc["rel"] = main_files.pop()
        # per offset, when they're in more than one file (Rom.py writes each in its own)
        if len(set(files)) > 1:
            loc["files"] = files
        else:
            loc.pop("files", None)
    if bad:
        print(f"{bad} problems; {locations} not written")
        return 1
    for obj, uw, j, score, n in REALIGNED:
        print(f"   {obj}: word {uw} on US is word {j} on {VERSION} ({score}/{n} neighbours match)")
    if moved or REALIGNED:
        ANCHORS.write_text(json.dumps(anchors, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
        print(f"{moved} anchors followed their object to the area's other REL, {len(REALIGNED)} realigned for "
              f"{VERSION} -> {ANCHORS}")
    locations.write_text(json.dumps(locs, indent=2, ensure_ascii=False), encoding="utf-8")
    print(f"{sum(len(l.get('offsets') or []) for l in locs)} offsets from the build -> {locations}")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mode", choices=("resolve", "create"))
    ap.add_argument("--locations", type=Path, required=True)
    a = ap.parse_args()
    return create(a.locations) if a.mode == "create" else resolve(a.locations)


if __name__ == "__main__":
    sys.exit(main())
