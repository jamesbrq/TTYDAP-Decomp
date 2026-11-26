#!/usr/bin/env python3
"""Update the forward declarations' sizes of scripts edited by hand.

    python ap/tools/fix_sizes.py <file.c> <script> [<script> ...]
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import srcedit as E  # noqa: E402

src = E.Src(Path(sys.argv[1]))
for name in sys.argv[2:]:
    n = E.count_words(src.get(name))
    src.set_size(name, n)
    print(f"{name}: {n} words")
src.save()
