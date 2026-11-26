"""Which vanilla DOL code/data does nothing use, given every module that can be loaded?

Graph: every symbol of every DOL object; edges from the relocations in its object (a relocation inside
symbol A pointing at symbol B makes A use B). Roots:
  * the entry point (__start) and everything in .init / .ctors / .dtors (startup, exception vectors);
  * linker-generated tables;
  * every DOL symbol referenced by any area REL (its link inputs), the mod (ap_mod.o), the subrels and
    aplink (their ELFs, through the lst), and the unit packs (area objects);
  * raw DOL addresses written in the mod / subrel sources (hooks and patches by address) and the
    DOL file offsets Rom.py patches, and the RAM addresses the client reads;
Only symbols that are in the linked vanilla DOL count: the original link already dropped every
function nothing referenced, so what's left unreached is mostly data mwld never strips.

    python ap/tools/deadcode.py [-v] [--mod <TTYDAP>/rel] [--apworld <worlds/ttyd>]   (any directory)
"""
import bisect
import re
import struct
import sys
from collections import defaultdict
from pathlib import Path

from elftools.elf.elffile import ELFFile

import argparse

DEC = Path(__file__).resolve().parents[2]
_ap = argparse.ArgumentParser()
_ap.add_argument("--mod", type=Path, default=DEC.parent / "ap-proto/rel",
                 help="TTYDAP rel/ (ap_mod.o, subrels, build.dol/temp.us.lst); default: the ap-proto sandbox")
_ap.add_argument("--apworld", type=Path, default=DEC.parents[1] / "ArchipelagoMainMLSS/worlds/ttyd",
                 help="worlds/ttyd (Rom.py, TTYDClient.py); default: H:/GhidraProjects/ArchipelagoMainMLSS/worlds/ttyd")
_ap.add_argument("-v", action="store_true")
_ap.add_argument("--data-live", action="store_true",
                 help="treat all data as used (mwld can't drop data): only code can be unused")
_ap.add_argument("--emit-dead", type=Path,
                 help="write the unused functions (object<TAB>symbol) for split_text.py --drop")
_args = _ap.parse_args()
MOD, APW = _args.mod, _args.apworld


def link_inputs():
    lines = (DEC / "build.ninja").read_text(encoding="utf-8").split("\n")
    out = {}
    i = 0
    while i < len(lines):
        m = re.match(r"^build (\S+\.(?:elf|plf)): (?:ap_)?link (.*)$", lines[i])
        if m and not m[1].endswith("preplf"):
            target, rest = m[1], m[2]
            objs = []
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


class Obj:
    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            e = ELFFile(f)
            secs = list(e.iter_sections())
            self.secname = {i: s.name for i, s in enumerate(secs)}
            self.secsize = {i: s["sh_size"] for i, s in enumerate(secs)}
            symtab = e.get_section_by_name(".symtab")
            self.syms = list(symtab.iter_symbols())
            # defined symbols per section, sorted by offset (sized ones are the units we count)
            self.defs = defaultdict(list)
            for k, s in enumerate(self.syms):
                if (s.name and isinstance(s["st_shndx"], int) and s["st_info"]["type"] in ("STT_FUNC", "STT_OBJECT", "STT_NOTYPE")):
                    self.defs[s["st_shndx"]].append((s["st_value"], s["st_size"], k))
            for v in self.defs.values():
                v.sort()
            self.relocs = []  # (section, offset, symbol index, addend)
            for s in secs:
                if s["sh_type"] == "SHT_RELA":
                    for r in s.iter_relocations():
                        self.relocs.append((s["sh_info"], r["r_offset"], r["r_info_sym"], r["r_addend"]))

    def key(self, k):
        s = self.syms[k]
        if s["st_info"]["bind"] == "STB_LOCAL":
            return (str(self.path), s.name)
        return ("", s.name)

    def containing(self, sec, off):
        v = self.defs.get(sec, [])
        i = bisect.bisect_right([x[0] for x in v], off) - 1
        while i >= 0:
            o, size, k = v[i]
            if o <= off < o + max(size, 1):
                return k
            if size:
                return None
            i -= 1
        return None


def main():
    links = link_inputs()
    dol_objs = [Obj(DEC / p) for p in links["build\\G8ME01\\MarioSt.elf"] if "ap_mod" not in p]
    node_size, node_sec = {}, {}
    edges = defaultdict(set)
    by_name = {}  # global name -> key
    roots = set()
    for o in dol_objs:
        for sec, v in o.defs.items():
            for off, size, k in v:
                key = o.key(k)
                node_size[key] = size
                node_sec[key] = o.secname.get(sec, "?")
                if key[0] == "":
                    by_name[key[1]] = key
                live_secs = (".init", ".ctors", ".dtors", "extab")
                if _args.data_live:
                    live_secs += (".data", ".rodata", ".sdata", ".sdata2", ".bss", ".sbss", ".sbss2")
                if o.secname.get(sec, "").startswith(live_secs):
                    roots.add(key)
        for sec, off, si, add in o.relocs:
            src = o.containing(sec, off)
            if src is None:
                continue
            t = o.syms[si]
            if t["st_info"]["type"] == "STT_SECTION" or (t["st_shndx"] != "SHN_UNDEF" and not t.name):
                tk = o.containing(t["st_shndx"], add) if isinstance(t["st_shndx"], int) else None
                if tk is None:
                    continue
                edges[o.key(src)].add(o.key(tk))
            elif t["st_shndx"] == "SHN_UNDEF":
                edges[o.key(src)].add(("", t.name))
            else:
                edges[o.key(src)].add(o.key(si))
    roots |= {by_name[n] for n in ("__start",) if n in by_name}

    # references from RELs: undefined names in every REL link
    rel_refs = set()
    for target, objs in links.items():
        if target.endswith("MarioSt.elf"):
            continue
        for p in objs:
            with open(DEC / p, "rb") as f:
                for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
                    if s["st_shndx"] == "SHN_UNDEF" and s.name in by_name:
                        rel_refs.add(s.name)
    # the mod
    mod_refs = set()
    with open(MOD / "ap_mod.o", "rb") as f:
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if s["st_shndx"] == "SHN_UNDEF" and s.name:
                mod_refs.add(s.name)

    # address-based references: subrel ELFs (lst names -> address), source literals, Rom.py, client
    addr_of = {}
    for line in (MOD / "build.dol/temp.us.lst").read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.match(r"^([0-9A-Fa-f]{8}):(\S+)$", line.strip())
        if m:
            addr_of[m[2]] = int(m[1], 16)
    addrs = set()
    for elf in MOD.glob("subrels/*/*.us.elf"):
        with open(elf, "rb") as f:
            for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
                if s["st_shndx"] == "SHN_UNDEF" and s.name in addr_of:
                    addrs.add(addr_of[s.name])
    for n in mod_refs:
        if n in addr_of:
            addrs.add(addr_of[n])
    for src in list(MOD.glob("source/**/*.*")) + list(MOD.glob("subrels/*/source/*.*")) + list(MOD.glob("include/**/*.h")):
        if src.suffix in (".cpp", ".h", ".s", ".S", ".c"):
            for m in re.finditer(r"0x(80[0-9A-Fa-f]{6})", src.read_text(encoding="utf-8", errors="replace")):
                addrs.add(int(m[1], 16))
    for py in (APW / "Rom.py", APW / "TTYDClient.py", APW / "ttyd_runtime.py"):
        for m in re.finditer(r"0x(80[0-9A-Fa-f]{6})", py.read_text(encoding="utf-8")):
            addrs.add(int(m[1], 16))

    # address -> DOL symbol via the vanilla MarioSt.elf
    elf_syms = []
    unit = ""
    with open(DEC / "build/ap_baseline/MarioSt.elf", "rb") as f:
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if s["st_info"]["type"] == "STT_FILE":
                unit = s.name
                continue
            if s.name and s["st_size"] and s["st_info"]["type"] in ("STT_FUNC", "STT_OBJECT"):
                elf_syms.append((s["st_value"], s["st_size"], s.name, unit, s["st_info"]["bind"]))
    elf_syms.sort()
    starts = [x[0] for x in elf_syms]
    local_key = {}
    for o in dol_objs:
        for sec, v in o.defs.items():
            for off, size, k in v:
                key = o.key(k)
                if key[0]:
                    local_key.setdefault((Path(o.path).stem, key[1]), key)
    addr_roots = 0
    for a in addrs:
        i = bisect.bisect_right(starts, a) - 1
        if i >= 0 and elf_syms[i][0] <= a < elf_syms[i][0] + elf_syms[i][1]:
            v, size, name, unit, bind = elf_syms[i]
            key = by_name.get(name) if bind != "STB_LOCAL" else local_key.get((Path(unit).stem, name))
            if key:
                roots.add(key)
                addr_roots += 1

    for n in rel_refs | mod_refs:
        if n in by_name:
            roots.add(by_name[n])

    # symbols the mod/subrels reference by name (include/generated/ap_dol_refs.inc) and the
    # apworld's patcher/client symbols (data/dol_symbols.keys)
    keyed = []
    refs_inc = MOD / "include/generated/ap_dol_refs.inc"
    if refs_inc.exists():
        for name in re.findall(r"AP_DOL_DECL\(apdol_(\w+)\)", refs_inc.read_text(encoding="utf-8")):
            i = name.index("__")
            keyed.append((name[:i], name[i + 2:]))
    keys_file = APW / "data/dol_symbols.keys"
    if keys_file.exists():
        for line in keys_file.read_text(encoding="utf-8").splitlines():
            k = line.split("#", 1)[0].strip()
            if k:
                keyed.append(tuple(k.split(":", 1)) if ":" in k else ("", k))
    for unit, name in keyed:
        key = by_name.get(name) if not unit else local_key.get((unit, name))
        if key:
            roots.add(key)
        else:
            print(f"deadcode: root {unit + ':' if unit else ''}{name} not found", file=sys.stderr)

    # walk
    live, todo = set(), list(roots)
    while todo:
        k = todo.pop()
        if k in live:
            continue
        live.add(k)
        for t in edges.get(k, ()):
            if t[0] == "" and t not in node_size:
                t = by_name.get(t[1], t)
            if t not in live:
                todo.append(t)

    present = set()
    _unit = ""
    with open(DEC / "build/ap_baseline/MarioSt.elf", "rb") as _f:
        for _s in ELFFile(_f).get_section_by_name(".symtab").iter_symbols():
            if _s["st_info"]["type"] == "STT_FILE":
                _unit = Path(_s.name).stem
                continue
            if _s.name and _s["st_size"]:
                present.add((_unit if _s["st_info"]["bind"] == "STB_LOCAL" else "", _s.name))
    stem_of = {}
    for o in dol_objs:
        for sec, v in o.defs.items():
            for off, size, k in v:
                stem_of[o.key(k)] = Path(o.path).stem
    in_dol = lambda k: ((stem_of.get(k, "") if k[0] else ""), k[1]) in present
    node_size = {k: v for k, v in node_size.items() if in_dol(k)}
    dead = {k: node_size[k] for k in node_size if k not in live}
    if _args.emit_dead:
        objpath = {}
        for o in dol_objs:
            for sec, v in o.defs.items():
                for off, size, k in v:
                    objpath[o.key(k)] = Path(o.path).relative_to(DEC).as_posix()
        rows = sorted(f"{objpath[k]}\t{k[1]}" for k in dead if node_sec[k] == ".text")
        header = "# Unused DOL functions (ap/tools/deadcode.py --emit-dead): object<TAB>symbol\n"
        _args.emit_dead.write_text(header + "\n".join(rows) + "\n", encoding="utf-8")
        print(f"{len(rows)} unused functions -> {_args.emit_dead}")
    by_sec = defaultdict(int)
    for k, sz in dead.items():
        by_sec[node_sec[k]] += sz
    tot = defaultdict(int)
    for k, sz in node_size.items():
        tot[node_sec[k]] += sz
    print(f"roots: {len(roots)} ({len(rel_refs)} names from area RELs, {len(mod_refs & set(by_name))} from the mod, "
          f"{addr_roots} by address)")
    print(f"{'section':10s} {'total':>10s} {'unused':>10s}")
    for s in sorted(tot, key=lambda s: -tot[s]):
        print(f"{s:10s} {tot[s]:10d} {by_sec[s]:10d}  ({100 * by_sec[s] // max(tot[s], 1)}%)")
    print(f"unused in total: {sum(dead.values())} bytes of {sum(node_size.values())}")
    # by source unit
    per_unit = defaultdict(int)
    owner = {}
    for o in dol_objs:
        for sec, v in o.defs.items():
            for off, size, k in v:
                owner[o.key(k)] = Path(o.path).stem
    for k, sz in dead.items():
        per_unit[owner[k]] += sz
    print("largest unused per object:")
    for u, sz in sorted(per_unit.items(), key=lambda x: -x[1])[:30]:
        print(f"  {u:32s} {sz:8d}")
    if _args.v:
        for k, sz in sorted(dead.items(), key=lambda x: -x[1])[:80]:
            print(f"    {sz:7d} {node_sec[k]:8s} {owner[k]}:{k[1]}")


if __name__ == "__main__":
    main()
