#!/usr/bin/env python3
"""Build an area's AP C++ object: rels/<area>/ap/*.cpp, compiled with devkitPPC GCC like the mod,
merged into one relocatable object that the area's REL link takes next to its MWCC objects.

This is where code of the mod that only one area uses lives (the subrels' natives, the checks
their scripts call, what the subrel did when the area loaded). It sees the mod's headers
(TTYDAP rel/include) and calls the mod in main.dol by name; the area's own C code calls it through
`extern "C"` names (`ap_<area>_*`, declared in rels/<area>/ap/<area>_ap.h for the C side).

  python ap/tools/build_area_obj.py <area> --mod <TTYDAP rel dir> -o <out.o> [--sources <file.cpp> ...]

The object has only .text, .rodata, .data and .bss (mwld's REL link script knows those); static
constructors are refused (a REL's _prolog runs _ctors, but keep it simple: no globals with
constructors).
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[2]

DKP = Path(os.environ.get("DEVKITPPC", ""))
if not (DKP / "bin").is_dir():
    DKP = Path("C:/devkitPro/devkitPPC")
BIN = DKP / "bin"

MACHDEP = ["-mno-sdata", "-mgcn", "-DGEKKO", "-mcpu=750", "-meabi", "-mhard-float"]
CFLAGS = ["-nostdlib", "-ffreestanding", "-ffunction-sections", "-fdata-sections", "-g0", "-Oz",
          "-Wall", "-Wextra", "-Wno-uninitialized", "-fno-asynchronous-unwind-tables", *MACHDEP,
          "-DTTYD_US", "-DAP_DOL", "-DAP_AREA"]
CXXFLAGS = ["-fno-exceptions", "-fno-rtti", "-std=gnu++23", "-fno-threadsafe-statics", *CFLAGS]

LDSCRIPT = """\
SECTIONS
{
    .text   : { *(.text .text.* .gnu.linkonce.t.*) }
    .rodata : { *(.rodata .rodata.* .gnu.linkonce.r.*) }
    .data   : { *(.data .data.* .gnu.linkonce.d.*) }
    .bss    : { *(.bss .bss.* .gnu.linkonce.b.* COMMON) }
    /DISCARD/ : { *(.comment) *(.gnu.attributes) *(.eh_frame) *(.note.*) }
}
"""


def sources(area: str) -> list[Path]:
    d = ROOT / "rels" / area / "ap"
    return sorted(p for p in d.glob("*.cpp")) if d.is_dir() else []


def run(cmd: list) -> None:
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{' '.join(map(str, cmd[:1]))}: {r.stderr or r.stdout}")
    if r.stderr.strip():
        print(r.stderr, file=sys.stderr, end="")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("area")
    ap.add_argument("--mod", type=Path, required=True, help="TTYDAP rel/ directory (headers)")
    ap.add_argument("-o", "--out", type=Path, required=True)
    ap.add_argument("--depfile", type=Path)
    ap.add_argument("--sources", nargs="+", help="only these rels/<area>/ap files (a split REL, ap/rel_splits.json)")
    a = ap.parse_args()

    srcs = sources(a.area)
    if a.sources:
        srcs = [p for p in srcs if p.name in a.sources]
    if not srcs:
        sys.exit(f"no rels/{a.area}/ap/*.cpp")
    tmp = a.out.parent / f"{a.out.stem}.parts"
    tmp.mkdir(parents=True, exist_ok=True)
    incs = [f"-I{ROOT / 'rels' / a.area / 'ap'}", f"-I{ROOT / 'ap' / 'area_include'}",
            f"-I{a.mod / 'include'}"]
    objs, deps = [], []
    for src in srcs:
        obj = tmp / (src.stem + ".o")
        dep = tmp / (src.stem + ".d")
        run([BIN / "powerpc-eabi-g++", *CXXFLAGS, *incs, "-MMD", "-MF", dep, "-c", src, "-o", obj])
        objs.append(obj)
        deps.append(dep)
    lds = tmp / "area.ld"
    lds.write_text(LDSCRIPT)
    merged = tmp / "merged.o"
    run([BIN / "powerpc-eabi-ld", "-r", "-T", lds, "-o", merged, *objs])
    run([BIN / "powerpc-eabi-objcopy", "--strip-debug", merged, a.out])

    with open(a.out, "rb") as f:
        names = {s.name for s in ELFFile(f).iter_sections() if s.name}
    bad = [n for n in names if n.startswith((".ctors", ".dtors", ".init_array", ".sdata", ".sbss"))]
    if bad:
        a.out.unlink()
        sys.exit(f"{a.area}: unsupported sections {bad} (no static constructors, no small data)")

    if a.depfile:
        lines = []
        for dep in deps:
            text = dep.read_text().replace("\\\n", " ")
            lines.extend(text.split(": ", 1)[1].split())
        a.depfile.write_text(f"{a.out.as_posix()}: " + " ".join(p.replace("\\", "/") for p in lines) + "\n")


if __name__ == "__main__":
    main()
