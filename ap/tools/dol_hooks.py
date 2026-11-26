#!/usr/bin/env python3
"""The AP mod's hooks on DOL functions as direct edits (ap/dol_hooks.txt).

For each target function F (a decomp DOL function):
  * the game's body is renamed ap_vanilla_F (global, so the mod can call it);
  * F becomes:  if (ap_hook_F != NULL) return ap_hook_F(args); return ap_vanilla_F(args);
    with `ap_hook_F` a function pointer defined next to it (NULL until the mod sets it);
  * in the mod (TTYDAP rel/source), the patch::hookFunction call that hooked F becomes
    AP_DOL_HOOK(F, hook): it sets ap_hook_F and yields ap_vanilla_F for the trampoline
    (include/ap_dol_hooks.h, written here too).

    python ap/tools/dol_hooks.py --mod <TTYDAP rel dir> [--resolve] [--apply]
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import srcedit as E  # noqa: E402
from ap_ldscript import SymbolTable, parse_apdol  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
ELF = ROOT / "build/ap_baseline/MarioSt.elf"
ORIG_LST = ROOT.parent / "TTYDAP/rel/include/ttyd.us.lst"
SRC_DIRS = [ROOT / "src", ROOT / "libs"]


def lst_addresses() -> dict[str, int]:
    out = {}
    for line in ORIG_LST.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.match(r"^([0-9A-Fa-f]{8}):(\S+)$", line.strip())
        if m:
            out[m[2]] = int(m[1], 16)
    return out


def all_sources() -> list[Path]:
    out = []
    for d in SRC_DIRS:
        out += sorted(d.rglob("*.c"))
    return out


def definition_re(name: str):
    # return type ... name(params) {   (one line; MWCC style here)
    return re.compile(rf"^(static\s+)?([A-Za-z_][\w\s\*]*?)\b{re.escape(name)}\s*\(([^;{{}}]*)\)\s*\{{\s*$", re.M)


def find_definition(name: str, unit: str):
    hits = []
    for p in all_sources():
        if unit and p.stem != unit:
            continue
        text = p.read_text(encoding="utf-8", errors="replace")
        if name not in text:
            continue
        lines = text.split("\n")
        active = set(E.resolve_us_lines(lines))
        found = list(definition_re(name).finditer(text))
        # USER_FUNC(name) {  is a definition too
        found += list(re.finditer(rf"^(static\s+)?USER_FUNC\({re.escape(name)}\)\s*\{{\s*$", text, re.M))
        for m in found:
            if text.count("\n", 0, m.start()) in active:
                hits.append((p, m))
    return hits


def resolve(target: str, syms: SymbolTable, lst: dict[str, int]):
    if target.startswith("lst:"):
        addr = lst.get(target[4:])
    elif target.startswith("apdol:"):
        unit, sym = parse_apdol("apdol_" + target[6:])
        addr = syms.by_key.get((unit, sym)) or syms.by_key.get(("", sym))
    else:
        addr = syms.by_key.get(("", target))
    if addr is None:
        return None
    hit = syms.containing(addr)
    if not hit or hit[2] != 0:
        return None
    unit, name, _ = hit
    return name, unit


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mod", type=Path, required=True)
    ap.add_argument("--resolve", action="store_true")
    ap.add_argument("--apply", action="store_true")
    a = ap.parse_args()
    syms = SymbolTable(ELF)
    lst = lst_addresses()
    spec = []
    for raw in (ROOT / "ap/dol_hooks.txt").read_text(encoding="utf-8").splitlines():
        if raw.strip() and not raw.lstrip().startswith("#"):
            target, hook = raw.split()
            spec.append((target, hook))
    resolved = []
    bad = 0
    for target, hook in spec:
        r = resolve(target, syms, lst)
        if r is None:
            print(f"?  {target}: no decomp function")
            bad += 1
            continue
        name, unit = r
        hits = find_definition(name, unit)
        if len(hits) != 1:
            print(f"?  {target} -> {unit}:{name}: {len(hits)} definitions {[str(h[0].relative_to(ROOT)) for h in hits]}")
            bad += 1
            continue
        path, m = hits[0]
        resolved.append((target, hook, name, path, m))
        if a.resolve:
            print(f"   {target:<44} -> {path.relative_to(ROOT)}:{name}  [{m[0].strip()}]")
    if bad or a.resolve or not a.apply:
        print(f"{len(resolved)} resolved, {bad} not")
        if bad:
            sys.exit(1)
        if not a.apply:
            return
    apply(resolved, a.mod)


SIG_SPLIT = re.compile(r",(?![^()]*\))")


def params_of(params: str) -> list[tuple[str, str]]:
    """[(type text, name)] of a C parameter list ('void' -> [])."""
    params = params.strip()
    if params in ("", "void"):
        return []
    out = []
    for p in SIG_SPLIT.split(params):
        p = p.strip()
        fp = re.match(r"(.*)\(\s*\*\s*(\w+)\s*\)\s*\((.*)\)$", p)  # function pointer parameter
        if fp:
            out.append((p, fp[2]))
            continue
        m = re.match(r"(.*?)(\w+)\s*(\[[^\]]*\])?$", p)
        out.append((p, m[2]))
    return out


def apply(resolved, mod: Path) -> None:
    by_file: dict[Path, list] = {}
    for item in resolved:
        by_file.setdefault(item[3], []).append(item)
    decls = []
    for path, items in by_file.items():
        text = path.read_text(encoding="utf-8")
        for target, hook, name, _, m in sorted(items, key=lambda it: -it[4].start()):
            user = None
            if "USER_FUNC(" in m[0]:
                user, m = m, None
            if m:
                static, ret, params = m[1] or "", m[2].strip(), m[3].strip()
            else:
                static, ret, params = user[1] or "", "s32", "EventEntry* event, BOOL isFirstCall"
                m = user
            ps = params_of(params)
            args = ", ".join(n for _, n in ps)
            ptr_params = params if ps else "void"
            # the game's body: ap_vanilla_F, global
            start = m.start()
            if user:
                head = f"USER_FUNC(ap_vanilla_{name}) {{"
            else:
                head = f"{ret} ap_vanilla_{name}({params}) {{"
            body_end = text.index("\n}\n", m.end()) + 3
            body = text[m.end(): body_end]
            ret_kw = "" if ret == "void" else "return "
            wrapper = (
                f"\n/** AP: the mod's hook on {name} (ap/dol_hooks.txt; set by the mod, NULL before). */\n"
                f"{ret} (*ap_hook_{name})({ptr_params}) = NULL;\n\n"
                f"/** AP: the mod's hook when it is set ({hook}), else the game's {name} (ap_vanilla_{name}). */\n"
                f"{static}{ret} {name}({params}) {{\n"
                f"    if (ap_hook_{name} != NULL) {{\n"
                f"        {ret_kw}ap_hook_{name}({args});\n"
                + ("        return;\n" if ret == "void" else "")
                + f"    }}\n"
                f"    {ret_kw}ap_vanilla_{name}({args});\n"
                f"}}\n")
            text = text[:start] + head + body + wrapper + text[body_end:]
            decls.append(name)
            print(f"   {path.relative_to(ROOT)}: {name} -> ap_vanilla_{name} + wrapper ({hook})")
        path.write_text(text, encoding="utf-8")
    # the mod: header + call sites
    h = mod / "include/ap_dol_hooks.h"
    lines = ["// Generated by ttyd-decomp ap/tools/dol_hooks.py: the decomp's hook points for the mod.",
             "// AP_DOL_HOOK(F, hook) sets the decomp's ap_hook_F to the hook and yields ap_vanilla_F (the",
             "// game's F) for the hook's trampoline: what patch::hookFunction(F, hook) did at run time.",
             "#pragma once", "", 'extern "C"', "{"]
    for n in decls:
        lines.append(f"    extern void *ap_hook_{n};")
        lines.append(f"    void ap_vanilla_{n}();")
    lines += ["}", "",
              "#define AP_DOL_HOOK(name, hook) \\",
              "    (ap_hook_##name = reinterpret_cast<void *>(hook), reinterpret_cast<void *>(ap_vanilla_##name))", ""]
    h.write_text("\n".join(lines), encoding="utf-8")
    hooks = {hook: name for _, hook, name, _, _ in resolved}
    done = set()
    for src in sorted((mod / "source").rglob("*.cpp")):
        text = src.read_text(encoding="utf-8")
        changed = False
        pos = 0
        while True:
            i = text.find("patch::hookFunction(", pos)
            if i < 0:
                break
            # the call's arguments
            j = i + len("patch::hookFunction(")
            depth, k = 1, j
            while depth:
                if text[k] == "(":
                    depth += 1
                elif text[k] == ")":
                    depth -= 1
                k += 1
            args = text[j:k - 1]
            parts, d, last = [], 0, 0
            for idx, ch in enumerate(args):
                if ch in "(<":
                    d += 1
                elif ch in ")>":
                    d -= 1
                elif ch == "," and d == 0:
                    parts.append(args[last:idx])
                    last = idx + 1
            parts.append(args[last:])
            hook_arg = parts[-1].strip()
            key = hook_arg.split("::")[-1]
            if key not in hooks:
                print(f"?  {src.name}: {hook_arg} not in ap/dol_hooks.txt")
                pos = k
                continue
            name = hooks[key]
            # LHS of the assignment, for the cast
            st = max(text.rfind(";", 0, i), text.rfind("{", 0, i), text.rfind("}", 0, i)) + 1
            lhs = text[st:i].strip().rstrip("=").strip()
            repl = f"reinterpret_cast<decltype({lhs})>(AP_DOL_HOOK({name}, {hook_arg}))"
            text = text[:i] + repl + text[k:]
            pos = i + len(repl)
            changed = True
            done.add(key)
        if changed:
            if '#include "ap_dol_hooks.h"' not in text:
                first = text.index("#include")
                text = text[:first] + '#include "ap_dol_hooks.h"\n' + text[first:]
            src.write_text(text, encoding="utf-8")
            print(f"   mod {src.relative_to(mod)}")
    missing = set(hooks) - done
    if missing:
        print("?  hooks not found in the mod:", sorted(missing))


if __name__ == "__main__":
    main()
