#!/usr/bin/env python3
"""Check a ported area (port_subrel.py) against what the mod's subrel did at run time.

Independent of the porter's source rewriting: for every patch statement the port removed from the
subrel (the lines missing from the current subrel source compared with the pre-port copy) it
rebuilds the script the game ran:

    vanilla script words (build/ap_baseline/<area>.plf, with relocations as symbols)
  + index patches   sym[N] = v          v evaluated from the mod expression
  + write patches   writePatch(&sym[N], hook, sizeof(hook))   the hook's words from the compiled
                                        pre-port subrel ELF (relocations as symbols)

and compares it, command by command, with the script in the ported build (build/G8ME01/<area>/
<area>.plf). Both sides are canonicalized the same way:
  * NOPs (opcode 0) dropped, LABELs dropped and GOTOs resolved to the command they reach,
    GOTO(&self[M]) as well; a GOTO to the next command is a fall-through and dropped;
  * a hook that ends with GOTO(&self[M]) continues at word M, a hook that ends in RETURN in the
    middle of a vanilla command continues at the next vanilla command (the words between can't run);
  * a pointer into the subrel (a script a hook runs) is compared, recursively, with the script the
    ported build points to; strings compare by their bytes.
Every other data symbol of the area must be unchanged (compared as words + relocation targets).

    python ap/tools/verify_area.py <area> [--preport DIR] [--mod DIR] [-v]
"""

from __future__ import annotations

import argparse
import difflib
import json
import re
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

sys.path.insert(0, str(Path(__file__).parent))
import lstmap  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
LST = Path("H:/GhidraProjects/TTYDAP/TTYDAP/rel/include/ttyd.us.lst")
PREPORT = ROOT / "build/ap_preport"  # subrel sources + <area>.us.elf before port_subrel.py
OPS = {n: int(v) for n, v in re.findall(r"OPCODE_(\w+)\s*=\s*(\d+)", (ROOT / "include/manager/evtmgr.h").read_text())}
OPN = {v: k for k, v in OPS.items()}
OP_GOTO, OP_LABEL, OP_RETURN, OP_END = OPS["GOTO"], OPS["LBL"], OPS["END_EVT"], OPS["END_SCRIPT"]
BASES = {"LW": -30000000, "GW": -50000000, "LF": -70000000, "GF": -90000000, "LSWF": -110000000,
         "GSWF": -130000000, "LSW": -150000000, "GSW": -170000000, "UW": -190000000, "UF": -210000000}
FLOAT_BASE = -230000000


class Elf:
    """Words of a symbol as tokens: int, or Ref(file, name, addend, target section, target offset)."""

    def __init__(self, path: Path, tag: str):
        self.path, self.tag = path, tag
        self.f = open(path, "rb")
        self.elf = ELFFile(self.f)
        self.symtab = self.elf.get_section_by_name(".symtab")
        self.syms = []  # (shndx, value, size, name, local)
        for s in self.symtab.iter_symbols():
            if isinstance(s["st_shndx"], int) and s.name and s["st_info"]["type"] not in ("STT_SECTION", "STT_FILE"):
                self.syms.append((s["st_shndx"], s["st_value"], s["st_size"], s.name))
        self.relocs: dict[int, dict[int, tuple]] = {}
        for sec in self.elf.iter_sections():
            if isinstance(sec, RelocationSection):
                t = self.relocs.setdefault(sec["sh_info"], {})
                for r in sec.iter_relocations():
                    t[r["r_offset"]] = (self.symtab.get_symbol(r["r_info_sym"]), r["r_addend"])
        self.cache: dict[int, bytes] = {}

    def data(self, sh: int) -> bytes:
        if sh not in self.cache:
            self.cache[sh] = self.elf.get_section(sh).data()
        return self.cache[sh]

    def sym_at(self, sh: int, off: int):
        best = None
        for s in self.syms:
            if s[0] == sh and s[1] <= off < s[1] + max(s[2], 1) and (best is None or s[2] < best[2]):
                best = s
        return best

    def tokens(self, sh: int, off: int, size: int) -> list:
        raw = self.data(sh)[off: off + size]
        out = []
        for k in range(len(raw) // 4):
            r = self.relocs.get(sh, {}).get(off + 4 * k)
            if r is None:
                out.append(struct.unpack(">I", raw[4 * k: 4 * k + 4])[0])
                continue
            sym, add = r
            tsh = sym["st_shndx"]
            if sym["st_info"]["type"] == "STT_SECTION" or (sym.name or "").startswith("@"):
                toff = (sym["st_value"] if sym["st_info"]["type"] != "STT_SECTION" else 0) + add
                inner = self.sym_at(tsh, toff) if isinstance(tsh, int) else None
                name = inner[3] if inner else f"@{tsh}"
                out.append(Ref(self, name, toff - (inner[1] if inner else 0), tsh, toff))
            else:
                toff = sym["st_value"] + add if isinstance(tsh, int) else None
                out.append(Ref(self, sym.name, add, tsh if isinstance(tsh, int) else None, toff))
        return out

    def cstring(self, sh, off) -> bytes | None:
        if sh is None or off is None:
            return None
        sec = self.elf.get_section(sh)
        if not sec.name.startswith((".rodata", ".data", ".sdata")) or sec["sh_type"] == "SHT_NOBITS":
            return None
        d = self.data(sh)
        end = d.find(b"\0", off)
        if end < off or end - off > 4096:
            return None
        return d[off:end]


class Ref:
    def __init__(self, elf: Elf, name: str, addend: int, sh, off):
        self.elf, self.addend, self.sh, self.off = elf, addend, sh, off
        self.name = re.sub(r"^_ZL\d+", "", name)

    def __repr__(self):
        return f"&{self.name}" + (f"+{self.addend:#x}" if self.addend else "")


def cxx_base(name: str) -> str:
    """The unqualified name of a (GCC-mangled) C++ symbol: _Z17checkIntermissionPN... ->
    checkIntermission, _ZN3modL14SirensApproachE... -> SirensApproach."""
    if not name.startswith("_Z"):
        return name
    i = 2
    nested = name[i:i + 1] == "N"
    if nested:
        i += 1
    last = name
    while i < len(name):
        if name[i] == "L":
            i += 1
            continue
        m = re.match(r"\d+", name[i:])
        if not m:
            break
        n = int(m[0])
        i += len(m[0])
        last = name[i:i + n]
        i += n
        if not nested:
            break
        if name[i:i + 1] == "E":
            break
    return last


def sval(v: int) -> int:
    return struct.unpack(">i", struct.pack(">I", v & 0xFFFFFFFF))[0]


class Area:
    def __init__(self, area: str, preport: Path, mod: Path, verbose: bool):
        self.area, self.verbose = area, verbose
        vanilla = ROOT / f"build/ap_baseline/{area}.plf"
        rel = (ROOT / f"build/ap_baseline/{area}.rel").read_bytes()
        self.module = struct.unpack(">I", rel[:4])[0]
        self.van = Elf(vanilla, "vanilla")
        self.new = Elf(ROOT / f"build/G8ME01/{area}/{area}.plf", "port")
        self.sub = Elf(preport / f"{area}/{area}.us.elf", "subrel")
        self.link = lstmap.link(LST, self.module, vanilla)  # lst name -> decomp unit:name
        _, self.vq = lstmap.plf_symbols(vanilla)
        _, self.nq = lstmap.plf_symbols(self.new.path)
        self.preport, self.mod = preport / area / "source", mod / f"subrels/{area}/source"
        self.memo: dict = {}
        self.bad = 0
        # the area's C++ (rels/<area>/include/<area>_ap.h): ap_<area>_X names, dispatch natives
        self.ap_area_names: set[str] = set()
        self.ap_dispatch: dict[str, set[str]] = {}
        head = ROOT / f"rels/{area}/include/{area}_ap.h"
        if head.exists():
            for line in head.read_text(encoding="utf-8").splitlines():
                n = re.search(rf"\b(ap_{area}_\w+)\b", line)
                if not n:
                    continue
                self.ap_area_names.add(n[1])
                d = re.search(r"//\s*dispatch:\s*(.+)$", line)
                if d:
                    self.ap_dispatch[n[1]] = {x.strip().split("::")[-1] for x in d[1].split("|")}
        self.ap_dispatch_targets = {x for v in self.ap_dispatch.values() for x in v}
        self._mod_syms = None
        self.patched_words: dict[str, set[int]] = {}

    # ---- the ported statements
    def ported(self):
        """Patch statements of the pre-port sources that the current sources no longer have (a
        statement text that occurs k times now keeps its first k occurrences)."""
        out = []
        for old in sorted(self.preport.glob("*.cpp")):
            a = old.read_text(encoding="utf-8").splitlines()
            cur = self.mod / old.name
            b = cur.read_text(encoding="utf-8").splitlines() if cur.exists() else []
            left: dict[str, int] = {}
            for line, s in statements(b):
                left[s] = left.get(s, 0) + 1
            for line, s in statements(a):
                if left.get(s, 0) > 0:
                    left[s] -= 1
                else:
                    out.append((old.name, line, s, "\n".join(a)))
        return out

    # ---- mod expression -> token
    def value(self, e: str, src: str):
        e = e.strip()
        e = re.sub(r"^((?:EVT_HELPER_OP|PTR)\(\s*&?)(?:(?!mod::|boss_preview::)\w+::)+(\w+\s*\))$", r"\1\2", e)
        m = re.fullmatch(r"(?:EVT_HELPER_OP|static_cast<int32_t>)\((.*)\)", e)
        if m and not re.fullmatch(r"&?\w+(\[\d+\])?", m[1].strip()):
            return self.value(m[1], src)
        m = re.fullmatch(r"(\w+)\((-?\d+)\)", e)
        if m and m[1] in BASES:
            return (BASES[m[1]] + int(m[2])) & 0xFFFFFFFF
        m = re.fullmatch(r"FLOAT\((-?[\d.]+)f?\)", e)
        if m:
            return (FLOAT_BASE + int(float(m[1]) * 1024)) & 0xFFFFFFFF
        m = re.fullmatch(r"EVT_HELPER_CMD\((\d+),\s*(\d+)\)", e)
        if m:
            return int(m[1]) << 16 | int(m[2])
        if re.fullmatch(r"-?(?:0x[0-9A-Fa-f]+|\d+)", e):
            return int(e, 0) & 0xFFFFFFFF
        m = re.fullmatch(r'PTR\(("(?:[^"\\]|\\.)*")\)', e)
        if m:
            return ("str", eval("b" + m[1]))
        m = re.fullmatch(r"(?:PTR|EVT_HELPER_OP)\(&?(\w+)(?:\[(\d+)\])?\)|&(\w+)\[(\d+)\]", e)
        if m and not (m[2] or m[4]) and self.mod_symbol(m[1] or m[3]):
            return ("lst", self.mod_symbol(m[1] or m[3]), 0)  # a function of the mod (main.dol)
        if m and not (m[2] or m[4]) and f"ap_{self.area}_{m[1] or m[3]}" in self.ap_area_names:
            return ("lst", f"ap_{self.area}_{m[1] or m[3]}", 0)  # the subrel's function, now the area's C++
        if m:
            name = m[1] or m[3]
            idx = int(m[2] or m[4] or 0)
            s = re.search(rf'^\s*(?:static\s+)?const\s+char\s+{name}\s*\[\]\s*=\s*("(?:[^"\\]|\\.)*")', src, re.M)
            if s:
                return ("str", eval("b" + s[1]))
            s = self.sub_sym(name)
            if s is not None:  # a subrel script
                return Ref(self.sub, s[3], 4 * idx, s[0], s[1] + 4 * idx)
            return ("lst", name, 4 * idx)
        m = re.fullmatch(r"reinterpret_cast<int32_t>\(\s*&?([\w:]+)\s*\)|(?:PTR|EVT_HELPER_OP)\(\s*&?([\w:]+)\s*\)", e)
        if m:
            name = m[1] or m[2]
            mangled = self.mod_symbol(name)
            if mangled:
                return ("lst", mangled, 0)
            base = name.split("::")[-1]
            if f"ap_{self.area}_{base}" in self.ap_area_names:
                return ("lst", f"ap_{self.area}_{base}", 0)
            if base in self.ap_dispatch_targets:
                return ("lst", base, 0)
        m = re.fullmatch(r"(\w+)::(\w+)", e)
        if m:
            import port_subrel  # the mod's enum values
            v = port_subrel.mod_enums(self.mod.parents[2]).get(m[1], {}).get(m[2])
            if v is not None:
                return v & 0xFFFFFFFF
        return None

    def accepted(self) -> dict[str, str]:
        """Objects whose difference from the subrel's result was reviewed by hand (settings the
        subrel checked when the area loaded, now checked by the script): ap/port/<area>.accept,
        `<decomp name>: <why>` per line."""
        p = ROOT / f"ap/port/{self.area}.accept"
        out = {}
        if p.exists():
            for line in p.read_text(encoding="utf-8").splitlines():
                if ":" in line and not line.lstrip().startswith("#"):
                    k, v = line.split(":", 1)
                    out[k.strip()] = v.strip()
        return out

    def mod_symbol(self, name: str):
        """The mangled symbol of a mod function (main.dol) by its (partly) qualified name."""
        if self._mod_syms is None:
            import mod_api
            obj = self.mod.parents[2] / "ap_mod.o"
            self._mod_syms = mod_api.mod_symbols(obj) if obj.exists() else {}
            self._mod_demangled = {v: k for k, v in self._mod_syms.items()}
        hits = [m for q, m in self._mod_syms.items() if q == name or q.endswith("::" + name)]
        return hits[0] if len(hits) == 1 else None

    def base_name(self, n: str) -> str:
        """The plain name of a symbol: the last component of a demangled mod symbol."""
        if n.startswith("_Z"):
            self.mod_symbol("x::x")  # load the table
            q = self._mod_demangled.get(n)
            if q:
                return q.split("::")[-1]
        return n.split(":")[-1]

    # ---- runtime script
    def script(self, lst_name: str):
        q = self.link.get(lst_name)
        if q is None or q not in self.vq or q not in self.nq:
            return None
        return q

    def runtime(self, q: str, patches):
        self.patched_words[q] = {idx for kind, idx, val in patches if kind == "i"}
        sh, off, size = self.vq[q]
        toks = self.van.tokens(sh, off, size)
        vb = boundaries(toks)
        hooks = []  # (start, end, kind)
        for kind, idx, val in patches:
            if kind == "i":
                if idx >= len(toks):
                    raise ValueError(f"[{idx}] past the end")
                toks[idx] = val
            else:
                s = self.sub_sym(val)
                if s is None:
                    raise ValueError(f"no {val} in the subrel ELF")
                ht = self.sub.tokens(*s[:3])
                toks[idx: idx + len(ht)] = ht
                n = len(ht) - (1 if ht and ht[-1] == OP_END else 0)  # EVT_END's END_SCRIPT
                hooks.append((idx, idx + n, n != len(ht)))
        return toks, vb, hooks

    def sub_sym(self, name):
        for s in self.sub.syms:
            if re.sub(r"^_ZL\d+", "", s[3]) == name:
                return s
        return None

    def is_self(self, t, q) -> bool:
        if isinstance(t, Ref):
            n = t.name
            if t.elf is self.sub:
                n = self.link.get(n, n)
            return n.split(":")[-1] == q.split(":")[-1] and (t.elf is not self.van or True)
        if isinstance(t, tuple) and t[0] == "lst":
            return self.link.get(t[1], t[1]).split(":")[-1] == q.split(":")[-1]
        return False

    # ---- token equality
    def same(self, a, b) -> bool:
        if isinstance(a, int) or isinstance(b, int):
            return a == b
        na, nb = self.decomp_name(a), self.decomp_name(b)
        if na is not None and nb is not None and na == nb and self.addend(a) == self.addend(b):
            return True
        if nb in self.ap_dispatch and na is not None and self.base_name(na) in self.ap_dispatch[nb]:
            return True
        # a function the subrel defined, now the area's C++ (ap_<area>_X)
        if isinstance(a, Ref) and a.elf is self.sub and a.sh is not None and nb and nb.startswith(f"ap_{self.area}_"):
            base = cxx_base(a.name)
            short = base[len(self.area) + 1:] if base.startswith(self.area + "_") else base  # tou2_x -> x
            if nb in (f"ap_{self.area}_{base}", f"ap_{self.area}_{short}") or                     (nb in self.ap_dispatch and base in self.ap_dispatch[nb]):
                return self.addend(a) == 0 and self.addend(b) == 0
        sa, sb = self.string(a), self.string(b)
        if sa is not None or sb is not None:
            return sa == sb
        # a subrel script against the script the port points to
        if isinstance(a, Ref) and a.elf is self.sub and isinstance(b, Ref) and b.elf is self.new:
            return self.addend(a) == 0 and self.addend(b) == 0 and self.same_script(a, b)
        return False

    def string(self, t):
        if isinstance(t, tuple) and t[0] == "str":
            return t[1]
        if not isinstance(t, Ref):
            return None
        if t.name.startswith("@"):  # literals are anonymous
            return t.elf.cstring(t.sh, t.off)
        if t.elf is self.sub and t.sh is not None:
            # the subrel's own `const char x[] = "..."` (the port uses the literal)
            s = self.sub.cstring(t.sh, t.off)
            inner = self.sub.sym_at(t.sh, t.off)
            if s is not None and inner and inner[1] == t.off and inner[2] == len(s) + 1:
                return s
        return None

    def decomp_name(self, t):
        if isinstance(t, tuple):
            return self.link.get(t[1], t[1]).split(":")[-1] if t[0] == "lst" else None
        if t.elf is self.sub:
            if t.sh is not None:
                return None  # defined in the subrel
            import port_subrel  # DOL names the lst gives an area prefix
            return self.link.get(t.name, port_subrel.dol_lst_map().get(t.name, t.name)).split(":")[-1]
        return t.name

    def addend(self, t):
        return t[2] if isinstance(t, tuple) else t.addend

    def same_script(self, a: Ref, b: Ref) -> bool:
        key = (a.name, b.name)
        if key in self.memo:
            return self.memo[key]
        self.memo[key] = True  # recursion
        sa = self.sub_sym(a.name)
        sb = next((s for s in self.new.syms if s[3] == b.name and s[0] == b.sh and s[1] == b.off), None)
        if sa is None or sb is None:
            self.memo[key] = False
            return False
        ca = canon(self.sub.tokens(*sa[:3]), None, None, [], self)
        cb = canon(self.new.tokens(*sb[:3]), None, None, [], self)
        # a subrel child written with EVT_PATCH_END has no END_SCRIPT after its RETURN
        if ca and cb and (ca[-1][0] == OP_END) != (cb[-1][0] == OP_END):
            ca = ca[:-1] if ca[-1][0] == OP_END else ca
            cb = cb[:-1] if cb[-1][0] == OP_END else cb
        self.memo[key] = self.compare(ca, cb, f"  (child) {a.name} vs {b.name}")
        return self.memo[key]

    def compare(self, ca, cb, what, quiet=False) -> bool:
        for k, (x, y) in enumerate(zip(ca, cb)):
            if x[0] != y[0] or len(x[1]) != len(y[1]) or not all(
                    (u == v) if isinstance(u, tuple) and u and u[0] == "->" else self.same(u, v)
                    for u, v in zip(x[1], y[1])):
                if not quiet:
                    print(f"X  {what}: command {k} differs\n     mod  {show(x)}\n     port {show(y)}")
                return False
        if len(ca) != len(cb):
            if not quiet:
                print(f"X  {what}: {len(ca)} commands vs {len(cb)}")
                longer = ca if len(ca) > len(cb) else cb
                print(f"     extra: {show(longer[min(len(ca), len(cb))])}")
            return False
        return True

    def run(self) -> bool:
        stmts = self.ported()
        by_script: dict[str, list] = {}
        order: list[str] = []
        unchecked = 0
        for fname, line, stmt, src in stmts:
            if re.match(r"(?:extern|const char|static const char)", stmt):
                continue  # declarations subrel_prune.py removed
            m = re.fullmatch(r"(\w+)\[(\d+)\]\s*=\s*(.+);", stmt)
            w = re.fullmatch(r"patch::writePatch\(&(\w+)\[(\d+)\],\s*(\w+),\s*sizeof\(\w+\)\);", stmt)
            if not (m or w):
                print(f"?  {fname}:{line}: not a patch statement: {stmt[:80]}")
                unchecked += 1
                continue
            q = self.script((m or w)[1])
            if q is None:
                print(f"?  {fname}:{line}: {(m or w)[1]} is not an area symbol")
                unchecked += 1
                continue
            if m:
                v = self.value(m[3], src)
                if v is None:
                    print(f"?  {fname}:{line}: cannot evaluate {m[3]}")
                    unchecked += 1
                    continue
                p = ("i", int(m[2]), v)
            else:
                p = ("w", int(w[2]), w[3])
            if q not in by_script:
                by_script[q] = []
                order.append(q)
            by_script[q].append(p)
        self.by_script = by_script
        ok = bad = accepted = 0
        accept = self.accepted()
        for q in order:
            short = q.split(":")[-1]
            try:
                toks, vb, hooks = self.runtime(q, by_script[q])
                ca = canon(toks, vb, q, hooks, self)
            except ValueError as e:
                if "command header" in str(e) and not any(p[0] == "w" for p in by_script[q]):
                    # a data table, not a script: word by word
                    sh, off, size = self.nq[q]
                    nt = self.new.tokens(sh, off, size)
                    if len(nt) == len(toks) and all(self.same(x, y) for x, y in zip(toks, nt)):
                        ok += 1
                        continue
                    if short in accept:
                        accepted += 1
                        print(f"~  {q}: differs, reviewed: {accept[short]}")
                        continue
                    print(f"X  {q}: data table differs")
                    bad += 1
                    continue
                if short in accept:  # the subrel's own result doesn't even parse (reviewed)
                    accepted += 1
                    print(f"~  {q}: {e}; reviewed: {accept[short]}")
                    continue
                print(f"X  {q}: {e}")
                bad += 1
                continue
            sh, off, size = self.nq[q]
            cb = canon(self.new.tokens(sh, off, size), None, q, [], self)
            if self.compare(ca, cb, q, quiet=short in accept):
                ok += 1
                if self.verbose:
                    print(f"ok {q} ({len(by_script[q])} patches)")
            elif short in accept:
                accepted += 1
                print(f"~  {q}: differs, reviewed: {accept[short]}")
                if self.verbose:
                    import difflib
                    for line in difflib.unified_diff([show(c) for c in ca], [show(c) for c in cb], "mod", "port", n=1, lineterm=""):
                        print("     " + line)
            else:
                bad += 1
        # every other data symbol is unchanged; a battle group's unit pointer may now be the area's unit
        # stub (include/ap/unit_stubs.h: the units are in unit packs, ap/tools/unit_packs.py)
        stubs = {}
        hdr = ROOT / "include/ap/unit_stubs.h"
        if hdr.exists():
            for m in re.finditer(rf"#define AP_STUB_{self.area}_(\w+) \(&(\w+)\)", hdr.read_text(encoding="utf-8")):
                stubs[m[1]] = m[2]

        def stubbed(x, y):
            return (isinstance(x, Ref) and isinstance(y, Ref) and stubs.get(x.name) == y.name
                    and x.addend == y.addend == 0)
        same_n = diff_n = 0
        for q, (sh, off, size) in self.vq.items():
            if q in by_script or q not in self.nq:
                continue
            if not self.van.elf.get_section(sh).name.startswith((".data", ".rodata")):
                continue
            a = self.van.tokens(sh, off, size)
            nsh, noff, nsize = self.nq[q]
            b = self.new.tokens(nsh, noff, nsize)
            if len(a) == len(b) and all(self.same(x, y) or (isinstance(x, Ref) and isinstance(y, Ref) and x.name == y.name and x.addend == y.addend)
                                        or stubbed(x, y) for x, y in zip(a, b)):
                same_n += 1
            elif q.split(":")[-1] in accept:
                accepted += 1
                print(f"~  {q}: changed by hand, reviewed: {accept[q.split(':')[-1]]}")
            else:
                diff_n += 1
                print(f"X  {q}: changed, but no ported patch touches it")
        nq_base = {re.sub(r"\$\d+$", "", k) for k in self.nq}  # MWCC numbers function statics
        missing = [q for q in self.vq if q not in self.nq and not q.startswith("...")
                   and re.sub(r"\$\d+$", "", q) not in nq_base
                   and q.split(":")[-1] not in self.nq]  # made global by the port (e.g. jon enemy_info)
        # the unit objects the area REL no longer links (ap/area_units.json): their data is in unit packs
        units_file = ROOT / "ap/area_units.json"
        left_out, left_out_globals = set(), set()
        if units_file.exists():
            for o in json.loads(units_file.read_text(encoding="utf-8")).get(self.area, []):
                left_out.add(Path(o).name + ".c")
                obj = ROOT / "build/G8ME01" / self.area / "src" / f"{o}.o"
                if obj.exists():
                    with open(obj, "rb") as f:
                        for sym in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
                            if sym.name and sym["st_shndx"] != "SHN_UNDEF" and sym["st_info"]["bind"] != "STB_LOCAL":
                                left_out_globals.add(sym.name)

        def unit_symbol(q):
            return q.split(":")[0] in left_out if ":" in q else q in left_out_globals
        unit_data = [q for q in missing if unit_symbol(q)]
        missing = [q for q in missing if not unit_symbol(q)]
        if unit_data:
            print(f"   ({len(unit_data)} symbols of the {len(left_out)} unit objects left out: in unit packs)")
        for q in missing:
            print(f"X  {q}: missing from the port")
        if accepted:
            print(f"   ({accepted} differences reviewed by hand: ap/port/{self.area}.accept)")
        print(f"== {self.area}: {ok} patched scripts match, {bad} differ, {unchecked} statements not checked; "
              f"{same_n} other data symbols unchanged, {diff_n} changed, {len(missing)} missing")
        return bad == 0 and diff_n == 0 and not missing


def align_commands(area: Area, ca, cb) -> dict[int, int]:
    """Command index in ca -> index in cb, by content (difflib on opcode + argument values), for
    scripts whose commands moved because the port inserted some (ap/port/<area>.accept)."""
    import difflib

    def key(cmd):
        out = [cmd[0]]
        for a in cmd[1]:
            if isinstance(a, int):
                out.append(a)
            else:
                st = area.string(a) if not (isinstance(a, tuple) and a and a[0] == "->") else None
                if st is not None:
                    out.append(st)
                    continue
                n = area.decomp_name(a) if not (isinstance(a, tuple) and a and a[0] == "->") else None
                out.append(area.base_name(n) if n else "?")
        return repr(out)
    sm = difflib.SequenceMatcher(None, [key(x) for x in ca], [key(x) for x in cb], autojunk=False)
    out = {}
    for blk in sm.get_matching_blocks():
        for k in range(blk.size):
            out[blk.a + k] = blk.b + k
    return out


def remap(area: Area, locs: list, fallback: dict) -> int:
    """Move the item offsets of locations.json (vanilla file offsets into files/rel/<area>.rel) to
    the ported REL: a patched script through the verified command alignment (same command, same
    word of it), any other object at the same distance from its start. `fallback`: offsets
    remap_offsets.py found, for objects changed by hand ports (gor_00). Returns failures."""
    from remap_offsets import containing, rel_sections, to_section

    vrel = (ROOT / f"build/ap_baseline/{area.area}.rel").read_bytes()
    nrel = (ROOT / f"build/G8ME01/{area.area}/{area.area}.rel").read_bytes()
    vsec, nsec = rel_sections(vrel), rel_sections(nrel)
    cache = {}
    fails = moved = 0
    for loc in locs:
        if not loc.get("offsets"):
            continue
        rels = [rel_of(loc, k) for k in range(len(loc["offsets"]))]
        if area.area not in rels:
            continue
        new = []
        for k_off, text in enumerate(loc["offsets"]):
            if rels[k_off] != area.area:
                new.append(text)
                continue
            fo = int(text, 16)
            sec, so = to_section(vsec, fo)
            hit = containing(area.vq, sec, so)
            res = None
            why = ""
            patched_word = False
            if hit is None:
                why = "in no named object"
            else:
                q, (sh, o, size) = hit
                delta = so - o
                nq = area.nq.get(q)
                if nq is None:
                    why = f"{q} is gone"
                elif q in area.by_script:
                    if q not in cache:
                        toks, vb, hooks = area.runtime(q, area.by_script[q])
                        pa, pb = [], []
                        try:
                            ca = canon(toks, vb, q, hooks, area, pa)
                        except ValueError:
                            # the subrel's result doesn't parse (reviewed): align vanilla with the port
                            toks = area.van.tokens(sh, o, size)
                            pa = []
                            ca = canon(toks, boundaries(toks), q, [], area, pa)
                        ntoks = area.new.tokens(*nq)
                        cb = canon(ntoks, None, q, [], area, pb)
                        cache[q] = (toks, pa, ca, ntoks, pb, cb)
                    toks, pa, ca, ntoks, pb, cb = cache[q]
                    w = delta // 4
                    c = next((c for c in range(len(ca)) if pa[c] <= w <= pa[c] + len(ca[c][1])), None)
                    if c is None or c >= len(cb):
                        why = f"{q}[{w}] is in no command that runs"
                    else:
                        nw = pb[c] + (w - pa[c])
                        if not area.same(toks[w], ntoks[nw]):
                            # a script changed by hand (setting checks inserted): align by content
                            c2 = align_commands(area, ca, cb).get(c)
                            if c2 is not None:
                                nw2 = pb[c2] + (w - pa[c])
                                if nw2 < len(ntoks) and area.same(toks[w], ntoks[nw2]):
                                    nw = nw2
                        if not area.same(toks[w], ntoks[nw]):
                            why = f"{q}[{w}] -> [{nw}]: the words differ"
                        else:
                            res = nq[1] + 4 * nw + delta % 4
                            patched_word = w in area.patched_words.get(q, set())
                elif nq[2] == size:
                    res = nq[1] + delta
                elif q.split(":")[-1] in area.accepted():
                    vt = area.van.tokens(sh, o, size)
                    nt = area.new.tokens(*nq)
                    pa, pb = [], []
                    try:
                        ca = canon(vt, boundaries(vt), q, [], area, pa)
                        cb = canon(nt, None, q, [], area, pb)
                    except ValueError:
                        ca = cb = None
                    w = delta // 4
                    c = None if ca is None else next((c for c in range(len(ca)) if pa[c] <= w <= pa[c] + len(ca[c][1])), None)
                    c2 = None if c is None else align_commands(area, ca, cb).get(c)
                    if c2 is not None and area.same(vt[w], nt[pb[c2] + (w - pa[c])]):
                        res = nq[1] + 4 * (pb[c2] + (w - pa[c])) + delta % 4
                    else:
                        why = f"{q} changed by hand and [{w}] doesn't align"
                elif text in fallback.get(loc["name"], {}):
                    new.append(fallback[loc["name"]][text])
                    continue
                else:
                    why = f"{q} changed without a ported patch"
            if res is None:
                print(f"X  {loc['name']}: 0x{fo:X}: {why}")
                fails += 1
                new.append(text)
                continue
            nfo = nsec[sec][0] + res
            if vrel[fo: fo + 4] != nrel[nfo: nfo + 4] and not patched_word:
                print(f"X  {loc['name']}: 0x{fo:X} -> 0x{nfo:X}: bytes differ")
                fails += 1
                new.append(text)
                continue
            moved += nfo != fo
            new.append(f"0x{nfo:X}")
        loc["offsets"] = new
    print(f"== {area.area}: offsets remapped ({moved} moved), {fails} failed")
    return fails


def rel_of(loc: dict, k: int) -> str:
    """The REL an offset of a location is written to (Rom.py: the second offset of the Excess
    Express "30 Coins" goes to pik)."""
    if "30 Coins" in loc["name"] and k == 1:
        return "pik"
    return loc.get("rel")


def expand_loops(text: str) -> str:
    """`const int ws[] = {a, b}; for (int w : ws) sym[w] = v;` and `for (int w : {a, b}) sym[w] = v;`
    -> `sym[a] = v;` `sym[b] = v;`, one per line (the subrels patch the same native into lists of
    words this way)."""
    lists = {m[1]: [x.strip() for x in m[2].split(",") if x.strip()]
             for m in re.finditer(r"\bconst\s+int\s+(\w+)\s*\[\]\s*=\s*\{([^}]*)\}\s*;", text)}

    def one(m):
        if m[2]:
            words = lists.get(m[2])
            if words is None:
                return m[0]
        else:
            words = [x.strip() for x in m[3].split(",") if x.strip()]
        return "\n".join(f"{m[4]}[{w}] = {m[5].strip()};" for w in words) + "\n"
    return re.sub(r"for\s*\(\s*(?:const\s+)?(?:int|auto)\s+(\w+)\s*:\s*(?:(\w+)|\{([^}]*)\})\s*\)\s*\{?\s*(\w+)\[\1\]\s*=\s*([^;]+);[ \t]*\}?[ \t]*\n?",
                  one, text)


def statements(lines: list[str]):
    """(line number, text) of the patch statements (sym[N] = v; / writePatch(...);)."""
    stmt, first = "", 0
    text = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m[0]), "\n".join(lines), flags=re.S)
    text = expand_loops(text)
    for i, raw in enumerate(text.split("\n")):
        line = raw.split("//", 1)[0].strip()
        if not stmt:
            if not re.match(r"(?:\w+\[\d+\]\s*=|patch::writePatch\()", line):
                continue
            first = i + 1
        stmt = (stmt + " " + line).strip()
        if stmt.endswith(";"):
            yield first, re.sub(r"\s+", " ", stmt)
            stmt = ""


def boundaries(toks) -> set[int]:
    out, i = set(), 0
    while i < len(toks):
        out.add(i)
        h = toks[i]
        if not isinstance(h, int):
            break
        if h & 0xFFFF == OP_END:
            break
        i += 1 + (h >> 16)
    return out


def canon(toks, vb, q, hooks, area: Area, positions: list | None = None):
    """[(opcode, args)] with GOTOs as ('->', command index) and LABELs/NOPs/fall-throughs gone.
    positions, if given, gets the first word of each command."""
    hook_end = {e: has_end for s, e, has_end in hooks}
    cmds = []  # [op, args, goto target: ('w', word) | ('l', label) | None]
    at_word: dict[int, int] = {}
    labels: dict[int, int] = {}
    i = 0
    while i < len(toks):
        h = toks[i]
        if not isinstance(h, int):
            raise ValueError(f"word {i} should be a command header: {h}")
        op, argc = h & 0xFFFF, h >> 16
        at_word.setdefault(i, len(cmds))
        args = toks[i + 1: i + 1 + argc]
        end = i + 1 + argc
        if op == 0 and argc == 0:
            i += 1
            continue
        if op == OP_LABEL and isinstance(args[0], int):
            lid = sval(args[0])
            if not -128 <= lid <= 127:
                raise ValueError(f"LABEL({lid}): evtmgr keeps label ids as s8")
            labels.setdefault(lid, len(cmds))
            if len(labels) > 16:
                raise ValueError("more than 16 labels")
            i = end
            continue
        tgt = None
        if op == OP_GOTO:
            a = args[0]
            if q is not None and area.is_self(a, q):
                tgt = ("w", area.addend(a) // 4)
            elif isinstance(a, int):
                tgt = ("l", sval(a))
        cmds.append([op, list(args), tgt, i])
        if op == OP_END:
            # a hook's END_SCRIPT mid-script: absolute GOTOs from before it still reach words after
            # it (the port keeps them as code with labels): walk on from the first such target
            pending = sorted({c[2][1] for c in cmds if c[2] and c[2][0] == "w" and c[2][1] >= end
                              and c[2][1] not in at_word})
            if pending:
                cmds.pop()
                i = pending[0]
                continue
            break
        # after an unconditional GOTO(&self[M]) (an index patch over a longer command) the rest of
        # the old command can't run: continue at the next vanilla command
        if tgt and tgt[0] == "w" and vb is not None and end not in vb and end not in hook_end                 and not any(s <= i < e for s, e, _ in hooks):
            nxt = [b for b in vb if b > end]
            if nxt:
                i = min(nxt)
                continue
        # an index patch made this header a RETURN over a longer command: the rest of the old command
        # can't run (its words aren't commands); continue at the next vanilla command
        patched = area.patched_words.get(q, set()) if q is not None else set()
        if (op == OP_RETURN and vb is not None and i in patched and end not in vb and end not in patched
                and end not in hook_end and not any(s <= i < e for s, e, _ in hooks)):
            nxt = [b for b in vb if b > end] + [p for p in patched if p > end]
            if nxt:
                i = min(nxt)
                continue
        # a hook's tail: GOTO(&self[M]) continues at M; RETURN mid-command at the next vanilla one
        if end in hook_end:
            if tgt and tgt[0] == "w" and tgt[1] > end:
                i = tgt[1]
                continue
            if op == OP_RETURN and not hook_end[end] and vb is not None and end not in vb:
                nxt = [b for b in vb if b > end]
                if nxt:
                    i = min(nxt)
                    continue
        i = end
    # resolve gotos to command indexes
    res = []
    for op, args, tgt, pos in cmds:
        if tgt is None:
            res.append([op, args, None, pos])
            continue
        if tgt[0] == "w":
            ci = at_word.get(tgt[1])
        else:
            ci = labels.get(tgt[1])
        if ci is None:
            raise ValueError(f"GOTO target {tgt} is not a command")
        res.append([op, args, ci, pos])
    # drop fall-through gotos (a goto to the command right after it), renumber
    keep = [not (t is not None and t == k + 1) for k, (op, args, t, pos) in enumerate(res)]
    newidx, n = [], 0
    for k in range(len(res) + 1):
        newidx.append(n)
        if k < len(res) and keep[k]:
            n += 1
    out = []
    for k, (op, args, t, pos) in enumerate(res):
        if not keep[k]:
            continue
        if t is not None:
            args = [("->", newidx[t])]
        out.append((op, args))
        if positions is not None:
            positions.append(pos)
    return out


def show(c) -> str:
    return f"{OPN.get(c[0], c[0])}({', '.join(repr(a) if not isinstance(a, int) else hex(a) for a in c[1])})"


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("areas", nargs="+")
    ap.add_argument("--preport", type=Path, default=PREPORT)
    ap.add_argument("--mod", type=Path, default=ROOT.parent / "ap-proto/rel")
    ap.add_argument("-v", "--verbose", action="store_true")
    ap.add_argument("--remap", nargs=2, type=Path, metavar=("VANILLA_JSON", "OUT_JSON"),
                    help="also move locations.json item offsets (vanilla) to the ported RELs")
    ap.add_argument("--fallback", type=Path, help="remap_offsets.py output for hand-ported objects")
    a = ap.parse_args()
    good = True
    locs = fallback = None
    if a.remap:
        import json
        locs = json.loads(a.remap[0].read_text(encoding="utf-8"))
        fallback = {}
        if a.fallback:
            van = {l["name"]: l.get("offsets") for l in locs}
            for l in json.loads(a.fallback.read_text(encoding="utf-8")):
                if l.get("offsets") and van.get(l["name"]):
                    fallback[l["name"]] = dict(zip(van[l["name"]], l["offsets"]))
    for area in a.areas:
        ar = Area(area, a.preport, a.mod, a.verbose)
        good &= ar.run()
        if locs is not None:
            good &= remap(ar, locs, fallback) == 0
    if locs is not None:
        import json
        a.remap[1].write_text(json.dumps(locs, indent=2, ensure_ascii=False) + chr(10), encoding="utf-8")
    sys.exit(0 if good else 1)


if __name__ == "__main__":
    main()
