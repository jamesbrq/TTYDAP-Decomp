"""Source edits for porting mod patches into the decomp.

    from srcedit import Src, WordEdits
    s = Src("rels/gor/src/gor_00.c")
    s.sub("mony_init", "SWITCH(GSW_STORY_PROGRESS)", "SWITCH(GSW(1709))")   # scoped text edit
    w = WordEdits(s, "mony_init"); w.set_arg(1, "GSW(1709)"); w.save()     # by word index
    s.save()

Text edits must match exactly `count` times inside the script, so a stale edit fails loudly.
Word indexes are those of the US build (the mod's script[N] patches), with #if VERSION blocks
resolved for US when counting.
"""

from __future__ import annotations

import re
from pathlib import Path

CRLF = b"\r\n"
NL = "\n"
ROOT = Path(__file__).resolve().parents[2]


class Src:
    def __init__(self, path: str | Path):
        self.path = Path(path)
        raw = self.path.read_bytes()
        self.crlf = CRLF in raw  # keep the checkout's line endings
        self.text = raw.replace(CRLF, b"\n").decode("utf-8")

    def block(self, name: str) -> tuple[int, int]:
        """Span of the script's definition that the US build compiles (a script can be defined
        once per #if VERSION arm)."""
        hits = list(re.finditer(rf"^(?:static )?EVT_BEGIN\({re.escape(name)}\)\n", self.text, re.M))
        if not hits:
            raise KeyError(f"no script {name}")
        if len(hits) > 1:
            active = set(resolve_us_lines(self.text.split(NL)))
            hits = [m for m in hits if self.text.count(NL, 0, m.start()) in active]
            if len(hits) != 1:
                raise KeyError(f"{name}: {len(hits)} definitions active for US")
        m = hits[0]
        end = self.text.index("EVT_END()", m.end())
        return m.start(), end + len("EVT_END()")

    def get(self, name: str) -> str:
        a, b = self.block(name)
        return self.text[a:b]

    def sub(self, name: str, old: str, new: str, count: int = 1) -> None:
        a, b = self.block(name)
        body = self.text[a:b]
        n = body.count(old)
        if n != count:
            raise ValueError(f"{name}: expected {count} x {old!r}, found {n}")
        self.text = self.text[:a] + body.replace(old, new) + self.text[b:]

    def replace_block(self, name: str, new: str) -> None:
        a, b = self.block(name)
        self.text = self.text[:a] + new.strip(NL) + self.text[b:]

    def sub_file(self, old: str, new: str, count: int = 1) -> None:
        n = self.text.count(old)
        if n != count:
            raise ValueError(f"file: expected {count} x {old!r}, found {n}")
        self.text = self.text.replace(old, new)

    def doc_comment(self, name: str) -> tuple[int, int] | None:
        """Span of the /** ... */ comment directly above the script, if any."""
        a, _ = self.block(name)
        head = self.text[:a]
        m = re.search(r"/\*\*(?:[^*]|\*(?!/))*\*/\n$", head)
        return (m.start(), a) if m else None

    def set_doc(self, name: str, doc: str) -> None:
        span = self.doc_comment(name)
        new = f"/** {doc} */\n"
        if span:
            self.text = self.text[: span[0]] + new + self.text[span[1] :]
        else:
            a, _ = self.block(name)
            self.text = self.text[:a] + new + self.text[a:]

    def set_size(self, name: str, words: int) -> None:
        """Set the size of the forward declaration `[static] EvtWord name[N];` that is active for US.

        With per-version declarations (#if VERSION arms, VERSION_PICK) only the US one is rewritten."""
        pat = re.compile(rf"^((?:static |extern )?EvtWord {re.escape(name)})\[[^\]]*\];")
        lines = self.text.split(NL)
        active = set(resolve_us_lines(lines))
        hits = [i for i, l in enumerate(lines) if pat.match(l) and i in active]
        if len(hits) != 1:
            raise ValueError(f"{name}: {len(hits)} US forward declarations")
        lines[hits[0]] = pat.sub(rf"\g<1>[{words}];", lines[hits[0]])
        self.text = NL.join(lines)

    def save(self) -> None:
        data = self.text.encode("utf-8")
        self.path.write_bytes(data.replace(b"\n", CRLF) if self.crlf else data)


def _decomp_argc() -> dict[str, int]:
    """decomp macro name -> argument count (-1: variadic CALL)."""
    text = (ROOT / "include/evt/evt_cmd.h").read_text(encoding="utf-8")
    out = {}
    for m in re.finditer(r"#define (\w+)(\([^)]*\))?\s+EVT_CMD\((\d+|NUMARGS[^,]*\)), OPCODE_\w+\)", text):
        out[m[1]] = -1 if m[3].startswith("NUMARGS") else int(m[3])
    return out


ARGC = _decomp_argc()

# ---- #if VERSION resolution (US) ---------------------------------------------------------

VERSION_US = 3
VERSIONS = {"VERSION_DEMO_US_1": 0, "VERSION_DEMO_JP": 1, "VERSION_JP": 2, "VERSION_US": 3,
            "VERSION_DEMO_US_2": 4, "VERSION_DEMO_EU": 5, "VERSION_EU": 6}


DEFINED = {"__MWERKS__"}  # macros defined when the decomp compiles for US


def _cond(expr: str) -> bool:
    """Evaluate an #if expression for the US build (VERSION comparisons, ||, &&, !, defined())."""
    e = expr.split("//", 1)[0].strip()
    e = re.sub(r"defined\s*\(\s*(\w+)\s*\)", lambda m: "1" if m[1] in DEFINED else "0", e)
    e = re.sub(r"defined\s+(\w+)", lambda m: "1" if m[1] in DEFINED else "0", e)

    def ident(m):
        n = m[0]
        if n == "VERSION":
            return str(VERSION_US)
        if n in VERSIONS:
            return str(VERSIONS[n])
        if re.fullmatch(r"\d+", n):
            return n
        if n in ("NDEBUG", "SDK_REVISION"):
            return "1"  # -D on the command line (configure.py)
        if re.fullmatch(r"[A-Z_][A-Z0-9_]*", n):
            return "0"  # an undefined macro is 0 in #if (VERSION_DEMO_US, DEBUG, ...)
        raise ValueError(f"cannot evaluate #if {expr}")
    e = re.sub(r"\b[A-Za-z_]\w*\b|\b\d+\b", ident, e)
    e = e.replace("&&", " and ").replace("||", " or ")
    e = re.sub(r"!(?!=)", " not ", e)
    if not re.fullmatch(r"[\d\s()<>=!andortn]*", e):
        raise ValueError(f"cannot evaluate #if {expr}")
    return bool(eval(e, {"__builtins__": {}}, {}))


def resolve_us_lines(lines: list[str]) -> list[int]:
    """Indexes of the lines active for the US release (#if VERSION directives themselves dropped)."""
    out: list[int] = []
    stack: list[list[bool]] = []
    for i, line in enumerate(lines):
        st = line.strip()
        if st.startswith("#if "):
            c = _cond(st[4:])
            stack.append([c, c])
            continue
        if st.startswith("#ifdef ") or st.startswith("#ifndef "):
            name = st.split()[1]
            c = (name in DEFINED) == st.startswith("#ifdef ")
            stack.append([c, c])
            continue
        if st.startswith("#elif "):
            taken = stack[-1][1]
            stack[-1][0] = (not taken) and _cond(st[6:])
            stack[-1][1] = taken or stack[-1][0]
            continue
        if st.startswith("#else"):
            stack[-1][0] = not stack[-1][1]
            continue
        if st.startswith("#endif"):
            stack.pop()
            continue
        if all(x for x, _ in stack):
            out.append(i)
    return out


def resolve_us(script: str) -> str:
    lines = script.split(NL)
    return NL.join(lines[i] for i in resolve_us_lines(lines))


# ---- command parsing -----------------------------------------------------------------------


def _split_args(s: str) -> list[str]:
    args, depth, cur, in_str = [], 0, "", False
    for i, c in enumerate(s):
        if in_str:
            cur += c
            if c == '"' and s[i - 1] != "\\":
                in_str = False
            continue
        if c == '"':
            in_str = True
        elif c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        if c == "," and depth == 0:
            args.append(cur)
            cur = ""
        else:
            cur += c
    args.append(cur)
    return args


def _code(line: str) -> str:
    """The line without a trailing // comment (a // inside a string literal is kept)."""
    in_str = False
    for i, c in enumerate(line):
        if c == '"' and (i == 0 or line[i - 1] != "\\"):
            in_str = not in_str
        if not in_str and line.startswith("//", i):
            return line[:i]
    return line


def _depth(s: str) -> int:
    d, in_str = 0, False
    for i, c in enumerate(s):
        if c == '"' and (i == 0 or s[i - 1] != "\\"):
            in_str = not in_str
        elif not in_str:
            d += {"(": 1, ")": -1}.get(c, 0)
    return d


def _commands(script: str):
    """Yield (first line index, first word, word count, macro, args, last line index) per command.

    A command may span several lines (its parentheses are balanced across them)."""
    word = 0
    lines = script.split(NL)
    i = 0
    while i < len(lines):
        first = i
        s = _code(lines[i]).strip()
        i += 1
        if not s or s.startswith(("static EVT_BEGIN", "EVT_BEGIN", "/*", "*", "EVT_END()")):
            continue
        if s.startswith("#"):
            raise ValueError(f"preprocessor line in a resolved script: {s}")
        while _depth(s) > 0 and i < len(lines):
            s += " " + _code(lines[i]).strip()
            i += 1
        m = re.match(r"(\w+)(?:\((.*)\))?$", s)
        if not m or m[1] not in ARGC:
            raise ValueError(f"cannot parse command {s!r}")
        args = _split_args(m[2]) if m[2] is not None and m[2].strip() else []
        n = 1 + (len(args) if ARGC[m[1]] == -1 else ARGC[m[1]])
        yield first, word, n, m[1], args, i - 1
        word += n


def count_words(script: str) -> int:
    """Words in a script (US), END_SCRIPT included."""
    cmds = list(_commands(resolve_us(script)))
    return (cmds[-1][1] + cmds[-1][2] if cmds else 0) + 1


class WordEdits:
    """Edits on one script by US word index. #if VERSION blocks outside the edited lines are kept."""

    def __init__(self, src: Src, name: str):
        self.src, self.name = src, name
        self.lines = src.get(name).split(NL)

    def _active(self) -> tuple[list[int], str]:
        keep = resolve_us_lines(self.lines)
        return keep, NL.join(self.lines[i] for i in keep)

    def text(self) -> str:
        return NL.join(self.lines)

    def us_text(self) -> str:
        return self._active()[1]

    def command_at(self, index: int):
        """(first line, last line, first word, word count, macro, args) of the command holding word index."""
        keep, text = self._active()
        for li, start, n, macro, args, last in _commands(text):
            if start <= index < start + n:
                return keep[li], keep[last], start, n, macro, args
        raise IndexError(f"{self.name}[{index}] is past the end")

    def set_arg(self, index: int, value: str) -> None:
        a, b, start, n, macro, args = self.command_at(index)
        k = index - start - 1
        if k < 0:
            raise ValueError(f"{self.name}[{index}] is the header of {macro}")
        line = self.lines[a]
        indent = line[: len(line) - len(line.lstrip())]
        comments = [self.lines[i][len(_code(self.lines[i])) :].strip() for i in range(a, b + 1)]
        if any(comments[1:]):
            raise ValueError(f"{self.name}[{index}]: comment inside a multi-line {macro}")
        args = [x.strip() for x in args]
        args[k] = value
        self.lines[a : b + 1] = [f"{indent}{macro}({', '.join(args)})" + (f"  {comments[0]}" if comments[0] else "")]

    def replace_range(self, start: int, end: int | None, new_lines: str) -> None:
        """Replace the commands covering US words [start, end) (end None: through the last command)."""
        keep, text = self._active()
        cmds = list(_commands(text))
        first = next((c for c in cmds if c[1] == start), None)
        if first is None:
            raise ValueError(f"{self.name}: word {start} is not a command boundary")
        last = cmds[-1] if end is None else next((c for c in cmds if c[1] + c[2] == end), None)
        if last is None:
            raise ValueError(f"{self.name}: word {end} is not a command boundary")
        a, b = keep[first[0]], keep[last[5]]
        indent = self.lines[a][: len(self.lines[a]) - len(self.lines[a].lstrip())]
        body = [indent + l if l.strip() else l for l in new_lines.strip(NL).split(NL)]
        self.lines[a : b + 1] = body

    def save(self) -> None:
        self.src.replace_block(self.name, self.text())


def body_of(script: str) -> str:
    """Lines between EVT_BEGIN and EVT_END(), dedented by one level."""
    lines = script.strip(NL).split(NL)[1:-1]
    return NL.join(l[4:] if l.startswith("    ") else l for l in lines)
