#!/usr/bin/env python3
"""Replace raw main.dol addresses in the mod's sources with symbol references (include/ap_dol.h).

Every literal 0x80XXXXXX in active US code that points into a DOL section that can move becomes
AP_DOL(apdol_<unit>__<symbol>, <offset>), the containing decomp symbol in the vanilla MarioSt.elf
plus the offset. Not touched:
  * .init (the low-memory AP block, startup code: never moves), the mod's own section, RAM outside
    the DOL;
  * #ifdef TTYD_JP / TTYD_EU arms (other versions' addresses), comments;
  * anonymous compiler symbols (@NNN string literals): reported, converted by hand.
A `constexpr` declaration whose value gets converted becomes `const` (link-time value). Every file
that changes gets #include "ap_dol.h"; generated/ap_dol_refs.inc declares all names in use.

    python ap/tools/addr2sym.py <TTYDAP rel dir> [--dry-run]
"""

from __future__ import annotations

import argparse
import bisect
import re
from pathlib import Path

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[2]
VANILLA = ROOT / "build/ap_baseline/MarioSt.elf"
LIT = re.compile(r"0x(80[0-9A-Fa-f]{6})\b")


class Dol:
    def __init__(self, elf: Path):
        self.secs, self.syms = [], []
        unit = ""
        with open(elf, "rb") as f:
            e = ELFFile(f)
            for s in e.iter_sections():
                if s["sh_addr"] and s["sh_size"]:
                    self.secs.append((s["sh_addr"], s["sh_addr"] + s["sh_size"], s.name))
            for s in e.get_section_by_name(".symtab").iter_symbols():
                if s["st_info"]["type"] == "STT_FILE":
                    unit = Path(s.name).stem
                    continue
                if s.name and s["st_info"]["type"] in ("STT_FUNC", "STT_OBJECT") and s["st_size"]:
                    local = s["st_info"]["bind"] == "STB_LOCAL"
                    self.syms.append((s["st_value"], s["st_size"], s.name, unit if local else ""))
        self.syms.sort()
        self.starts = [x[0] for x in self.syms]

    def section(self, a):
        return next((n for lo, hi, n in self.secs if lo <= a < hi), None)

    def symbol(self, a):
        i = bisect.bisect_right(self.starts, a) - 1
        if i >= 0 and self.syms[i][0] <= a < self.syms[i][0] + self.syms[i][1]:
            return self.syms[i]
        return None


def alias(unit: str, name: str) -> str:
    return f"apdol_{unit}__{name}"


def active_lines(lines: list[str]) -> list[bool]:
    """False for lines in a TTYD_JP/TTYD_EU arm (or the #else of a TTYD_US test)."""
    out, stack = [], []  # stack of (is_version_test, active)
    for line in lines:
        st = line.strip()
        if st.startswith("#if"):
            us = re.search(r"\bTTYD_US\b", st) is not None
            other = re.search(r"\bTTYD_(JP|EU)\b", st) is not None
            stack.append(("v" if (us or other) else "x", not other))
            out.append(True)
            continue
        if st.startswith("#elif"):
            if stack and stack[-1][0] == "v":
                stack[-1] = ("v", re.search(r"\bTTYD_US\b", st) is not None)
            out.append(True)
            continue
        if st.startswith("#else"):
            if stack and stack[-1][0] == "v":
                stack[-1] = ("v", not stack[-1][1])
            out.append(True)
            continue
        if st.startswith("#endif"):
            if stack:
                stack.pop()
            out.append(True)
            continue
        out.append(all(a for _, a in stack))
    return out


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("rel", type=Path)
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()
    dol = Dol(VANILLA)
    files = sorted(list(a.rel.glob("source/**/*.cpp")) + list(a.rel.glob("source/**/*.h"))
                   + list(a.rel.glob("include/**/*.h")) + list(a.rel.glob("subrels/*/source/*.cpp"))
                   + list(a.rel.glob("subrels/*/include/*.h")))
    names: set[str] = set()
    manual = []
    changed = 0
    for path in files:
        if path.name == "ap_dol.h" or "generated" in path.parts:
            continue
        raw = path.read_bytes()
        crlf = b"\r\n" in raw
        text = raw.decode("utf-8")
        lines = text.replace("\r\n", "\n").split("\n")
        act = active_lines(lines)
        in_block = False
        file_changed = False
        for i, line in enumerate(lines):
            if not act[i]:
                continue
            code_end = len(line)
            if in_block:
                if "*/" in line:
                    in_block = False
                continue
            if "/*" in line and "*/" not in line[line.index("/*"):]:
                in_block = True
                code_end = line.index("/*")
            if "//" in line:
                code_end = min(code_end, line.index("//"))
            new, pos, replaced = [], 0, False
            for m in LIT.finditer(line):
                if m.start() >= code_end:
                    break
                addr = int(m[1], 16)
                sec = dol.section(addr)
                if sec is None or sec == ".init" or addr >= 0x80429920:
                    continue
                s = dol.symbol(addr)
                if s is None or s[2].startswith("@"):
                    manual.append(f"{path.relative_to(a.rel)}:{i + 1}: 0x{addr:08X} "
                                  f"({s[2] + ' in ' + s[3] if s else 'no symbol'}): {line.strip()[:100]}")
                    continue
                name = alias(s[3], s[2])
                names.add(name)
                off = addr - s[0]
                new.append(line[pos:m.start()])
                new.append(f"AP_DOL({name}, 0x{off:X})")
                pos = m.end()
                replaced = True
            if replaced:
                new.append(line[pos:])
                out = "".join(new)
                out = re.sub(r"\bconstexpr\b", "const", out, count=1)
                lines[i] = out
                file_changed = True
        if file_changed:
            changed += 1
            body = "\n".join(lines)
            if '#include "ap_dol.h"' not in body:
                incs = [k for k, l in enumerate(lines) if l.startswith("#include")]
                at = incs[-1] + 1 if incs else 0
                lines.insert(at, '#include "ap_dol.h"')
                body = "\n".join(lines)
            if not a.dry_run:
                path.write_bytes((body.replace("\n", "\r\n") if crlf else body).encode("utf-8"))
            print(f"converted {path.relative_to(a.rel)}")
    # every name in use (also ones converted earlier)
    for path in files:
        if "generated" not in path.parts:
            names |= set(re.findall(r"\b(apdol_\w+)", path.read_text(encoding="utf-8", errors="replace")))
    names.discard("apdol_")
    inc = a.rel / "include/generated/ap_dol_refs.inc"
    lines = ["// main.dol symbols the mod/subrels reference by address (ap_dol.h). Generated by ttyd-decomp",
             "// ap/tools/addr2sym.py; resolved at link time by ap_ldscript.py (mod) and mod_lst.py (subrels)."]
    lines += [f"AP_DOL_DECL({n})" for n in sorted(names) if not n.endswith("_")]
    if not a.dry_run:
        inc.parent.mkdir(parents=True, exist_ok=True)
        inc.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{changed} files, {len(names)} symbols; by hand:")
    for m in manual:
        print(f"  {m}")


if __name__ == "__main__":
    main()
