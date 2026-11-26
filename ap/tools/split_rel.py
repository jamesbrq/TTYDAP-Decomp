#!/usr/bin/env python3
"""Link the second REL of a split area (ap/rel_splits.json).

The area RELs load into one fixed buffer sized for the largest of them, so one oversized area costs
that much RAM everywhere. An area can be split: its maps' objects divided between the area's own
REL (the dtk build, which leaves the "moved" objects out) and a second REL (this tool), each with the
shared objects; the prolog source is built a second time with the split's define so it registers only
its own maps. seq_mapchange getAreaName loads the second REL for the split's maps.

This links like the unit packs (ap/tools/unit_packs.py): mwld -r1 into a PLF, then elf2rel against
main.dol's symbols, with the split's module id. Every reference must resolve to an object here or to
main.dol (a moved object that needs a kept one is an error, not a silent unresolved jump).

    python ap/tools/split_rel.py <area> --dol-elf build/G8ME01/MarioSt.elf -o <out.rel> <objects...|@rsp>
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[2]
MWLD = ROOT / "build/compilers/GC/2.6/mwldeppc.exe"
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
"""


def run(cmd):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, cwd=ROOT)
    if r.returncode:
        sys.exit(f"{' '.join(str(c) for c in cmd)}\n{r.stdout}\n{r.stderr}")


def symbols(elf: Path):
    defined, undefined = set(), set()
    with open(elf, "rb") as f:
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if not s.name or s["st_info"]["type"] in ("STT_SECTION", "STT_FILE"):
                continue
            if s["st_shndx"] == "SHN_UNDEF":
                undefined.add(s.name)
            elif s["st_info"]["bind"] != "STB_LOCAL":
                defined.add((s.name, s["st_value"]))
    return defined, undefined


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("area")
    ap.add_argument("--dol-elf", type=Path, required=True)
    ap.add_argument("-o", "--out", type=Path, required=True)
    ap.add_argument("objects", nargs="+")
    a = ap.parse_args()
    objects = []
    for o in a.objects:
        objects += Path(o[1:]).read_text().split() if o.startswith("@") else [o]

    split = json.loads((ROOT / "ap/rel_splits.json").read_text(encoding="utf-8"))[a.area]
    out = a.out
    plf = out.with_suffix(".plf")
    out.parent.mkdir(parents=True, exist_ok=True)
    lcf = out.with_suffix(".lcf")
    lcf.write_text(LCF, encoding="utf-8")
    run([MWLD, "-fp", "hardware", "-nodefaults", "-sdata", "0", "-sdata2", "0", "-r1", "-lcf", lcf,
         "-m", "_prolog", "-o", plf, *objects])

    dol, _ = symbols(a.dol_elf)
    dol = dict(dol)
    _, undefined = symbols(plf)
    missing = sorted(n for n in undefined if n not in dol)
    if missing:
        sys.exit(f"{split['name']}: references neither in its objects nor in main.dol "
                 f"(move the defining object too, ap/rel_splits.json): {', '.join(missing)}")
    lst = out.with_suffix(".lst")
    lst.write_text("\n".join(f"{v:08X}:{n}" for n, v in sorted(dol.items())) + "\n", encoding="utf-8")
    run(["elf2rel", plf, lst, out, "--rel-id", str(split["module_id"])])
    print(f"{out}: {out.stat().st_size} bytes, module {split['module_id']}, maps {' '.join(split['maps'])}")


if __name__ == "__main__":
    main()
