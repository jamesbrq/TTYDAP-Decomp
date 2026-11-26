#!/usr/bin/env python3
"""Remove what a subrel no longer uses after port_subrel.py moved its patches into the decomp.

In each subrel's sources (TTYDAP rel/subrels/<area>/source/*.cpp), repeatedly removes
  * EVT_BEGIN(x) ... EVT_END() / EVT_PATCH_END() blocks,
  * `const char x[] = "...";` strings,
  * `extern int32_t x[];` declarations
whose name nothing else in the subrel's sources refers to (comments don't count). A comment line
directly above a removed block goes with it.

    python ap/tools/subrel_prune.py <area>... [--mod <TTYDAP rel>] [--apply]
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

BLOCK = re.compile(r"^(?:static\s+)?EVT_BEGIN\((\w+)\)\n.*?^EVT_(?:PATCH_)?END\(\)\n", re.S | re.M)
STRING = re.compile(r'^(?:static\s+)?const\s+char\s+(\w+)\s*\[\]\s*=\s*"(?:[^"\\\n]|\\.)*"\s*;[^\n]*\n', re.M)
EXTERN = re.compile(r"^extern\s+(?:const\s+)?int32_t\s+(\w+)\s*\[\]\s*;[^\n]*\n", re.M)


def code_only(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", lambda m: " " * len(m[0]), text, flags=re.S)
    return re.sub(r"//[^\n]*", lambda m: " " * len(m[0]), text)


def prune(files: dict[Path, str]) -> tuple[dict[Path, str], list[str]]:
    removed = []
    while True:
        code = {p: code_only(t) for p, t in files.items()}
        changed = False
        for p in list(files):
            t = files[p]
            spans = []
            for rx in (BLOCK, STRING, EXTERN):
                for m in rx.finditer(code[p]):
                    name = m[1]
                    uses = sum(len(re.findall(rf"\b{re.escape(name)}\b", c)) for c in code.values())
                    if uses == 1:  # only its own definition
                        spans.append((m.start(), m.end(), name))
            if not spans:
                continue
            for a, b, name in sorted(spans, reverse=True):
                # a comment block right above goes too
                head = t[:a]
                lines = head.split("\n")
                k = len(lines) - 1  # lines[-1] is "" (a starts a line)
                while k > 0 and lines[k - 1].strip().startswith("//") and "clang-format" not in lines[k - 1]:
                    k -= 1
                a2 = len("\n".join(lines[:k])) + (1 if k else 0)
                t = t[:a2] + t[b:]
                removed.append(f"{p.name}: {name}")
            t = re.sub(r"\n{3,}", "\n\n", t)
            files[p] = t
            changed = True
        if not changed:
            return files, removed


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("areas", nargs="+")
    ap.add_argument("--mod", type=Path, default=ROOT.parent / "ap-proto/rel")
    ap.add_argument("--apply", action="store_true")
    a = ap.parse_args()
    for area in a.areas:
        paths = sorted((a.mod / f"subrels/{area}/source").glob("*.cpp"))
        raw = {p: p.read_bytes() for p in paths}
        files = {p: b.replace(b"\r\n", b"\n").decode("utf-8") for p, b in raw.items()}
        new, removed = prune(dict(files))
        print(f"== {area}: {len(removed)} unused definitions")
        if a.apply:
            for p, t in new.items():
                if t != files[p]:
                    out = t.encode("utf-8")
                    if b"\r\n" in raw[p]:
                        out = out.replace(b"\n", b"\r\n")
                    p.write_bytes(out)


if __name__ == "__main__":
    main()
