#!/usr/bin/env python3
"""Port a mod subrel's script patches into the decomp's area source.

The subrels (TTYDAP rel/subrels/<area>) patch the area REL's event scripts at run time:
    sym[N] = value;                                   index patch (one word)
    patch::writePatch(&sym[N], hook, sizeof(hook));   write patch (copies a script over words N..)
This replays them, in order, on a word model of each decomp script and writes the result back as
decomp source:
  * words keep their source text (arguments as written in the decomp; patched words get the mod's
    value converted to decomp syntax); command headers keep their macro, or get the one for the
    patched (argc, opcode) when a patch rewrites a header (EVT_HELPER_CMD);
  * the changed stretch is re-split into commands from the patched words;
  * a hook ending in GOTO(&sym[M]) replaces words N..M (the words in between are dead), a hook
    ending in RETURN replaces N.. up to the next original command boundary, a GOTO(&sym[K]) inside a
    hook becomes LABEL/GOTO; scripts a hook runs (RUN_CHILD_EVT(x) of a subrel script) are added to
    the decomp file;
Not ported (left in the subrel, reported): patches inside if/for blocks (settings-dependent), C/asm
patches (writeIntWithCache, writeBranch*, hooks), patches to scripts outside the area REL, and
hooks that use the subrel's own native functions or symbols the decomp can't resolve.

The ported statements are removed from the subrel source (`--apply`); everything else stays.

    python ap/tools/port_subrel.py <area> [--mod <TTYDAP rel>] [--apply]
"""

from __future__ import annotations

import argparse
import re
import struct
import sys
from collections import defaultdict
from pathlib import Path

from elftools.elf.elffile import ELFFile

sys.path.insert(0, str(Path(__file__).parent))
import lstmap  # noqa: E402
import modevt  # noqa: E402
import srcedit as E  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
ORIG_LST = Path("H:/GhidraProjects/TTYDAP/TTYDAP/rel/include/ttyd.us.lst")  # vanilla offsets
OPS = {n: int(v) for n, v in re.findall(r"OPCODE_(\w+)\s*=\s*(\d+)", (ROOT / "include/manager/evtmgr.h").read_text())}
MACRO_OP = {}  # decomp macro -> opcode
for _m in re.finditer(r"#define (\w+)(\([^)]*\))?\s+EVT_CMD\((\d+|NUMARGS[^,]*\)), OPCODE_(\w+)\)",
                      (ROOT / "include/evt/evt_cmd.h").read_text(encoding="utf-8")):
    MACRO_OP.setdefault(_m[1], OPS[_m[4]])
OP_GOTO = OPS["GOTO"]
OP_RETURN = OPS["END_EVT"]
# evtmgr keeps at most 16 labels per script, with s8 ids (make_jump_table; evtSearchLabel compares
# the s8 with the GOTO's int), so new labels must be unused ids in 0..127
LABEL_FIRST = 100
LABEL_MAX = 16


class PortError(Exception):
    pass


# ---- the mod's patch statements ----------------------------------------------------------

def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m[0].count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def patch_functions(src: str):
    """[(function name, [(line number, statement, top level)])] for every function whose body has
    index or write patches."""
    out = []
    clean = strip_comments(src)
    for m in re.finditer(r"^\s*(?:static\s+)?void\s+(\w+)\s*\([^)]*\)\s*\n?\s*\{", clean, re.M):
        start = m.end()
        depth, i = 1, start
        while depth and i < len(clean):
            depth += {"{": 1, "}": -1}.get(clean[i], 0)
            i += 1
        body = clean[start:i - 1]
        line0 = clean.count("\n", 0, start) + 1
        stmts, depth, buf, bline = [], 0, "", None
        for k, line in enumerate(body.split("\n")):
            s = line.strip()
            if not s:
                continue
            if bline is None:
                bline = line0 + k
            buf += " " + s
            depth += s.count("{") - s.count("}")
            if depth == 0 and (s.endswith(";") or s.endswith("}")):
                top = not buf.strip().startswith(("if", "for", "while", "else", "{", "switch"))
                stmts.append(((bline, line0 + k), buf.strip(), top))
                buf, bline = "", None
        if any(re.match(r"\w+\[\d+\]\s*=|patch::writePatch\(&", s) for _, s, _ in stmts):
            out.append((m[1], stmts))
    return out


# ---- names ---------------------------------------------------------------------------------

class Names:
    def __init__(self, area: str, module: int):
        self.area = area
        plf = ROOT / f"build/ap_baseline/{area}.plf"
        self.link = lstmap.link(ORIG_LST, module, plf)  # lst name -> decomp "unit:name" / name
        _, self.by_name = lstmap.plf_symbols(plf)
        self.dol = set()
        with open(ROOT / "build/G8ME01/MarioSt.elf", "rb") as f:
            for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
                if s.name and s["st_shndx"] != "SHN_UNDEF" and s["st_info"]["bind"] != "STB_LOCAL":
                    self.dol.add(s.name)
        self.lst_dol = set(lstmap_dol_names())

    def decomp(self, lst_name: str) -> str | None:
        q = self.link.get(lst_name)
        return q.split(":")[-1] if q else None

    def unit_of(self, lst_name: str) -> str | None:
        q = self.link.get(lst_name)
        return q.split(":")[0] if q and ":" in q else None

    def known(self, name: str) -> bool:
        return name in self.dol or any(k.split(":")[-1] == name for k in self.by_name)


_DOL_LST_MAP: dict[str, str] | None = None


def dol_lst_map() -> dict[str, str]:
    """The mod lst's DOL names -> the decomp's names, by address in the vanilla main.dol (the lst
    names some DOL scripts after an area, e.g. hom_evt_sub_mail_event = evt_sub_mail_event)."""
    global _DOL_LST_MAP
    if _DOL_LST_MAP is None:
        by_addr: dict[int, str] = {}
        with open(ROOT / "build/ap_baseline/MarioSt.elf", "rb") as f:
            for sym in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
                if sym.name and sym["st_shndx"] != "SHN_UNDEF" and sym["st_info"]["type"] in ("STT_OBJECT", "STT_FUNC"):
                    by_addr.setdefault(sym["st_value"], sym.name)
        _DOL_LST_MAP = {}
        for line in ORIG_LST.read_text(encoding="utf-8", errors="replace").splitlines():
            m = re.match(r"^([0-9A-Fa-f]{8}):(\S+)$", line.strip())
            if m and int(m[1], 16) in by_addr and by_addr[int(m[1], 16)] != m[2]:
                _DOL_LST_MAP[m[2]] = by_addr[int(m[1], 16)]
    return _DOL_LST_MAP


def lstmap_dol_names():
    for line in ORIG_LST.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.match(r"^([0-9A-Fa-f]{8}):(\S+)$", line.strip())
        if m:
            yield m[2]


# ---- mod-only names --------------------------------------------------------------------------

def _enum_values(body: str) -> dict[str, int]:
    out, v = {}, -1
    for item in strip_comments(body).split(","):
        item = item.strip()
        if not item:
            continue
        m = re.fullmatch(r"(\w+)\s*(?:=\s*(-?(?:0x[0-9A-Fa-f]+|\d+)))?", item)
        if not m:
            break  # an expression: stop rather than guess
        v = int(m[2], 0) if m[2] else v + 1
        out[m[1]] = v
    return out


_MOD_ENUMS: dict[str, dict[str, int]] | None = None
_DECOMP_ITEMS: dict[int, str] | None = None


def mod_enums(mod: Path) -> dict[str, dict[str, int]]:
    """namespace -> {constant: value} for the mod's `namespace N { enum e { ... } }` headers."""
    global _MOD_ENUMS
    if _MOD_ENUMS is None:
        _MOD_ENUMS = {}
        for h in (mod / "include").rglob("*.h"):
            text = h.read_text(encoding="utf-8", errors="replace")
            for m in re.finditer(r"namespace\s+(\w+)\s*\{\s*enum\s+\w*\s*(?::\s*\w+\s*)?\{(.*?)\}", text, re.S):
                _MOD_ENUMS.setdefault(m[1], {}).update(_enum_values(m[2]))
    return _MOD_ENUMS


def decomp_items() -> dict[int, str]:
    global _DECOMP_ITEMS
    if _DECOMP_ITEMS is None:
        text = (ROOT / "include/mario/mario_pouch.h").read_text(encoding="utf-8")
        body = text[text.index("typedef enum ItemType {") + 23: text.index("} ItemType;")]
        _DECOMP_ITEMS = {v: k for k, v in _enum_values(body).items()}
    return _DECOMP_ITEMS


def ap_names(area: str) -> dict[str, str]:
    """Mod name -> C name for code the decomp calls by name: the mod's functions in main.dol
    (ap/mod_api.txt -> include/ap/mod.h; keyed by the qualified name and every shorter suffix,
    e.g. boss_preview::SceneDialogue) and the area's own C++ (rels/<area>/include/<area>_ap.h:
    `ap_<area>_X` for the subrel's X)."""
    out: dict[str, str] = {}
    spec = ROOT / "ap/mod_api.txt"
    if spec.exists():
        for raw in spec.read_text(encoding="utf-8").splitlines():
            parts = raw.split("#", 1)[0].split()
            if len(parts) >= 3:
                q = parts[1].split("::")
                for k in range(len(q)):
                    out.setdefault("::".join(q[k:]), parts[0])
    head = ROOT / f"rels/{area}/include/{area}_ap.h" if area else None
    if head and head.exists():
        pre = f"ap_{area}_"
        for m in re.finditer(rf"\b({pre}(\w+))\b", head.read_text(encoding="utf-8")):
            out[m[2]] = m[1]
            out[f"mod::{m[2]}"] = m[1]
    return out


def ap_headers(area: str, text: str) -> list[str]:
    """Headers for the AP C names text uses."""
    want = []
    if area and re.search(rf"\bap_{area}_\w+", text):
        want.append(f"{area}_ap.h")
    mod_names = set(ap_names("").values())
    if any(n in mod_names for n in re.findall(r"\bap_\w+", text)):
        want.append("ap/mod.h")
    return want


def prep_mod_src(text: str, mod: Path, area: str = "") -> str:
    """Mod-only names in decomp terms, line count unchanged: ItemId::X -> the decomp ITEM_ name of
    the same value, other mod enum constants -> numbers, PTR(&s) of a `const char s[] = "..."` ->
    the literal."""
    enums = mod_enums(mod)
    items = decomp_items()

    def enum(m):
        ns, name = m[1], m[2]
        if ns not in enums or name not in enums[ns]:
            return m[0]
        v = enums[ns][name]
        if ns == "ItemId" and v in items:
            return items[v]
        return str(v)
    # functions the decomp calls by C name (before the enum pass, which would eat Ns::X)
    apn = ap_names(area)

    def apname(m):
        c = apn.get(m[2])
        return f"PTR({c})" if c else m[0]
    text = re.sub(r"reinterpret_cast<int32_t>\(\s*()&?([\w:]+)\s*\)", apname, text)
    text = re.sub(r"(?<![\w:])(?:PTR|EVT_HELPER_OP)\(\s*()&?([\w:]+)\s*\)", apname, text)
    text = re.sub(r"\b(USER_FUNC\(\s*)([\w:]+)", lambda m: m[1] + apn[m[2]] if m[2] in apn else m[0], text)
    text = re.sub(r"\b(\w+)::(\w+)\b", enum, text)
    strings = dict(re.findall(r'^\s*(?:static\s+)?const\s+char\s+(\w+)\s*\[\]\s*=\s*("(?:[^"\\]|\\.)*")\s*;', text, re.M))
    for name, lit in strings.items():
        text = re.sub(rf"PTR\(&?{re.escape(name)}\)", lambda m: f"PTR({lit})", text)
    return text


# ---- values ----------------------------------------------------------------------------------

def value_text(expr: str, names: Names, self_sym: str, child=None):
    """The decomp source text for a patched word, or ('H', argc, op) for a header, or
    ('GOTO', target word) for &self[N]."""
    e = expr.strip()
    e = re.sub(r"^((?:EVT_HELPER_OP|PTR)\(\s*&?)(?:\w+::)+(\w+\s*\))$", r"\1\2", e)  # ttyd namespaces
    m = re.fullmatch(r"EVT_HELPER_CMD\((\d+),\s*(\d+)\)", e)
    if m:
        return ("H", int(m[1]), int(m[2]))
    m = re.fullmatch(r"(?:EVT_HELPER_OP|PTR)\(&?(\w+)\[(\d+)\]\)", e)
    if m:
        if m[1] == self_sym:
            return ("SELF", int(m[2]))
        raise PortError(f"pointer into another script {e}")
    m = re.fullmatch(r"EVT_HELPER_OP\(((?:GSWF?|LSWF?|LW|LF|GW|GF|UW|UF)\(-?\d+\))\)", e)
    if m:
        return m[1]
    if re.fullmatch(r"(?:GSWF?|LSWF?|LW|LF|GW|GF|UW|UF)\(-?\d+\)|-?\d+|0x[0-9A-Fa-f]+", e):
        return e
    if re.fullmatch(r"(?:EVT_HELPER_OP\()?(ITEM_\w+)\)?", e):
        return re.fullmatch(r"(?:EVT_HELPER_OP\()?(ITEM_\w+)\)?", e)[1]
    m = re.fullmatch(r'PTR\(("(?:[^"\\]|\\.)*")\)', e)
    if m:
        return f"STRING({m[1]})"
    m = re.fullmatch(r"(?:EVT_HELPER_OP|PTR)\(&?(\w+)\)", e)
    if m and m[1].startswith("ap_") and m[1] in set(ap_names(names.area).values()):
        return f"PTR({m[1]})"
    if m:
        d = names.decomp(m[1])
        if d:
            return f"PTR({d})"
        if names.known(m[1]):
            return m[1]
        c = child(m[1]) if child else None
        if c:
            return f"PTR({c})"
        raise PortError(f"unknown symbol {m[1]} (a subrel native?)")
    m = re.fullmatch(r"FLOAT\((-?[\d.]+)f?\)", e)
    if m:
        return f"FLOAT({float(m[1])}f)"
    raise PortError(f"cannot convert value {e}")


_CONSTANTS: dict[str, int] | None = None


def decomp_constant(name: str) -> int | None:
    """The value of a decomp enum constant or #define (an argument word left over where a command
    now starts: an argument that is 0 runs as a NOP)."""
    global _CONSTANTS
    if not re.fullmatch(r"[A-Z_][A-Z0-9_]*", name.strip()):
        return None
    if _CONSTANTS is None:
        _CONSTANTS = {}
        for h in (ROOT / "include").rglob("*.h"):
            text = h.read_text(encoding="utf-8", errors="replace")
            for m in re.finditer(r"^#define\s+([A-Z_][A-Z0-9_]*)\s+\(?(-?(?:0x[0-9A-Fa-f]+|\d+))\)?\s*$", text, re.M):
                _CONSTANTS.setdefault(m[1], int(m[2], 0))
            for m in re.finditer(r"typedef\s+enum\s*\w*\s*\{(.*?)\}", text, re.S):
                for k, v in _enum_values(m[1]).items():
                    _CONSTANTS.setdefault(k, v)
    v = _CONSTANTS.get(name.strip())
    return None if v is None else v & 0xFFFFFFFF


# ---- word model of a decomp script -----------------------------------------------------------

class Script:
    def __init__(self, src: E.Src, name: str):
        self.src, self.name = src, name
        self.w = E.WordEdits(src, name)
        keep, text = self.w._active()
        self.cmds = list(E._commands(text))
        self.words: list = []  # ('H', macro or None, argc, op) | ('A', text)
        self.starts = set()
        for li, start, n, macro, args, last in self.cmds:
            self.starts.add(start)
            op = MACRO_OP.get(macro)
            self.words.append(("H", macro, n - 1, op))
            self.words += [("A", a.strip()) for a in (args if E.ARGC[macro] == -1 else args[: n - 1])]
            if len(self.words) != start + n:
                raise PortError(f"{name}: word count mismatch at {macro}")
        self.total = len(self.words)
        self.touched: set[int] = set()
        self.cuts: list[tuple[int, int]] = []  # dead stretches [a, b) to drop
        self.labels: dict[int, int] = {}  # target word -> label id
        self.children: list[str] = []  # subrel scripts (subrel names) this script now uses
        self.goto_headers: set[int] = set()  # words an index patch made a GOTO header
        # words after an index-patched RETURN / GOTO(&self[T]) header: the old command's left-over
        # arguments up to the next vanilla command or patched word are dead (cut in rebuild)
        self.dead_after: set[int] = set()

    def set(self, idx: int, word):
        if idx >= self.total:
            raise PortError(f"{self.name}[{idx}] past the end ({self.total} words)")
        self.words[idx] = word
        self.touched.add(idx)

    def label_for(self, target: int) -> int:
        if target not in self.labels:
            used = set(self.labels.values())
            for li, start, n, macro, args, last in self.cmds:
                if macro == "LABEL" and args and re.fullmatch(r"\d+", args[0].strip()):
                    used.add(int(args[0]))
            free = [i for i in list(range(LABEL_FIRST, 128)) + list(range(LABEL_FIRST - 1, -1, -1)) if i not in used]
            if len(used) >= LABEL_MAX:
                raise PortError(f"{self.name}: more than {LABEL_MAX} labels")
            self.labels[target] = free[0]
        return self.labels[target]

    def rebuild(self) -> str:
        """Re-split the patched words into commands and give the script's new source."""
        if not self.touched:
            return None
        for d in self.dead_after:
            stop = min([x for x in self.starts if x >= d] + [x for x in self.touched if x >= d] + [self.total])
            if stop > d:
                self.cuts.append((d, stop))
        self.dead_after = set()
        # drop dead stretches
        alive = [True] * self.total
        for a, b in self.cuts:
            for i in range(a, b):
                alive[i] = False
        gotos = {int(w[1][6:]) for k, w in enumerate(self.words)
                 if alive[k] and w[0] == "A" and isinstance(w[1], str) and w[1].startswith("@SELF:")}
        lo = min(self.touched | {a for a, _ in self.cuts} | set(self.labels) | gotos)
        # region start: the original command holding lo
        start = max(s for s in self.starts if s <= lo)
        hi = max(self.touched | {b - 1 for _, b in self.cuts} | set(self.labels) | gotos)  # GOTO targets too
        out_cmds = []  # (text, first word)
        i = start
        while True:
            if i >= self.total:
                break
            if i > hi and i in self.starts:
                break
            if not alive[i]:
                i += 1
                continue
            word = self.words[i]
            if word[0] != "H":
                # a patched header given as a number (e.g. `= 0`): (argc << 16) | opcode
                try:
                    v = int(word[1], 0) & 0xFFFFFFFF
                except ValueError:
                    v = decomp_constant(word[1])
                    if v is None:
                        raise PortError(f"{self.name}: word {i} ({word[1]}) would be read as a command")
                word = ("H", None, v >> 16, v & 0xFFFF)
            _, macro, argc, op = word
            if op == OPS["END_SCRIPT"] and argc == 0 and out_cmds and out_cmds[-1][1] in ("GOTO", "RETURN"):
                # a leftover word after an unconditional GOTO/RETURN: never runs (and END_SCRIPT in
                # the middle would stop evtmgr's label scan), drop it
                i += 1
                continue
            if op == OPS["END_SCRIPT"] and argc == 0:
                raise PortError(f"{self.name}: END_SCRIPT word {i} in the middle of the script")
            if op == OPS["NEXT"]:
                # opcode 0 is the interpreter's own "next" step: the mod uses it as a no-op filler
                # to keep later words in place, which the rewritten script doesn't need
                i += 1 + argc
                continue
            args = []
            for k in range(argc):
                a = self.words[i + 1 + k]
                if not alive[i + 1 + k]:
                    raise PortError(f"{self.name}: command at {i} runs into a removed stretch")
                if a[0] == "H":
                    raise PortError(f"{self.name}: header word inside the arguments at {i + 1 + k}")
                args.append(a[1])
            if macro is None:
                dec = modevt.DEC.get((op, argc)) or modevt.DEC.get((op, -1))
                if dec is None:
                    raise PortError(f"{self.name}: no decomp macro for opcode {op} with {argc} args")
                macro = dec[0]
            out_cmds.append((i, macro, args))
            i += 1 + argc
        end = i
        if end not in self.starts and end != self.total:
            raise PortError(f"{self.name}: the patched stretch ends inside a command (word {end})")
        for first, macro, args in out_cmds:
            if macro == "GOTO" and args and args[0].startswith("@SELF:"):
                self.label_for(int(args[0][6:]))
        lines = []
        for first, macro, args in out_cmds:
            if first in self.labels:
                lines.append(f"LABEL({self.labels[first]})")
            if macro == "GOTO" and args and args[0].startswith("@SELF:"):
                target = int(args[0][6:])
                args = [str(self.label_for(target))]
            parens = E.ARGC.get(macro, 0) != 0
            lines.append(f"{macro}({', '.join(args)})" if parens else macro)
        missing = [t for t in self.labels if t not in [c[0] for c in out_cmds]]
        if missing:
            # a label target outside the rewritten stretch: put it there by widening once
            raise PortError(f"{self.name}: GOTO target word {missing[0]} outside the patched stretch")
        a_line = self.w.command_at(start)[0]
        b_line = self.w.command_at(end - 1)[1] if end > start else a_line
        original = self.w.lines[a_line:b_line + 1]
        if any(l.strip().startswith("#") for l in original):
            # other versions keep their lines: #if VERSION == VERSION_US <new> #else <old> #endif
            depth = 0
            for l in original:
                s = l.strip()
                if s.startswith("#if"):
                    depth += 1
                elif s.startswith("#endif"):
                    depth -= 1
                    if depth < 0:
                        break
            if depth != 0:
                raise PortError(f"{self.name}: the patched stretch cuts an #if VERSION block")
            indent = original[0][: len(original[0]) - len(original[0].lstrip())]
            new_lines = ["#if VERSION == VERSION_US"] + [indent + l for l in lines] + ["#else"] + original + ["#endif"]
            self.w.lines[a_line:b_line + 1] = new_lines
            return self.w.text()
        self.w.replace_range(start, end if end != self.total else None, "\n".join(lines))
        return self.w.text()


# ---- hooks ---------------------------------------------------------------------------------

def hook_commands(mod_src: str, hook: str, names: Names):
    """The hook script as [(macro, [arg texts])] in decomp syntax, its ending, and child scripts."""
    text = unqualify(modevt.extract(mod_src, hook))
    ends_patch = text.rstrip().endswith("EVT_PATCH_END()")
    conv, problems = modevt.convert(text, {k: v.split(":")[-1] for k, v in names.link.items()})
    # GOTO(&sym[M]) to the same script stays symbolic: @SELF:M
    conv = re.sub(r"GOTO\(&(\w+)\[(\d+)\]\)", lambda m: f"GOTO(@SELF:{m[1]}:{m[2]})", conv)
    body = conv.replace("EVT_PATCH_END()", "EVT_END()")
    body = re.sub(r"^static EVT_BEGIN", "EVT_BEGIN", body, flags=re.M)
    cmds = []
    try:
        for li, start, n, macro, args, last in E._commands(body):
            cmds.append((macro, [a.strip() for a in args]))
    except ValueError as e:
        raise PortError(f"{hook}: {e}")
    if not cmds:
        raise PortError(f"{hook}: empty")
    return cmds, ends_patch


def unqualify(text: str) -> str:
    return re.sub(r"\b(?:[A-Za-z_]\w*::)+([A-Za-z_]\w*)", r"\1", text)


SCRIPT_MACROS = {"CALL_CHILD", "SPAWN_EVENT", "SPAWN_EVENT_GET_ID", "RESTART_EVENT"}
IDENT = re.compile(r"(?:PTR\()?&?([A-Za-z_]\w*)\)?")


def check_args(macro: str, args: list[str], names: Names, child, local: set[str]) -> list[str]:
    """Arguments with subrel scripts renamed to their decomp copies; raises for names the decomp
    can't resolve where a function or script is expected."""
    out = []
    for i, a in enumerate(args):
        m = IDENT.fullmatch(a.strip())
        if m and not names.known(m[1]) and m[1] not in local                 and m[1] not in set(ap_names(names.area).values()):  # the mod's / the area's C++
            c = child(m[1])
            if c:
                a = a.replace(m[1], c)
            elif (macro == "CALL" and i == 0) or macro in SCRIPT_MACROS or re.search(r"[a-z]", m[1]):
                raise PortError(f"{macro} {m[1]}: not in the decomp (a subrel native or table?)")
        out.append(a)
    return out


class Children:
    """Subrel scripts copied into one decomp file: subrel name -> (decomp name, source text)."""

    def __init__(self, src: E.Src, names: Names):
        self.src, self.names = src, names
        self.done: dict[str, tuple[str, str]] = {}
        self.order: list[str] = []  # dependencies first

    def port(self, mod_src: str, name: str, stack: tuple = ()) -> str | None:
        if name in self.done:
            return self.done[name][0]
        if not re.search(rf"^EVT_BEGIN\({re.escape(name)}\)\n", mod_src, re.M):
            return None
        if name in stack:
            raise PortError(f"subrel script {name} is recursive")
        text = unqualify(modevt.extract(mod_src, name))
        if not text.rstrip().endswith("EVT_END()"):
            raise PortError(f"{name} is a patch, not a script")
        conv, problems = modevt.convert(text, {**dol_lst_map(), **{k: v.split(":")[-1] for k, v in self.names.link.items()}})
        if problems:
            raise PortError(f"subrel script {name}: {problems[0]}")
        if re.search(r"GOTO\(&", conv):
            raise PortError(f"subrel script {name} jumps into another script")
        dname = name
        if self.names.known(name) or re.search(rf"\b{re.escape(name)}\b", self.src.text):
            dname = "ap_" + name
        lines = []
        try:
            cmds = list(E._commands(conv))
        except ValueError as e:
            raise PortError(f"subrel script {name}: {e}")
        if not cmds:
            raise PortError(f"subrel script {name}: empty")
        for li, start, n, macro, args, last in cmds:
            if macro not in E.ARGC:
                raise PortError(f"subrel script {name}: {macro} isn't a decomp macro")
            argv = check_args(macro, [x.strip() for x in args], self.names,
                              lambda c: self.port(mod_src, c, stack + (name,)), set())
        # rename the children it uses, then itself
        for c in list(self.done):
            if self.done[c][0] != c:
                conv = re.sub(rf"\b{re.escape(c)}\b", self.done[c][0], conv)
        conv = re.sub(rf"EVT_BEGIN\({re.escape(name)}\)", f"EVT_BEGIN({dname})", conv, count=1)
        self.done[name] = (dname, "// Archipelago (from the subrel)\n" + conv.strip() + "\n")
        self.order.append(name)
        return dname

    def needed(self, roots: set[str]) -> list[str]:
        """The children (dependencies first) that roots need, transitively."""
        want = set()
        todo = list(roots)
        while todo:
            c = todo.pop()
            if c in want or c not in self.done:
                continue
            want.add(c)
            for d in self.done:
                if d != c and re.search(rf"\b{re.escape(self.done[d][0])}\b", self.done[c][1].split("\n", 2)[2]):
                    todo.append(d)
        return [c for c in self.order if c in want]


_DECL_HEADERS: dict[str, str] | None = None


def decl_headers() -> dict[str, str]:
    """name -> header (include path) declaring it: USER_FUNC(x), EVT_DEF(x), extern ... x[]."""
    global _DECL_HEADERS
    if _DECL_HEADERS is None:
        _DECL_HEADERS = {}
        inc = ROOT / "include"
        for h in sorted(inc.rglob("*.h")):
            text = h.read_text(encoding="utf-8", errors="replace")
            rel = h.relative_to(inc).as_posix()
            for m in re.finditer(r"^\s*(?:USER_FUNC|EVT_DEF|EVT_DECLARE)\((\w+)\)|^\s*extern\s+[\w ]+?\b(\w+)\s*\[", text, re.M):
                _DECL_HEADERS.setdefault(m[1] or m[2], rel)
    return _DECL_HEADERS


def top_level_include_end(text: str) -> int:
    """The offset after the last #include outside any #if block (0 if none)."""
    depth, at, pos = 0, 0, 0
    for line in text.split("\n"):
        st = line.strip()
        if st.startswith("#if"):
            depth += 1
        elif st.startswith("#endif"):
            depth -= 1
        elif st.startswith("#include") and depth == 0:
            at = pos + len(line) + 1
        pos += len(line) + 1
    return at


def add_includes(src: E.Src, texts: list[str], names: Names) -> list[str]:
    """Add #include lines for DOL names in texts that src neither defines nor includes."""
    heads = decl_headers()
    have = set(re.findall(r'^#include\s+"([^"]+)"', src.text, re.M))
    want = []
    for text in texts:
        for ident in set(re.findall(r"\b[A-Za-z_]\w*\b", text)):
            h = heads.get(ident)
            if h and h not in have and h not in want and ident in names.dol \
                    and not re.search(rf"^(?:static\s+)?(?:EVT_BEGIN\({ident}\)|USER_FUNC\({ident}\))", src.text, re.M):
                want.append(h)
    for text in texts:
        for h in ap_headers(names.area, text):
            if h not in have and h not in want:
                want.append(h)
    if want:
        at = top_level_include_end(src.text)
        src.text = src.text[:at] + "".join(f'#include "{h}"\n' for h in want) + src.text[at:]
    return want


def port_area(area: str, mod: Path, apply: bool) -> None:
    rel = (ROOT / f"build/ap_baseline/{area}.rel").read_bytes()
    module = struct.unpack(">I", rel[:4])[0]
    names = Names(area, module)
    src_files = sorted((mod / f"subrels/{area}/source").glob("*.cpp"))
    ported_lines: dict[Path, set[int]] = defaultdict(set)
    ported_stmts: dict = {}
    report = defaultdict(list)
    scripts: dict[tuple[str, str], Script] = {}
    srcs: dict[Path, E.Src] = {}
    children: dict[Path, Children] = {}

    def child_porter(sc: Script, mod_src: str):
        ch = children.setdefault(sc.src.path, Children(sc.src, names))

        def port(name: str) -> str | None:
            d = ch.port(mod_src, name)
            if d and name not in sc.children:
                sc.children.append(name)
            return d
        return port

    def decomp_file(unit: str) -> Path:
        hits = list((ROOT / f"rels/{area}/src").rglob(f"{Path(unit).stem}.c"))
        if len(hits) != 1:
            raise PortError(f"no single source for unit {unit}")
        return hits[0]

    def script_for(lst_name: str) -> Script:
        unit = names.unit_of(lst_name)
        dname = names.decomp(lst_name)
        if not dname:
            raise PortError(f"{lst_name} is not in {area}.rel")
        if unit is None:  # a global: find its unit from the PLF
            q = next((k for k in names.by_name if k.split(":")[-1] == dname), None)
            unit = q.split(":")[0] if q and ":" in q else None
            if unit is None:
                hits = [p for p in (ROOT / f"rels/{area}/src").rglob("*.c")
                        if re.search(rf"EVT_BEGIN\({re.escape(dname)}\)", p.read_text(encoding="utf-8", errors="replace"))]
                if len(hits) != 1:
                    raise PortError(f"cannot find the source of {dname}")
                path = hits[0]
            else:
                path = decomp_file(unit)
        else:
            path = decomp_file(unit)
        key = (str(path), dname)
        if key not in scripts:
            if path not in srcs:
                srcs[path] = E.Src(path)
            try:
                scripts[key] = Script(srcs[path], dname)
            except KeyError:
                raise PortError(f"{dname} is not a script in {path.name}")
        return scripts[key]

    for path in src_files:
        mod_src = prep_mod_src(path.read_text(encoding="utf-8"), mod, area)
        for func, stmts in patch_functions(mod_src):
            for line, stmt, top in stmts:
                m = re.match(r"(\w+)\[(\d+)\]\s*=\s*(.+);$", stmt)
                w = re.match(r"patch::writePatch\(&(\w+)\[(\d+)\],\s*(\w+),\s*sizeof\(\w+\)\);$", stmt)
                if not (m or w):
                    if re.search(r"\w+\[\d+\]\s*=|writePatch", stmt):
                        report["left (not a plain patch)"].append(f"{path.name}:{line[0]}: {stmt[:90]}")
                    continue
                if not top:
                    report["left (conditional)"].append(f"{path.name}:{line[0]}: {stmt[:90]}")
                    continue
                sym = (m or w)[1]
                try:
                    sc = script_for(sym)
                    child = child_porter(sc, mod_src)
                    if m:
                        v = value_text(m[3], names, sym, child)
                        idx = int(m[2])
                        if isinstance(v, tuple) and v[0] == "H":
                            sc.set(idx, ("H", None, v[1], v[2]))
                            if v[2] == 2 and v[1] == 0:  # RETURN: the rest of the old command is dead
                                sc.dead_after.add(idx + 1)
                            if v[2] == 1 and v[1] == 0:  # END_SCRIPT: the script ends here (EVT_END writes it)
                                sc.cuts.append((idx, sc.total))
                            if v[2] == 4 and v[1] == 1:  # GOTO: see the target below
                                sc.goto_headers.add(idx)
                        elif isinstance(v, tuple) and v[0] == "SELF":
                            sc.set(idx, ("A", f"@SELF:{v[1]}"))
                            if idx - 1 in sc.goto_headers:
                                # GOTO(&self[T]) over a longer command: the rest of that command is
                                # left-over arguments (cut); the commands after it stay (dead code)
                                sc.dead_after.add(idx + 1)
                        else:
                            sc.set(idx, ("A", v))
                    else:
                        idx, hook = int(w[2]), w[3]
                        cmds, ends_patch = hook_commands(mod_src, hook, names)
                        apply_hook(sc, idx, cmds, sym, names, child, ends_patch)
                    ported_lines[path].update(range(line[0], line[1] + 1))
                    ported_stmts[(str(path), line)] = (sym, str(sc.src.path), sc.name)
                except PortError as e:
                    report["left (cannot port)"].append(f"{path.name}:{line[0]}: {stmt[:70]} -- {e}")

    # write the scripts back
    failed: set = set()
    for key, sc in scripts.items():
        try:
            new = sc.rebuild()
            if new is not None:
                E.resolve_us(new)  # must still be well-formed
                sc.src.replace_block(sc.name, new)
                if has_decl(sc.src, sc.name):
                    sc.src.set_size(sc.name, E.count_words(sc.src.get(sc.name)))
        except (PortError, ValueError, IndexError, KeyError) as e:
            failed.add(key)
            report["left (script rebuild failed)"].append(f"{sc.name}: {e}")
    # a script is ported whole or not at all: what stays in the subrel (conditional patches,
    # unportable ones, hooks that GOTO into it) indexes the vanilla words, which the port moves
    while True:
        more = set()
        remaining = remaining_code(src_files, ported_stmts, failed)
        for key, sc in scripts.items():
            if key in failed or not sc.touched:
                continue
            for s in {s for (s, f, n) in ported_stmts.values() if (f, n) == key}:
                if re.search(rf"\b{re.escape(s)}\s*\[", remaining):
                    more.add(key)
                    report["left (the subrel still indexes the script)"].append(f"{sc.name} ({s})")
                    break
        if not more:
            break
        failed |= more
    print(f"== {area}:{sum(len(v) for v in ported_lines.values())} patches ported into "
          f"{len([k for k, s in scripts.items() if s.touched and k not in failed])} scripts")
    for k, v in report.items():
        print(f"  {k}: {len(v)}")
        for x in v[:12]:
            print(f"    {x}")
    if failed:
        print("  (scripts whose rebuild failed keep every patch in the subrel)")
    if failed:
        bad = {(f, n) for f, n in failed}
        for (path, line), (sym, file, name) in list(ported_stmts.items()):
            if (file, name) in bad:
                ported_lines[Path(path)].difference_update(range(line[0], line[1] + 1))
                del ported_stmts[(path, line)]
        # re-read the sources so the failed scripts are left as they were
        for path in list(srcs):
            fresh = E.Src(path)
            for (file, name), sc in scripts.items():
                if file == str(path) and (file, name) not in bad and sc.touched:
                    fresh.replace_block(name, sc.src.get(name))
                    if has_decl(fresh, name):
                        fresh.set_size(name, E.count_words(fresh.get(name)))
            srcs[path] = fresh
    for path, ch in children.items():
        src = srcs[path]
        users = [sc for (f, n), sc in scripts.items()
                 if f == str(path) and (f, n) not in failed and sc.children]
        need = ch.needed({c for sc in users for c in sc.children})
        if not need:
            continue
        first = min(users, key=lambda sc: src.block(sc.name)[0])
        span = src.doc_comment(first.name)
        at = span[0] if span else src.block(first.name)[0]
        # declarations before #if arms: insert outside any #if block
        block = "\n".join(ch.done[c][1] for c in need) + "\n"
        src.text = src.text[:at] + block + src.text[at:]
        print(f"  {path.name}: copied subrel scripts " + ", ".join(ch.done[c][0] for c in need))
    for path, src in srcs.items():
        texts = [src.get(sc.name) for (f, n), sc in scripts.items()
                 if f == str(path) and (f, n) not in failed and sc.touched]
        if path in children:
            texts += [v[1] for v in children[path].done.values()]
        added = add_includes(src, texts, names)
        if added:
            print(f"  {path.name}: includes " + ", ".join(added))
    if apply:
        for path, src in srcs.items():
            src.save()
        for path, lines in ported_lines.items():
            remove_lines(path, lines)
        print(f"  written: {len(ported_stmts)} statements moved")


def remaining_code(src_files, ported_stmts, failed) -> str:
    """The subrel's code (no comments, no extern declarations) once the ported statements of the
    scripts not in `failed` are gone and subrel_prune.py has removed what that leaves unused."""
    import subrel_prune

    drop: dict[Path, set[int]] = defaultdict(set)
    for (path, line), (sym, file, name) in ported_stmts.items():
        if (file, name) not in failed:
            drop[Path(path)].update(range(line[0], line[1] + 1))
    files = {}
    for p in src_files:
        lines = p.read_text(encoding="utf-8").replace("\r\n", "\n").split("\n")
        files[p] = "\n".join(l for k, l in enumerate(lines, 1) if k not in drop[p])
    files, _ = subrel_prune.prune(files)
    code = "\n".join(subrel_prune.code_only(t) for t in files.values())
    return re.sub(r"^\s*extern\b[^\n]*", "", code, flags=re.M)


def has_decl(src: E.Src, name: str) -> bool:
    return re.search(rf"^(?:static |extern )?EvtWord {re.escape(name)}\[", src.text, re.M) is not None


def apply_hook(sc: Script, idx: int, cmds, sym: str, names: Names, child=None, ends_patch=True) -> None:
    """Copy a hook's commands over words idx.. and cut what it makes unreachable."""
    words = []
    local = {names.decomp(sym) or sym, sym}
    for macro, args in cmds:
        args = [a if a.startswith("@SELF:") else b
                for a, b in zip(args, check_args(macro, args, names, child or (lambda c: None), local))]
        if macro not in E.ARGC:
            raise PortError(f"hook command {macro} isn't a decomp macro")
        op = MACRO_OP[macro]
        n = len(args) if E.ARGC[macro] == -1 else E.ARGC[macro]
        words.append(("H", macro, n, op))
        for a in args[:n]:
            m = re.fullmatch(r"@SELF:(\w+):(\d+)", a)
            if m:
                if m[1] not in (sym, names.decomp(sym)):
                    raise PortError(f"hook jumps into another script {m[1]}")
                words.append(("A", f"@SELF:{m[2]}"))
            else:
                words.append(("A", a))
    last_macro = cmds[-1][0]
    tail_goto = last_macro == "GOTO" and words[-1][1].startswith("@SELF:")
    if tail_goto:
        target = int(words[-1][1][6:])
        words = words[:-2]  # the GOTO: falling through reaches the target
        end = idx + len(words)
        if target < end or (not ends_patch and target <= end):
            # (a hook ending in EVT_END also writes END_SCRIPT at word end)
            raise PortError(f"hook GOTO back to word {target}")
        for k, wd in enumerate(words):
            sc.set(idx + k, wd)
        if target > end:
            sc.cuts.append((end, target))
            sc.touched.add(end)
        return
    for k, wd in enumerate(words):
        sc.set(idx + k, wd)
    end = idx + len(words)
    if not ends_patch:
        # EVT_END: the copy also wrote END_SCRIPT at word end, which ends the script there
        if last_macro != "RETURN":
            raise PortError("hook ends in EVT_END without RETURN")
        # a GOTO inside the hook may jump past it (absolute address, so the END_SCRIPT doesn't stop
        # it): keep the vanilla words from the first such target on
        later = [int(w[1][6:]) for w in words if w[0] == "A" and isinstance(w[1], str)
                 and w[1].startswith("@SELF:") and int(w[1][6:]) >= end]
        stop = min(later) if later else sc.total
        if end < stop:
            sc.cuts.append((end, stop))
        return
    if last_macro == "RETURN" and end not in sc.starts and end < sc.total:
        nxt = min(s for s in sc.starts | {sc.total} if s > end)
        sc.cuts.append((end, nxt))


def remove_lines(path: Path, lines: set[int]) -> None:
    raw = path.read_bytes()
    crlf = b"\r\n" in raw
    text = raw.decode("utf-8").replace("\r\n", "\n").split("\n")
    out = [l for k, l in enumerate(text, 1) if k not in lines]
    body = "\n".join(out)
    path.write_bytes((body.replace("\n", "\r\n") if crlf else body).encode("utf-8"))


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("areas", nargs="+")
    ap.add_argument("--mod", type=Path, default=ROOT.parent / "ap-proto/rel")
    ap.add_argument("--apply", action="store_true")
    a = ap.parse_args()
    for area in a.areas:
        port_area(area, a.mod, a.apply)


if __name__ == "__main__":
    main()
