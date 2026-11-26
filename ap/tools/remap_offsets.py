#!/usr/bin/env python3
"""Move the AP world's file offsets into an area REL from the vanilla build to the modded build.

worlds/ttyd/json/locations.json gives, per location, file offsets into files/rel/<area>.rel where
the patcher writes item ids. When the REL is rebuilt from modified source those words move. For
each offset this finds the object (script, table) that holds it in the vanilla build and the same
word in the modded build:

  * if the object kept its size, at the same distance from its start;
  * if the object was rewritten (a ported script), at the command with the same opcode and the same
    arguments as in vanilla (it must be unique), same argument slot;

and checks that the 4 bytes at the new place equal the vanilla ones (the vanilla item id).

    python ap/tools/remap_offsets.py gor --locations <locations.json> [-o <out.json>]
"""

from __future__ import annotations

import argparse
import io
import json
import re
import struct
import sys
from contextlib import redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import evtdis  # noqa: E402
import lstmap  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]


def rel_sections(rel: bytes) -> list[tuple[int, int]]:
    """[(file offset, size)] per REL section index (offset 0 for bss/empty)."""
    num, table = struct.unpack_from(">II", rel, 0x0C)
    out = []
    for i in range(num):
        off, size = struct.unpack_from(">II", rel, table + 8 * i)
        out.append((off & ~1, size))
    return out


def to_section(secs, file_off: int) -> tuple[int, int]:
    for i, (off, size) in enumerate(secs):
        if off and off <= file_off < off + size:
            return i, file_off - off
    raise ValueError(f"file offset 0x{file_off:X} is in no section")


def containing(syms: dict[str, tuple[int, int, int]], sec: int, off: int):
    best = None
    for name, (sh, o, size) in syms.items():
        if sh == sec and o <= off < o + max(size, 1) and (best is None or size < best[1][2]):
            best = (name, (sh, o, size))
    return best


def commands(plf: evtdis.Plf, sym) -> list[tuple[int, str, list[str]]]:
    buf = io.StringIO()
    with redirect_stdout(buf):
        evtdis.disasm(plf, sym[0], sym[1], sym[2], out=buf)
    out = []
    for line in buf.getvalue().splitlines():
        m = re.match(r"\s*\[\s*(\d+)\]\s*(\w+)\((.*)\)$", line)
        if m:
            out.append((int(m[1]), m[2], m[3]))
    return out


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("area")
    ap.add_argument("--locations", type=Path, required=True)
    ap.add_argument("--modded-dir", type=Path, default=ROOT / "build/G8ME01")
    ap.add_argument("-o", "--out", type=Path)
    a = ap.parse_args()

    vrel = (ROOT / f"build/ap_baseline/{a.area}.rel").read_bytes()
    mrel = (a.modded_dir / a.area / f"{a.area}.rel").read_bytes()
    vplf_p, mplf_p = ROOT / f"build/ap_baseline/{a.area}.plf", a.modded_dir / a.area / f"{a.area}.plf"
    vplf, mplf = evtdis.Plf(vplf_p), evtdis.Plf(mplf_p)
    _, vsyms = lstmap.plf_symbols(vplf_p)
    _, msyms = lstmap.plf_symbols(mplf_p)
    vsec, msec = rel_sections(vrel), rel_sections(mrel)

    locs = json.loads(a.locations.read_text(encoding="utf-8"))
    moved = same = 0
    failures = []
    for loc in locs:
        if loc.get("rel") != a.area or not loc.get("offsets"):
            continue
        new_offs = []
        for text in loc["offsets"]:
            fo = int(text, 16)
            sec, so = to_section(vsec, fo)
            hit = containing(vsyms, sec, so)
            if hit is None:
                failures.append(f"{loc['name']}: 0x{fo:X} is in no named object")
                new_offs.append(text)
                continue
            name, (sh, o, size) = hit
            m = msyms.get(name)
            if m is None:
                failures.append(f"{loc['name']}: {name} is gone in the modded build")
                new_offs.append(text)
                continue
            delta = so - o
            if m[2] == size:
                new_so = m[1] + delta
            else:
                # rewritten object: find the vanilla command again
                vcmds = commands(vplf, (sh, o, size))
                ci = max(i for i, c in enumerate(vcmds) if c[0] * 4 <= delta)
                w, op, args = vcmds[ci]
                k = delta // 4 - w
                mcmds = commands(mplf, m)
                cands = [c for c in mcmds if c[1] == op and c[2] == args]
                if not cands:
                    # edited command (e.g. the function of a CALL renamed): accept the same position
                    # when the script is unchanged up to there (same opcodes, same word indexes)
                    if ci < len(mcmds) and all(x[:2] == y[:2] for x, y in zip(vcmds[: ci + 1], mcmds[: ci + 1])):
                        cands = [mcmds[ci]]
                if len(cands) != 1:
                    failures.append(f"{loc['name']}: {name}+0x{delta:X} ({op}({args})) found {len(cands)} times")
                    new_offs.append(text)
                    continue
                new_so = m[1] + (cands[0][0] + k) * 4 + delta % 4
            new_fo = msec[sec][0] + new_so
            if vrel[fo : fo + 4] != mrel[new_fo : new_fo + 4]:
                failures.append(f"{loc['name']}: bytes differ at the new place 0x{new_fo:X}")
                new_offs.append(text)
                continue
            new_offs.append(f"0x{new_fo:X}")
            if new_fo == fo:
                same += 1
            else:
                moved += 1
        loc["offsets"] = new_offs
    print(f"{a.area}: {moved} offsets moved, {same} unchanged, {len(failures)} failed")
    for f in failures:
        print(f"  {f}")
    if a.out:
        a.out.write_text(json.dumps(locs, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
