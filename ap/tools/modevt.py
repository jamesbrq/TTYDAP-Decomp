#!/usr/bin/env python3
"""Convert event scripts written with the mod's ttyd-tools macros (TTYDAP/rel/include/evt_cmd.h)
into the decomp's macros (include/evt/evt_cmd.h).

Both macro sets are read from their headers and joined on the opcode number, so a macro only
converts to the decomp macro that emits the same opcode. Also rewrites:
    USER_FUNC(ns::f, ...)  -> CALL(f, ...)        PTR("text") -> STRING("text")
    PTR(&sym)              -> PTR(sym)            FLOAT(40.00) -> FLOAT(40.0f)
    EVT_BEGIN(name)        -> static EVT_BEGIN(name)
Anything it cannot convert is left alone and reported.

    python ap/tools/modevt.py <mod source> <script names...>   # prints the converted scripts
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MOD_EVT = Path("H:/GhidraProjects/TTYDAP/TTYDAP/rel/include/evt_cmd.h")


def mod_macros() -> dict[str, tuple[int, int]]:
    """mod macro name -> (opcode, argc)."""
    out = {}
    for m in re.finditer(r"#define (\w+)\(([^)]*)\)\s*\\?\s*EVT_HELPER_CMD\((\d+), (\d+)\)", MOD_EVT.read_text()):
        out[m[1]] = (int(m[4]), int(m[3]))
    out["USER_FUNC"] = (91, -1)
    return out


def decomp_macros() -> dict[tuple[int, int], tuple[str, bool]]:
    """(opcode, argc) -> (decomp macro name, takes parentheses)."""
    ops = {
        n: int(v)
        for n, v in re.findall(r"OPCODE_(\w+)\s*=\s*(\d+)", (ROOT / "include/manager/evtmgr.h").read_text())
    }
    out: dict[tuple[int, int], tuple[str, bool]] = {}
    text = (ROOT / "include/evt/evt_cmd.h").read_text(encoding="utf-8")
    for m in re.finditer(r"#define (\w+)(\([^)]*\))?\s+EVT_CMD\((\d+|NUMARGS[^,]*\)), OPCODE_(\w+)\)", text):
        name, params, argc, op = m[1], m[2], m[3], m[4]
        argc = -1 if argc.startswith("NUMARGS") else int(argc)
        key = (ops[op], argc)
        out.setdefault(key, (name, params is not None))
    return out


MOD = mod_macros()
DEC = decomp_macros()


def convert(src: str, names: dict[str, str] | None = None) -> tuple[str, list[str]]:
    """names: mod lst name -> decomp name, applied to every identifier."""
    problems: list[str] = []
    s = src
    if names:
        s = re.sub(r"\b\w+\b", lambda m: names.get(m[0], m[0]), s)
    s = re.sub(r"^EVT_BEGIN\((\w+)\)", r"static EVT_BEGIN(\1)", s, flags=re.M)
    s = re.sub(r"USER_FUNC\((?:\w+::)*(\w+)", r"CALL(\1", s)
    s = re.sub(r'PTR\(("(?:[^"\\]|\\.)*")\)', r"STRING(\1)", s)
    s = re.sub(r"PTR\(&(\w+)\)", r"PTR(\1)", s)
    s = re.sub(r"FLOAT\((-?\d+)\.(\d+)\)", lambda m: f"FLOAT({m[1]}.{m[2].rstrip('0') or '0'}f)", s)

    def repl(m: re.Match) -> str:
        name, args = m[1], m[2]
        if name not in MOD or name == "USER_FUNC":
            return m[0]
        op, argc = MOD[name]
        dec = DEC.get((op, argc))
        if dec is None:
            problems.append(f"no decomp macro for {name} (opcode {op}, {argc} args)")
            return m[0]
        dname, parens = dec
        return f"{dname}({args})" if parens else dname

    # command macros: an identifier at the start of a line, with its (non-nested) argument list
    s = re.sub(r"(?<=^)([ \t]*)([A-Z_][A-Z0-9_]*)\(([^()]*(?:\([^()]*\)[^()]*)*)\)",
               lambda m: m[1] + repl(re.match(r"(\w+)\((.*)\)$", f"{m[2]}({m[3]})", re.S)), s, flags=re.M)
    s = s.replace("\t", "    ")
    for left in re.findall(r"^\s*(EVT_PATCH_END\(\)|GOTO\(&[^)]*\))", s, re.M):
        problems.append(f"needs a hand port: {left.strip()}")
    return s, problems


def extract(src: str, name: str) -> str:
    m = re.search(rf"^EVT_BEGIN\({re.escape(name)}\)\n.*?^EVT_(?:PATCH_)?END\(\)", src, re.S | re.M)
    if not m:
        raise KeyError(name)
    return m[0]


def lst_names(area: str, module: int) -> dict[str, str]:
    sys.path.insert(0, str(Path(__file__).parent))
    import lstmap

    lst = Path("H:/GhidraProjects/TTYDAP/TTYDAP/rel/include/ttyd.us.lst")
    link = lstmap.link(lst, module, ROOT / f"build/ap_baseline/{area}.plf")
    return {k: v.split(":")[-1] for k, v in link.items()}


def main() -> None:
    import argparse

    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("src", type=Path)
    ap.add_argument("names", nargs="+")
    ap.add_argument("--area")
    ap.add_argument("--module", type=lambda x: int(x, 16), help="module id (hex, as in the lst)")
    a = ap.parse_args()
    src = a.src.read_text(encoding="utf-8")
    names = lst_names(a.area, a.module) if a.area else None
    for name in a.names:
        out, problems = convert(extract(src, name), names)
        print(out)
        for p in problems:
            print(f"// TODO(port): {p}")
        print()


if __name__ == "__main__":
    main()
