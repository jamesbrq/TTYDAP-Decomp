#!/usr/bin/env python3
"""Unroll a subrel's `for (int w : {a, b}) sym[w] = v;` loops (and loops over `const int ws[]`
lists) into one patch statement per word, so port_subrel.py can port them.

    python ap/tools/subrel_unroll.py <subrel source.cpp> ...
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from verify_area import expand_loops  # noqa: E402

for p in map(Path, sys.argv[1:]):
    text = p.read_text(encoding="utf-8")
    new = expand_loops(text)
    if new != text:
        p.write_text(new, encoding="utf-8")
        print(f"{p}: unrolled")
