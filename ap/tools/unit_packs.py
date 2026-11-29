#!/usr/bin/env python3
"""Build the AP randomizer's unit packs: one small REL per battle-unit family, from the decomp.

Replaces custom.rel/custom2.rel (every enemy and boss unit, loaded the whole game). The mod loads
the packs a battle needs when it starts and frees them after (src/ap/ap_unit_packs.c).

For every unit id in ap/unit_ids.json the pack holds the unit's object from the pinned area build
plus every object of that area it needs (followed through its undefined symbols); ids whose
closures are the same share a pack. Each pack adds a table (generated C, compiled with the
decomp's mwcc) that its _prolog returns:

    typedef struct { s32 id; void* kind; } ApPackEntry;
    typedef struct { u32 magic; s32 count; ApPackEntry entries[]; } ApPackTable;  // magic "APU1"
    ApPackTable* _prolog(void);

The packs only import vanilla DOL symbols (by name, at the build's addresses: relink them whenever
main.dol's layout changes). Module ids are
0x2000 + pack index (they must not collide with any other loaded module).

Also writes, for the mod:
  * <out>/unit_packs.json: id -> pack file, and the field data (see below) per id;
  * <out>/ap_unit_info.inc: the same as a C++ table (ApUnitInfo) the mod includes. Field code reads
    these values (stubs stand in for units outside battles): unit type, level, max HP, base coins,
    run rate, width, height, part 1's model name and its pose 28 (standing) animation.

Area variants: a unit whose object (with what it pulls in) differs between areas gets a pack per
variant, so each area's battles keep that area's copy. Every variant has a stub with a fixed name
(ap_unit_stub_<unit>[__<area>], defined by the mod), and the area REL's battle groups point at their
area's stubs (include/ap/unit_stubs.h, AP_STUB_<area>_<unit symbol>) instead of at unit objects, which
the area RELs no longer link (tools/project.py). Stubs also carry each part's defense, which stat
scaling copies from the unit a randomized one replaces.

Writes, besides the packs:
  * <out>/ap_unit_info.inc, ap_unit_defense.inc, ap_unit_stubs.inc, ap_unit_stub_ptrs.inc: the stub table
    (src/ap/ap_unit_packs.c includes them as ap_generated/<name>; ship.py copies them there);
  * include/ap/unit_stubs.h: the stubs' declarations and per-area names for the decomp's C.

Speed: the packs build in parallel, and <out>/work keeps two caches, keyed by their inputs, so a run with nothing
changed only hashes: elfcache.pickle (each object's symbols and signature, by file size and mtime) and cache.json
(each pack's link and the field data read from it, by the table source and the objects' bytes). A pack's link
doesn't depend on main.dol (its imports stay unresolved until elf2rel), so a DOL change only reruns elf2rel.
Delete <out>/work to rebuild everything.

    python ap/tools/unit_packs.py [-o build/G8ME01/ap_packs]   (after ninja)
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import pickle
import struct
import subprocess
import sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Optional

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[2]
from apversion import BUILD, suffixed  # noqa: E402  (AP_VERSION; US by default)
# the DOL the packs link against: the build's own (they import only vanilla names, at its addresses)
DOL_ELF = BUILD / "MarioSt.elf"
MWCC = ROOT / "build/compilers/GC/2.6/mwcceppc.exe"
MWLD = ROOT / "build/compilers/GC/2.6/mwldeppc.exe"
SJISWRAP = ROOT / "build/tools/sjiswrap.exe"
CFLAGS = ["-nodefaults", "-proc", "gekko", "-align", "powerpc", "-enum", "int", "-fp", "hardware",
          "-Cpp_exceptions", "off", "-O4,s", "-sdata", "0", "-sdata2", "0", "-pool", "off",
          "-nosyspath", "-lang=c", "-c"]
PACK_ID_BASE = 0x2000
EXTRA_BASE = 0x100  # table ids of extras (unit_ids.json "extras"), above every unit id
MAGIC = 0x41505531  # "APU1"

LCF = """SECTIONS
{
    GROUP:
    {
        .init :{}
        .text ALIGN(0x4):{}
        .ctors ALIGN(0x4):{}
        .dtors ALIGN(0x4):{}
        .rodata ALIGN(0x8):{}
        .data ALIGN(0x8):{ *(.data) *(extabindex) *(extab) }
        .bss ALIGN(0x8):{}
    }
}

FORCEACTIVE
{
    _prolog
    _epilog
    _unresolved
}
"""


# ---- objects and closures -----------------------------------------------------------------

def dol_globals(elf: Path) -> dict[str, int]:
    out = {}
    with open(elf, "rb") as f:
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if (s.name and s["st_shndx"] != "SHN_UNDEF" and s["st_info"]["bind"] != "STB_LOCAL"
                    and s["st_info"]["type"] not in ("STT_SECTION", "STT_FILE")):
                out[s.name] = s["st_value"]
    return out


# Per object file, by (size, mtime): its symbols and its signature (obj_sig), so unchanged objects aren't parsed
# again (pyelftools is most of a run's Python time)
_ELF_CACHE: dict = {}
_ELF_CACHE_DIRTY = False


def _stamp(o: Path) -> tuple:
    st = o.stat()
    return (st.st_size, st.st_mtime_ns)


def _cached(o: Path, what: str, compute):
    global _ELF_CACHE_DIRTY
    key = str(o)
    entry = _ELF_CACHE.get(key)
    if entry is None or entry["stamp"] != _stamp(o):
        entry = {"stamp": _stamp(o)}
        _ELF_CACHE[key] = entry
    if what not in entry:
        entry[what] = compute()
        _ELF_CACHE_DIRTY = True
    return entry[what]


def load_elf_cache(path: Path) -> None:
    global _ELF_CACHE
    try:
        _ELF_CACHE = pickle.loads(path.read_bytes())
    except (OSError, pickle.PickleError, EOFError, ValueError, AttributeError):
        _ELF_CACHE = {}


def save_elf_cache(path: Path) -> None:
    if _ELF_CACHE_DIRTY:
        path.write_bytes(pickle.dumps(_ELF_CACHE))


def object_symbols(o: Path):
    """An object's defined globals and undefined names."""
    def compute():
        d, u = set(), set()
        with open(o, "rb") as f:
            for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
                if not s.name or s["st_info"]["type"] in ("STT_SECTION", "STT_FILE"):
                    continue
                if s["st_shndx"] == "SHN_UNDEF":
                    u.add(s.name)
                elif s["st_info"]["bind"] != "STB_LOCAL":
                    d.add(s.name)
        return d, u
    return _cached(o, "symbols", compute)


def area_objects(area: str, dol: dict[str, int]):
    """obj -> (defined globals, undefined non-DOL names) for every object of an area build."""
    out = {}
    for o in (BUILD / area / "src").rglob("*.o"):
        d, u = object_symbols(o)
        out[o] = (d, {n for n in u if n not in dol})
    return out


def closure(objs, root: Path) -> list[Path]:
    definer = {n: o for o, (d, _) in objs.items() for n in d}
    todo, seen = [root], set()
    while todo:
        o = todo.pop()
        if o in seen:
            continue
        seen.add(o)
        for n in objs[o][1]:
            if n not in definer:
                raise SystemExit(f"{root.name}: {n} is defined neither in the DOL nor in {root.parts[-4]}")
            todo.append(definer[n])
    return sorted(seen)


_SIG: dict = {}


def obj_sig(o: Path) -> str:
    """What an object does, independent of string pooling and local symbol names: its sections' bytes
    (rodata left to the pointers into it) with relocated words blanked, plus each relocation's target
    (external name, local section + offset, or the C string it points at)."""
    if o not in _SIG:
        _SIG[o] = _cached(o, "sig", lambda: _obj_sig(o))
    return _SIG[o]


def _obj_sig(o: Path) -> str:
    with open(o, "rb") as f:
        e = ELFFile(f)
        data = {s.name: bytearray(s.data()) for s in e.iter_sections()
                if s["sh_flags"] & 2 and s["sh_type"] != "SHT_NOBITS"}
        items = []
        for s in e.iter_sections():
            if s["sh_type"] != "SHT_RELA":
                continue
            tgt = e.get_section(s["sh_info"])
            if not tgt["sh_flags"] & 2:
                continue
            syms = list(e.get_section(s["sh_link"]).iter_symbols())
            for r in s.iter_relocations():
                sy = syms[r["r_info_sym"]]
                if sy["st_shndx"] == "SHN_UNDEF":
                    what = f"ext:{sy.name}+{r['r_addend']}"
                else:
                    ts = e.get_section(sy["st_shndx"])
                    a = sy["st_value"] + r["r_addend"]
                    raw = ts.data()[a:a + 64] if ts["sh_type"] != "SHT_NOBITS" else b""
                    if ts.name.startswith((".rodata", ".sdata2")) and raw[:1].isascii() and raw[:1] not in (b"", b"\0"):
                        what = "str:" + raw.split(b"\0")[0].decode("latin1")
                    elif ts.name.startswith((".rodata", ".sdata2")):
                        what = "const:" + raw[:4].hex()  # a float constant (or a double's high word), by value
                    else:
                        what = f"{ts.name}+{a:#x}"
                if r["r_info_type"] == 1 and tgt.name in data:
                    data[tgt.name][r["r_offset"]:r["r_offset"] + 4] = b"\0\0\0\0"
                items.append((tgt.name, r["r_offset"], r["r_info_type"], what))
    h = hashlib.sha1()
    for n in sorted(data):
        if not n.startswith(".rodata"):
            h.update(n.encode())
            h.update(bytes(data[n]))
    for it in sorted(items):
        h.update(repr(it).encode())
    return h.hexdigest()


def closure_sig(objs) -> tuple:
    return tuple(sorted((o.stem, obj_sig(o)) for o in objs))


def stub_name(sym: str, area: Optional[str]) -> str:
    base = "ap_unit_stub_" + sym.removeprefix("unit_")
    return base if area is None else f"{base}__{area}"


def local_offset(obj: Path, unit: str, local: str) -> int:
    """Byte offset of a static symbol from the unit's BattleUnitKind, both in the same section of obj."""
    with open(obj, "rb") as f:
        syms = {}
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if s.name in (unit, local) and isinstance(s["st_shndx"], int):
                syms.setdefault(s.name, (s["st_shndx"], s["st_value"]))
    (usec, uoff), (lsec, loff) = syms[unit], syms[local]
    if usec != lsec:
        raise SystemExit(f"{obj.name}: {local} isn't in {unit}'s section")
    return loff - uoff


# ---- field data from the linked pack ------------------------------------------------------

class Plf:
    """Section data and relocations of a linked pack, to follow pointers between its objects."""

    def __init__(self, path: Path):
        self.f = open(path, "rb")
        self.e = ELFFile(self.f)
        self.secs = list(self.e.iter_sections())
        self.data = {i: s.data() for i, s in enumerate(self.secs) if s["sh_type"] == "SHT_PROGBITS"}
        symtab = self.e.get_section_by_name(".symtab")
        self.symlist = list(symtab.iter_symbols())
        self.syms = {s.name: (s["st_shndx"], s["st_value"]) for s in self.symlist
                     if s.name and isinstance(s["st_shndx"], int) and s["st_info"]["bind"] != "STB_LOCAL"}
        self.locals = {}  # (unit file stem, name) -> (section, offset)
        unit = ""
        for s in self.symlist:
            if s["st_info"]["type"] == "STT_FILE":
                unit = Path(s.name).stem
            elif s.name and s["st_info"]["bind"] == "STB_LOCAL" and isinstance(s["st_shndx"], int):
                self.locals.setdefault((unit, s.name), (s["st_shndx"], s["st_value"]))
        self.rel = {}  # (section, offset) -> (target section, target offset)
        for s in self.secs:
            if s["sh_type"] != "SHT_RELA":
                continue
            for r in s.iter_relocations():
                if r["r_info_type"] != 1:  # R_PPC_ADDR32: data pointers
                    continue
                t = self.symlist[r["r_info_sym"]]
                if isinstance(t["st_shndx"], int):
                    self.rel[(s["sh_info"], r["r_offset"])] = (t["st_shndx"], t["st_value"] + r["r_addend"])

    def word(self, sec, off, fmt=">i"):
        return struct.unpack_from(fmt, self.data[sec], off)[0]

    def ptr(self, sec, off):
        return self.rel.get((sec, off))

    def cstr(self, where):
        if not where:
            return None
        sec, off = where
        d = self.data[sec]
        end = d.index(b"\0", off)
        return d[off:end].decode("shift_jis", errors="replace")


def field_info(plf: Plf, sym: str) -> dict:
    sec, off = plf.syms[sym]
    d = plf.data[sec]
    unit_type = struct.unpack_from(">i", d, off)[0]
    max_hp = struct.unpack_from(">h", d, off + 0x8)[0]
    level = struct.unpack_from(">B", d, off + 0xE)[0]
    base_coin = struct.unpack_from(">B", d, off + 0x12)[0]
    run_rate = struct.unpack_from(">B", d, off + 0x13)[0]
    width, height = struct.unpack_from(">hh", d, off + 0x16)
    num_parts = struct.unpack_from(">b", d, off + 0xB4)[0]
    model = idle = None
    defense = []  # per part: its 5 defense values (normal, fire, ice, explosion, electric), or None
    parts = plf.ptr(sec, off + 0xB8)
    if parts and num_parts > 0:
        psec, poff = parts
        for i in range(num_parts):
            where = plf.ptr(psec, poff + i * 0x4C + 0x38)
            defense.append(list(struct.unpack_from(">5b", plf.data[where[0]], where[1])) if where else None)
        model = plf.cstr(plf.ptr(psec, poff + 0x8))
        poses = plf.ptr(psec, poff + 0x48)
        if poses:
            tsec, toff = poses
            while True:
                pid = plf.word(tsec, toff)
                name = plf.ptr(tsec, toff + 4)
                if not name:
                    break
                if pid == 28:
                    idle = plf.cstr(name)
                    break
                toff += 8
    return {"unit_type": unit_type, "level": level, "max_hp": max_hp, "base_coin": base_coin,
            "run_rate": run_rate, "width": width, "height": height, "model": model, "idle": idle,
            "defense": defense}


# ---- build --------------------------------------------------------------------------------

def pack_source(entries) -> str:
    """The C of a pack's table: what its _prolog returns."""
    lines =["typedef struct { int id; void* kind; int offset; } ApPackEntry;",
             f"typedef struct {{ unsigned magic; int count; ApPackEntry entries[{len(entries)}]; }} ApPackTable;"]
    lines += [f"extern char {sym}[];" for sym in sorted({s for _, s, _ in entries})]
    lines.append(f"static ApPackTable table = {{ 0x{MAGIC:08X}, {len(entries)}, {{")
    lines += [f"    {{ 0x{uid:02X}, {sym}, {off} }}," for uid, sym, off in sorted(entries)]  # units, then extras
    lines += ["} };", "ApPackTable* _prolog(void) { return &table; }",
              "void _epilog(void) {}", "void _unresolved(void) {}", ""]
    return "\n".join(lines)


def link_pack(work, name, entries, objs, plf, lcf):
    """The pack's table compiled and linked with its objects into plf (its imports left unresolved)."""
    c = work / f"{name}.c"
    c.write_text(pack_source(entries), encoding="utf-8")
    hdr_o = work / f"{name}.o"
    run([SJISWRAP, MWCC, *CFLAGS, c, "-o", hdr_o], cwd=ROOT)
    run([MWLD, "-fp", "hardware", "-nodefaults", "-sdata", "0", "-sdata2", "0", "-r1",
         "-lcf", lcf, "-m", "_prolog", "-o", plf, hdr_o, *objs], cwd=ROOT)


def file_hash(path: Path) -> str:
    return hashlib.sha1(path.read_bytes()).hexdigest()


def link_key(entries, objs) -> str:
    """What a pack's link depends on: its table source, its objects (in order), the linker script, the flags."""
    h = hashlib.sha1()
    for part in (pack_source(entries), LCF, " ".join(CFLAGS), str(MWCC), str(MWLD)):
        h.update(part.encode())
        h.update(b"\0")
    for o in objs:
        h.update(o.name.encode())
        h.update(o.read_bytes())
    return h.hexdigest()


def fixed_entries(p, entries, extras, name):
    """The extras' offsets as the link placed them (taken from the objects first; the link may drop data in
    between)."""
    fixed = []
    for uid, sym, off in entries:
        if uid >= EXTRA_BASE:
            ex = extras[uid - EXTRA_BASE]
            usec, uoff = p.syms[sym]
            lsec, loff = p.locals[(ex["unit"], ex["local"])]
            if lsec != usec:
                raise SystemExit(f"{name}: {ex['local']} left {sym}'s section in the link")
            off = loff - uoff
        fixed.append((uid, sym, off))
    return fixed


def make_pack(work, out, index, objs, entries, extras, lcf, lst, lst_hash, cached):
    """Links one pack (or reuses its cached link) and converts it to a REL. Returns its cache record:
    the final entries, the field data per unit symbol and the hashes the cache checks."""
    name = f"pack{index:03d}"
    rel = out / f"{name}.rel"
    plf = work / f"{name}.plf"
    key = link_key(entries, objs)
    if cached and cached.get("key") == key and plf.exists() and file_hash(plf) == cached.get("plf"):
        record = dict(cached)
    else:
        for attempt in range(2):
            link_pack(work, name, entries, objs, plf, lcf)
            p = Plf(plf)
            fixed = fixed_entries(p, entries, extras, name)
            p.f.close()
            if fixed == entries:
                break
            entries = fixed
        else:
            raise SystemExit(f"{name}: extra offsets don't settle")
        p = Plf(plf)
        infos = {sym: field_info(p, sym) for uid, sym, _ in entries if uid < EXTRA_BASE}
        p.f.close()
        record = {"key": key, "plf": file_hash(plf), "entries": [list(e) for e in entries], "infos": infos}
    # the REL resolves the imports against this main.dol
    if not (record.get("lst") == lst_hash and rel.exists() and file_hash(rel) == record.get("rel")):
        run(["elf2rel", plf, lst, rel, "--rel-id", str(PACK_ID_BASE + index)])
        record["lst"] = lst_hash
        record["rel"] = file_hash(rel)
    return record


def run(cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if r.returncode:
        raise SystemExit(f"{' '.join(str(c) for c in cmd)}\n{r.stdout}\n{r.stderr}")
    return r


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", "--out", type=Path, default=BUILD / "ap_packs")
    a = ap.parse_args()
    out = a.out
    work = out / "work"
    work.mkdir(parents=True, exist_ok=True)
    load_elf_cache(work / "elfcache.pickle")

    units = json.loads((ROOT / "ap/unit_ids.json").read_text(encoding="utf-8"))["units"]
    dol = _cached(DOL_ELF, "globals", lambda: dol_globals(DOL_ELF))
    lst = work / "dol.lst"
    lst.write_text("\n".join(f"{v:08X}:{n}" for n, v in sorted(dol.items())) + "\n", encoding="utf-8")

    # closures, grouped into packs: the pinned area's copy of each unit (variant 0), then a pack for
    # each other copy that differs (an area variant)
    objs_by_area: dict[str, dict] = {}

    def objs_of(area):
        if area not in objs_by_area:
            objs_by_area[area] = area_objects(area, dol)
        return objs_by_area[area]

    # tst (the debug test area: the EU and JP discs have it, US doesn't) is never reached in play; its older unit
    # copies aren't area variants
    areas = sorted(p.name for p in BUILD.iterdir() if (p / "src").is_dir() and p.name not in ("src", "tst")
                   and (p / f"{p.name}.rel").exists())
    packs: dict[tuple, list[tuple[int, str]]] = defaultdict(list)
    stubs = []  # {id, sym, variant area (None for the pinned copy), areas, pack key}
    for key, u in units.items():
        uid, sym, pinned = int(key, 16), u["symbol"], u["area"]
        copies = {}  # closure signature -> (representative area, closure, [areas])
        order_sigs = []
        for area in [pinned] + [a for a in areas if a != pinned]:
            objs = objs_of(area)
            root = next((o for o, (d, _) in objs.items() if sym in d), None)
            if root is None:
                continue
            cl = tuple(closure(objs, root))
            sig = closure_sig(cl)
            if sig not in copies:
                copies[sig] = (area, cl, [])
                order_sigs.append(sig)
            copies[sig][2].append(area)
        for k, sig in enumerate(order_sigs):
            area, cl, used_in = copies[sig]
            packs[(area, cl)].append((uid, sym, 0))
            stubs.append({"id": uid, "sym": sym, "variant": None if k == 0 else area,
                          "areas": used_in, "pack": (area, cl)})
    # extras (symbols the mod patches besides the units, static in the decomp): the unit's address plus
    # the local's offset from it, listed in every pack that holds the unit
    extras = json.loads((ROOT / "ap/unit_ids.json").read_text(encoding="utf-8")).get("extras", [])
    deltas: dict[tuple, int] = {}
    for (area, objs), entries in packs.items():
        held = {s for _, s, _ in entries}
        for i, ex in enumerate(extras):
            if ex["unit"] in held:
                obj = next(o for o in objs if ex["unit"] in objs_by_area[area][o][0])
                entries.append((EXTRA_BASE + i, ex["unit"], local_offset(obj, ex["unit"], ex["local"])))
    missing = [ex["name"] for i, ex in enumerate(extras)
               if not any(uid == EXTRA_BASE + i for es in packs.values() for uid, _, _ in es)]
    if missing:
        raise SystemExit(f"extras in no pack: {missing}")
    order = sorted(packs.items(), key=lambda kv: min(i for i, _, _ in kv[1]))

    manifest = {"units": {}, "packs": [], "stubs": []}
    pack_index = {k: i for i, (k, _) in enumerate(order)}
    infos: dict = {}  # (pack index, symbol) -> field data
    lcf = work / "pack.lcf"
    lcf.write_text(LCF, encoding="utf-8")
    lst_hash = file_hash(lst)
    cache_path = work / "cache.json"
    try:
        cache = json.loads(cache_path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        cache = {}
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        jobs = [pool.submit(make_pack, work, out, index, objs, list(entries), extras, lcf, lst, lst_hash,
                            cache.get(f"pack{index:03d}"))
                for index, ((area, objs), entries) in enumerate(order)]
        records = [job.result() for job in jobs]
    cache = {f"pack{index:03d}": record for index, record in enumerate(records)}
    cache_path.write_text(json.dumps(cache, indent=0) + "\n", encoding="utf-8")
    save_elf_cache(work / "elfcache.pickle")
    for index, ((area, objs), entries) in enumerate(order):
        name = f"pack{index:03d}"
        rel = out / f"{name}.rel"
        record = records[index]
        entries[:] = [tuple(e) for e in record["entries"]]
        for sym, info in record["infos"].items():
            info = dict(info)
            info.update({"symbol": sym, "pack": index})
            infos[(index, sym)] = info
        manifest["packs"].append({"file": f"{name}.rel", "area": area, "size": rel.stat().st_size,
                                  "objects": [o.stem for o in objs], "ids": [f"0x{i:02X}" for i, _, _ in sorted(entries) if i < EXTRA_BASE],
                                  "extras": [extras[i - EXTRA_BASE]["name"] for i, _, _ in sorted(entries) if i >= EXTRA_BASE]})
        print(f"{name}: {area:5s} {rel.stat().st_size:6d} bytes  "
              f"{', '.join(s for i, s, _ in sorted(entries) if i < EXTRA_BASE)}"
              + "".join(f" +{extras[i - EXTRA_BASE]['local']}" for i, _, _ in sorted(entries) if i >= EXTRA_BASE))

    # stubs: the pinned copies in id order (stub index = the mod's table order), then the variants
    stubs.sort(key=lambda st: (st["variant"] is not None, st["id"], st["variant"] or ""))
    for st in stubs:
        index = pack_index[st["pack"]]
        info = dict(infos[(index, st["sym"])])
        info.update({"id": st["id"], "stub": stub_name(st["sym"], st["variant"]), "variant": st["variant"],
                     "areas": st["areas"]})
        manifest["stubs"].append(info)
        if st["variant"] is None:
            manifest["units"][f"0x{st['id']:02X}"] = info
    (out / "unit_packs.json").write_text(json.dumps(manifest, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    write_inc(manifest, out)
    write_stub_header(manifest, ROOT / "include/ap/unit_stubs.h")
    print(f"{len(manifest['stubs'])} stubs ({sum(1 for s in manifest['stubs'] if s['variant'])} area variants)")
    sizes = [p["size"] for p in manifest["packs"]]
    print(f"{len(sizes)} packs, {sum(sizes)} bytes in total (largest {max(sizes)})")


def write_inc(manifest: dict, out: Path) -> None:
    """The mod's stub table: rows (ap_unit_info.inc), part defenses (ap_unit_defense.inc) and the stub
    names in the same order (ap_unit_stubs.inc, an X-macro list, and ap_unit_stub_ptrs.inc, the same list again:
    mwcc builds with -once, so one file can't be included twice)."""
    def s(x):
        return "NULL" if x is None else '"' + x.encode("shift_jis").decode("latin-1").encode("unicode_escape").decode("ascii").replace('"', '\\"') + '"'

    rows = ["// Generated by ttyd-decomp ap/tools/unit_packs.py from the decomp's unit objects. Do not edit.",
            "// { id, pack, unit_type, level, max_hp, base_coin, run_rate, width, height, model, idle pose,",
            "//   first defense row, parts }"]
    defense = ["// Generated by ttyd-decomp ap/tools/unit_packs.py. Do not edit.",
               "// each part's defense { normal, fire, ice, explosion, electric }, by stub (ap_unit_info.inc)"]
    names = ["// Generated by ttyd-decomp ap/tools/unit_packs.py. Do not edit.",
             "// AP_UNIT_STUB(name): the stubs, in ap_unit_info.inc's order"]
    drow = 0
    for u in manifest["stubs"]:
        parts = u["defense"]
        rows.append(f"{{ 0x{u['id']:02X}, {u['pack']}, 0x{u['unit_type']:02X}, {u['level']}, {u['max_hp']}, "
                    f"{u['base_coin']}, {u['run_rate']}, {u['width']}, {u['height']}, {s(u['model'])}, "
                    f"{s(u['idle'])}, {drow}, {len(parts)} }}, // {u['stub']}")
        for d in parts:
            defense.append("{ " + ", ".join(str(x) for x in (d or [0, 0, 0, 0, 0])) + " },")
        drow += len(parts)
        names.append(f"AP_UNIT_STUB({u['stub']})")
    ptrs = names[:1] + ["// AP_UNIT_STUB_PTR(name): ap_unit_stubs.inc's list again"] + [n.replace("AP_UNIT_STUB(", "AP_UNIT_STUB_PTR(") for n in names[2:]]
    (out / "ap_unit_info.inc").write_text("\n".join(rows) + "\n", encoding="utf-8")
    (out / "ap_unit_defense.inc").write_text("\n".join(defense) + "\n", encoding="utf-8")
    (out / "ap_unit_stubs.inc").write_text("\n".join(names) + "\n", encoding="utf-8")
    (out / "ap_unit_stub_ptrs.inc").write_text("\n".join(ptrs) + "\n", encoding="utf-8")


def write_stub_header(manifest: dict, path: Path) -> None:
    lines = ["// Generated by ap/tools/unit_packs.py: do not edit.",
             "// The AP unit stubs (src/ap/ap_unit_packs.c, one per unit and area variant) and, per area,",
             "// the stub of each unit that area's battle groups use. A battle loads the stub's unit pack and",
             "// swaps the real unit in; the area RELs no longer link their unit objects.", "",
             "#pragma once", "", '#include "battle/battle_database_common.h"', ""]
    for u in manifest["stubs"]:
        lines.append(f"extern BattleUnitKind {u['stub']};")
    lines.append("")
    per_area = defaultdict(list)
    for u in manifest["stubs"]:
        for a in u["areas"]:
            per_area[a].append((u["symbol"], u["stub"]))
    for a in sorted(per_area):
        for sym, stub in sorted(per_area[a]):
            lines.append(f"#define AP_STUB_{a}_{sym} (&{stub})")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")

if __name__ == "__main__":
    main()
