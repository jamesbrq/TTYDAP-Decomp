#!/usr/bin/env python3
"""Link main.dol for an --ap-mod build, and again if the mod's aliases moved (ap_ldscript.py).

The first link uses ldscript_ap.lcf, whose alias values come from the vanilla MarioSt.elf. If the
linked ELF puts any aliased symbol elsewhere (the DOL's layout changed: dead-stripping, other
edits), the aliases are rewritten from that ELF and the DOL is linked again. Aliases are absolute
symbols and take no space, so the second link has the same layout; it's checked anyway.

    python ap/tools/ap_relink.py <dtk ldscript.lcf> <ap_mod.o> <ttyd.us.lst> <ldscript_ap.lcf> -- <mwld command>
"""

from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import ap_ldscript  # noqa: E402


def lcf_values(lcf: Path) -> dict[str, int]:
    text = lcf.read_text(encoding="utf-8")
    block = text[text.index(ap_ldscript.ALIAS_MARK):]
    return {m[1]: int(m[2], 16) for m in re.finditer(r"^\s*(\S+) = 0x([0-9A-Fa-f]{8});", block, re.M)}


def run(cmd: list[str]) -> None:
    r = subprocess.run(cmd)
    if r.returncode:
        sys.exit(r.returncode)


def main() -> None:
    sep = sys.argv.index("--")
    dtk_lcf, obj, lst, lcf = map(Path, sys.argv[1:sep])
    cmd = sys.argv[sep + 1:]
    out = Path(cmd[cmd.index("-o") + 1])
    rsp = next(Path(a[1:]) for a in cmd if a.startswith("@"))
    objects = [Path(x) for x in rsp.read_text(encoding="utf-8").split()]

    run(cmd)
    expected = lcf_values(lcf)
    values, missing = ap_ldscript.alias_values(obj, lst, objects, out)
    if missing:
        sys.exit(f"ap_relink: unresolved after the link: {missing[:10]}")
    if values == expected:
        return
    moved = sorted(n for n in values if values[n] != expected.get(n))
    print(f"ap_relink: {len(moved)} aliases moved (e.g. {moved[:3]}), linking again")
    lcf2 = lcf.with_name(lcf.stem + "_relinked.lcf")
    lcf2.write_text(ap_ldscript.replace_aliases(lcf.read_text(encoding="utf-8"), values), encoding="utf-8")
    cmd2 = [str(lcf2) if a == str(lcf) else a for a in cmd]
    run(cmd2)
    again, _ = ap_ldscript.alias_values(obj, lst, objects, out)
    if again != values:
        sys.exit("ap_relink: the second link moved symbols again")


if __name__ == "__main__":
    main()
