#!/usr/bin/env python3
"""Check a ported area against the mod's compiled subrel.

For one Apply*Patches() function of a subrel it rebuilds what the mod does at run time and compares
it, command by command, with the modded decomp build:

  * index patches  `sym[N] = v;`   the patched command in the modded script has the same opcode, the
                                   new value at that argument, and the vanilla value everywhere else;
  * write patches  `writePatch(&sym[N], src, ...)`   the commands of the modded script from the
                                   command at word N on equal the mod's script `src` (a *_hook that
                                   only calls a child script is followed into that child);

Values are compared as the disassembler prints them, with the mod's lst names mapped to decomp
names. Patches listed with --skip are reported as not checked.

    python ap/tools/verify_port.py gor 9 rels/gor/... (see --help)
"""

from __future__ import annotations

import argparse
import io
import re
import sys
from contextlib import redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import evtdis  # noqa: E402
import lstmap  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
LST = Path("H:/GhidraProjects/TTYDAP/TTYDAP/rel/include/ttyd.us.lst")


def listing(plf: evtdis.Plf, sym: tuple) -> list[tuple[int, str, list[str]]]:
    """[(word index, opcode name, [arg texts])] for a script."""
    buf = io.StringIO()
    with redirect_stdout(buf):
        evtdis.disasm(plf, sym[0], sym[1], sym[2], out=buf)
    out = []
    for line in buf.getvalue().splitlines():
        m = re.match(r"\s*\[\s*(\d+)\]\s*(\w+)\((.*)\)$", line)
        if m:
            args = [a.strip() for a in re.split(r",\s(?=(?:[^\"]*\"[^\"]*\")*[^\"]*$)", m[3])] if m[3] else []
            out.append((int(m[1]), m[2], args))
    return out


def norm(arg: str, names: dict[str, str]) -> str:
    arg = arg.lstrip("&")
    arg = re.sub(r"^_ZL\d+", "", arg)  # C++ internal-linkage mangling of the mod's statics
    arg = arg.split(":")[-1]
    return names.get(arg, arg)


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("area")
    ap.add_argument("module", type=lambda x: int(x, 16), help="module id (hex, as in the lst)")
    ap.add_argument("mod_cpp", type=Path, help="subrel source with the Apply function")
    ap.add_argument("function")
    ap.add_argument("--subrel-elf", type=Path, required=True)
    ap.add_argument("--modded", type=Path, required=True, help="modded decomp PLF")
    ap.add_argument("--skip", nargs="*", default=[], help="sym[N] patches checked by hand")
    ap.add_argument("--rename", nargs="*", default=[], help="mod=decomp names for hand-renamed scripts")
    ap.add_argument("--pair", nargs="*", default=[], help="mod_script=decomp_script: compare whole scripts")
    a = ap.parse_args()

    vanilla_path = ROOT / f"build/ap_baseline/{a.area}.plf"
    van, mod, sub = evtdis.Plf(vanilla_path), evtdis.Plf(a.modded), evtdis.Plf(a.subrel_elf)
    link = lstmap.link(LST, a.module, vanilla_path)
    names = {k: v.split(":")[-1] for k, v in link.items()}
    for r in a.rename:
        k, v = r.split("=")
        names[k] = v
    _, vq = lstmap.plf_symbols(vanilla_path)
    _, mq = lstmap.plf_symbols(a.modded)
    sub_syms = {re.sub(r"^_ZL\d+", "", s[3]): s for s in sub.syms}

    src = a.mod_cpp.read_text(encoding="utf-8")
    body = re.search(rf"void {a.function}\(\)\s*\{{(.*?)\n\}}", src, re.S)[1]
    index, writes = [], []
    for line in body.splitlines():
        t = line.strip()
        m = re.match(r"(\w+)\[(\d+)\]\s*=\s*(.+);", t)
        if m:
            index.append((m[1], int(m[2]), m[3]))
        m = re.match(r"patch::writePatch\(&(\w+)\[(\d+)\],\s*(\w+),", t)
        if m:
            writes.append((m[1], int(m[2]), m[3]))

    def lists(sym: str):
        q = link[sym]
        return listing(van, (*vq[q][:2], vq[q][2])), listing(mod, (*mq[q][:2], mq[q][2]))

    # Expected value text of an index patch, as evtdis prints it
    def expect(expr: str) -> str | None:
        m = re.fullmatch(r"(GSWF?|GSW|LW|GW|GF|LSWF?|UW|UF)\((\d+)\)", expr)
        if m:
            return f"{m[1]}({m[2]})"
        if re.fullmatch(r"-?\d+", expr):
            return expr
        m = re.fullmatch(r'PTR\(("[^"]*")\)', expr)
        if m:
            return m[1]
        m = re.fullmatch(r"EVT_HELPER_OP\(&(\w+)\)", expr)
        if m:
            return names.get(m[1], m[1])
        return None

    ok = bad = skipped = 0
    # replaced word ranges per script: vanilla word -> command ordinal changes after them
    by_sym: dict[str, list] = {}
    for sym, idx, v in index:
        by_sym.setdefault(sym, []).append(("i", idx, v))
    for sym, idx, s in writes:
        by_sym.setdefault(sym, []).append(("w", idx, s))

    for sym, patches in by_sym.items():
        vl, ml = lists(sym)
        vstart = {w: i for i, (w, _, _) in enumerate(vl)}
        cut = min((idx for k, idx, _ in patches if k == "w"), default=None)
        # commands before the first write patch keep their ordinal; index patches after it are
        # matched by searching for the vanilla command shape (opcode + unpatched args)
        for kind, idx, val in sorted(patches, key=lambda p: p[1]):
            tag = f"{sym}[{idx}]"
            if tag in a.skip:
                skipped += 1
                continue
            if kind == "i":
                ci = max(i for i, (w, _, _) in enumerate(vl) if w <= idx)
                w0, op, vargs = vl[ci]
                k = idx - w0 - 1
                exp = expect(val)
                want = [norm(x, names) for x in vargs]
                if exp is None or k < 0:
                    print(f"?  {tag}: cannot check {val}")
                    skipped += 1
                    continue
                want[k] = exp
                # all index patches on the same command
                for kind2, idx2, val2 in patches:
                    if kind2 == "i" and w0 < idx2 < w0 + 1 + len(vargs) and idx2 != idx and expect(val2):
                        want[idx2 - w0 - 1] = expect(val2)
                if cut is None or idx < cut:
                    cands = [ml[ci]] if ci < len(ml) else []
                else:
                    cands = [c for c in ml if c[1] == op]
                hit = any(c[1] == op and [norm(x, names) for x in c[2]] == want for c in cands)
                if hit:
                    ok += 1
                else:
                    bad += 1
                    print(f"X  {tag}: want {op}({', '.join(want)})")
                    for c in cands[:3]:
                        print(f"     have {c[1]}({', '.join(norm(x, names) for x in c[2])})")
            else:
                s = val
                if s not in sub_syms:
                    print(f"?  {tag}: no {s} in the subrel")
                    skipped += 1
                    continue
                sl = listing(sub, sub_syms[s][:3])
                # follow a pure hook (RUN_CHILD_EVT x; END_EVT) into x
                if len(sl) >= 2 and sl[0][1] == "RUN_CHILD_EVT" and sl[1][1] == "END_EVT":
                    child = norm(sl[0][2][0], {})
                    if child in sub_syms:
                        sl = listing(sub, sub_syms[child][:3])
                sl = [c for c in sl if c[1] != "END_SCRIPT"]
                ci = vstart.get(idx)
                if ci is None:
                    print(f"X  {tag}: word {idx} is not a vanilla command boundary")
                    bad += 1
                    continue
                got = ml[ci : ci + len(sl)]
                same = len(got) == len(sl) and all(
                    g[1] == e[1] and [norm(x, names) for x in g[2]] == [norm(x, names) for x in e[2]]
                    for g, e in zip(got, sl)
                )
                if same:
                    ok += 1
                else:
                    bad += 1
                    print(f"X  {tag}: commands from word {idx} differ from {s}")
                    for g, e in zip(got, sl):
                        gt = f"{g[1]}({', '.join(norm(x, names) for x in g[2])})"
                        et = f"{e[1]}({', '.join(norm(x, names) for x in e[2])})"
                        if gt != et:
                            print(f"     mod  {et}\n     port {gt}")
                            break
    def text(c, ns):
        return f"{c[1]}({', '.join(norm(x, ns) for x in c[2])})"

    for pair in a.pair:
        ms, ds = pair.split("=")
        dq = next(k for k in mq if k.split(":")[-1] == ds)
        st = [text(c, names) for c in listing(sub, sub_syms[ms][:3]) if c[1] != "END_SCRIPT"]
        dt = [text(c, names) for c in listing(mod, mq[dq]) if c[1] != "END_SCRIPT"]
        if st == dt:
            ok += 1
        else:
            bad += 1
            print(f"X  {ms} vs {ds}")
            for x, y in zip(st, dt):
                if x != y:
                    print(f"     mod  {x}\n     port {y}")
                    break
    print(f"\n{ok} patches match, {bad} differ, {skipped} not checked here")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
