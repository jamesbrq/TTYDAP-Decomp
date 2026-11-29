#!/usr/bin/env python3
"""Make the AP build's DOL linker script from the one dtk generates (configure.py --ap).

The AP code (src/ap) links into the game's own sections like any DOL source, so the script only
changes what the link keeps (FORCEACTIVE):
  * names the AP RELs import from main.dol that this version's vanilla RELs don't, so dtk's list
    doesn't force them (ap/dol_force_active.txt);
  * with --roots (configure.py --ap-strip), only the real roots stay forced (ap/dol_roots.txt,
    ap/tools/dol_roots.py), so mwld dead-strips the rest.

    python ap/tools/ap_ldscript.py <ldscript.lcf> -o <out.lcf> [--roots ap/dol_roots.txt]
"""

from __future__ import annotations

import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def read_roots(path: Path) -> list[str]:
    return [l.split("#", 1)[0].strip() for l in path.read_text(encoding="utf-8").splitlines()
            if l.split("#", 1)[0].strip()]


def write_ldscript(src: Path, out: Path, roots: list[str] | None = None) -> None:
    text = src.read_text(encoding="utf-8")
    nl = "\r\n" if "\r\n" in text else "\n"
    lines = text.split(nl)

    # 1. dead-stripping: only the real roots stay forced (ap/tools/dol_roots.py)
    if roots is not None:
        f = next(i for i, l in enumerate(lines) if l.strip() == "FORCEACTIVE")
        close = next(i for i in range(f, len(lines)) if lines[i].strip() == "}")
        lines[f + 2:close] = [f"    {n}" for n in roots]

    # 2. DOL names the AP RELs import that this version's vanilla RELs don't (so dtk doesn't force them):
    # ap/dol_force_active.txt. A name the build doesn't define only draws mwld's "doesn't exist" warning.
    extra = ROOT / "ap/dol_force_active.txt"
    if extra.is_file():
        f = next(i for i, l in enumerate(lines) if l.strip() == "FORCEACTIVE")
        close = next(i for i in range(f, len(lines)) if lines[i].strip() == "}")
        have = {l.strip() for l in lines[f + 2:close]}
        lines[close:close] = [f"    {n}" for n in read_roots(extra) if n not in have]

    out.write_text(nl.join(lines), encoding="utf-8")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("ldscript", type=Path)
    ap.add_argument("-o", "--out", type=Path, required=True)
    ap.add_argument("--roots", type=Path, help="dead-strip: FORCEACTIVE only these (ap/dol_roots.txt)")
    a = ap.parse_args()
    write_ldscript(a.ldscript, a.out, read_roots(a.roots) if a.roots else None)


if __name__ == "__main__":
    main()
