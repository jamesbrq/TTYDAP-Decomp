#!/usr/bin/env python3
"""Show each index patch of a mod Apply*Patches() function next to the vanilla command it hits.

    python ap/tools/patchview.py <subrel .cpp> <function> <area> <module id>

Index patches (`sym[N] = expr;`) are printed with the command that contains word N and
the argument position; writePatch / writeIntWithCache lines are listed as they are.
"""

from __future__ import annotations

import io
import re
import sys
from contextlib import redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import evtdis  # noqa: E402
import lstmap  # noqa: E402

LST = Path("H:/GhidraProjects/TTYDAP/TTYDAP/rel/include/ttyd.us.lst")
ROOT = Path(__file__).resolve().parents[2]


def body_of(src: str, func: str) -> str:
    m = re.search(rf"void\s+{func}\s*\(\s*\)\s*\{{", src)
    if not m:
        sys.exit(f"{func} not found")
    i, depth = m.end(), 1
    while depth:
        depth += {"{": 1, "}": -1}.get(src[i], 0)
        i += 1
    return src[m.end() : i - 1]


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8")
    cpp, func, area, module = Path(sys.argv[1]), sys.argv[2], sys.argv[3], int(sys.argv[4])
    plf_path = ROOT / f"build/ap_baseline/{area}.plf"
    plf = evtdis.Plf(plf_path)
    _, qualified = lstmap.plf_symbols(plf_path)
    names = lstmap.link(LST, module, plf_path)
    cache: dict[str, list[str]] = {}

    def listing(sym: str) -> list[str]:
        if sym not in cache:
            q = names.get(sym)
            if q is None or q not in qualified:
                cache[sym] = []
            else:
                sh, off, size = qualified[q]
                buf = io.StringIO()
                with redirect_stdout(buf):
                    evtdis.disasm(plf, sh, off, size, out=buf)
                cache[sym] = buf.getvalue().splitlines()
        return cache[sym]

    for line in body_of(cpp.read_text(encoding="utf-8"), func).splitlines():
        s = line.strip()
        m = re.match(r"(\w+)\[(\d+)\]\s*=\s*(.+);", s)
        if not m:
            if s and not s.startswith("//"):
                print(f"    {s}")
            continue
        sym, idx, expr = m[1], int(m[2]), m[3]
        hit = None
        for l in listing(sym):
            mm = re.match(r"\s*\[\s*(\d+)\]", l)
            if mm and int(mm[1]) <= idx:
                hit = (int(mm[1]), l.strip())
        where = f"{names.get(sym, '?')}"
        if hit:
            arg = idx - hit[0]
            print(f"{sym}[{idx}] := {expr:28s} | {where} arg{arg} of {hit[1]}")
        else:
            print(f"{sym}[{idx}] := {expr:28s} | {where} (no listing)")


if __name__ == "__main__":
    main()
