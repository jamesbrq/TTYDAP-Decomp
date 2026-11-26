#!/usr/bin/env python3
"""Hand edits to a script's US-build lines: each (pattern, replacement) applies to the next active line
(in order) that contains the pattern. Lines in inactive #if arms are left alone.

    from us_edit import edit_script
    edit_script(path, "script_name", [("GSW_STORY_PROGRESS, STG1_X", "GSW(1711), 8"), ...], note)
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import srcedit as E  # noqa: E402


def edit_script(path, name: str, edits, note: str = "") -> None:
    path = Path(path)
    text = path.read_text(encoding="utf-8")
    for opener in (f"static EVT_BEGIN({name})", f"EVT_BEGIN({name})"):
        if opener in text:
            break
    a = text.index(opener)
    b = text.index("EVT_END()", a)
    lines = text[a:b].split("\n")
    keep = set(E.resolve_us_lines(lines))
    pos = 0
    for old, new in edits:
        for k in range(pos, len(lines)):
            if k in keep and old in lines[k]:
                lines[k] = lines[k].replace(old, new, 1) + (f" // AP: {note}" if note and "// AP" not in lines[k] else "")
                pos = k + 1
                break
        else:
            raise ValueError(f"{name}: no active line with {old!r} after line {pos}")
    path.write_text(text[:a] + "\n".join(lines) + text[b:], encoding="utf-8")
