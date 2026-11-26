#!/usr/bin/env python3
"""Split an object's .text into one section per function, so mwld can dead-strip function by function.

mwld strips per section, and MWCC puts all of an object's code into one .text: one live function
keeps every function of its object (and whatever those reference). This rewrites a relocatable ELF
so each sized function (plus any padding after it) is its own section, still named ".text" (mwld
merges them into the output .text in input order). Symbols and relocations are moved into the
new sections; relocations against the .text section symbol are retargeted to the piece their addend
points into.

Only safe when every branch that leaves a function has a relocation: an object with an
assembler-resolved branch into another function is copied unchanged (reported). Objects with no
or one function, or without .text, are copied unchanged too.

    python ap/tools/split_text.py <in.o> <out.o>
    python ap/tools/split_text.py --batch <rsp in> <out dir> <rsp out>   (every object of a link)
"""

from __future__ import annotations

import struct
import sys
from pathlib import Path


SHT_NULL, SHT_PROGBITS, SHT_SYMTAB, SHT_STRTAB, SHT_RELA = 0, 1, 2, 3, 4
# mwld fails on these split (found by linking one split object at a time): OS.o hangs it, the
# MusyX runtime objects give an internal linker error
KEEP_WHOLE = {"OS.o"}
KEEP_WHOLE_DIRS = ("musyx",)
STT_SECTION = 3


class Section:
    def __init__(self, name, type_, flags, addr, link, info, align, entsize, data):
        self.name, self.type, self.flags, self.addr = name, type_, flags, addr
        self.link, self.info, self.align, self.entsize, self.data = link, info, align, entsize, data


def read(path: Path):
    """Sections of a big-endian ELF32 relocatable, from the raw headers."""
    raw = path.read_bytes()
    shoff = struct.unpack_from(">I", raw, 0x20)[0]
    shentsize, shnum, shstrndx = struct.unpack_from(">HHH", raw, 0x2E)
    hdrs = [struct.unpack_from(">IIIIIIIIII", raw, shoff + shentsize * i) for i in range(shnum)]
    strtab = hdrs[shstrndx]
    names = raw[strtab[4]: strtab[4] + strtab[5]]
    secs = []
    for name, type_, flags, addr, off, size, link, info, align, entsize in hdrs:
        nm = names[name: names.index(b"\0", name)].decode()
        s = Section(nm, type_, flags, addr, link, info, align, entsize, raw[off: off + size] if type_ != 8 else b"")
        if type_ == 8:
            s.size = size
        secs.append(s)
    return raw, secs, {"e_shstrndx": shstrndx}


def symbols(sec: Section):
    out = []
    for i in range(len(sec.data) // 16):
        name, value, size, info, other, shndx = struct.unpack_from(">IIIBBH", sec.data, 16 * i)
        out.append([name, value, size, info, other, shndx])
    return out


def relas(sec: Section):
    out = []
    for i in range(len(sec.data) // 12):
        off, info, addend = struct.unpack_from(">IIi", sec.data, 12 * i)
        out.append([off, info >> 8, info & 0xFF, addend])
    return out


def pieces_of(path: Path):
    """(pieces, .text index, symbols, sections) when split() would split this object, else None."""
    raw, secs, header = read(path)
    texts = [i for i, s in enumerate(secs) if s.name == ".text" and s.type == SHT_PROGBITS and s.flags & 4]
    symtab_i = next((i for i, s in enumerate(secs) if s.type == SHT_SYMTAB), None)
    if len(texts) != 1 or symtab_i is None:
        return None
    if path.name in KEEP_WHOLE or any(d in path.parts for d in KEEP_WHOLE_DIRS):
        return None
    comment = next((s for s in secs if s.name == ".comment"), None)
    if comment is None or len(comment.data) != 0x2C + 8 * (len(secs[symtab_i].data) // 16):
        return None
    ti = texts[0]
    syms = symbols(secs[symtab_i])
    starts = sorted({s[1] for s in syms if s[5] == ti and (s[3] & 0xF) == 2 and s[2] > 0})
    if len(starts) < 2:
        return None
    if starts[0] != 0:
        starts = [0] + starts
    n = len(secs[ti].data)
    bounds = starts + [n]
    pieces = [(bounds[k], bounds[k + 1]) for k in range(len(starts)) if bounds[k + 1] > bounds[k]]
    return pieces, ti, syms, secs, symtab_i


def analyze(path: Path):
    """Pieces and edges of one object for the global reachability in --batch.

    Returns (splittable, globals defined in code pieces {name: piece}, statics in code pieces
    {name: piece}, edges [(source piece or None, target)]) where a target is ('g', name) for another
    object's global or ('p', piece) for a piece of this object. Source None: a section that's always
    kept (data, .init, ...) - or the whole object when it isn't split."""
    info = pieces_of(path)
    raw, secs, header = read(path)
    symtab_i = next((i for i, s in enumerate(secs) if s.type == SHT_SYMTAB), None)
    if symtab_i is None:
        return False, {}, {}, []
    syms = symbols(secs[symtab_i])
    strtab = secs[secs[symtab_i].link].data
    sname = lambda s: strtab[s[0]: strtab.index(b"\0", s[0])].decode()  # noqa: E731
    debug = {i for i, s in enumerate(secs) if s.name in (".debug", ".line")}
    if info is None:
        edges = []
        for i, s in enumerate(secs):
            if s.type == SHT_RELA and s.info not in debug:
                for off, symidx, typ, add in relas(s):
                    ts = syms[symidx]
                    if ts[5] == 0 and sname(ts):
                        edges.append((None, ("g", sname(ts))))
        return False, {}, {}, edges
    pieces, ti, syms, secs, symtab_i = info
    n = len(secs[ti].data)
    piece_of = lambda off: next(k for k, (a, b) in enumerate(pieces) if a <= min(off, n - 1) < b)  # noqa: E731
    globals_, statics = {}, {}
    for s in syms:
        if s[5] == ti and sname(s) and (s[3] & 0xF) != STT_SECTION:
            (globals_ if (s[3] >> 4) != 0 else statics)[sname(s)] = piece_of(s[1])
    edges = []
    for i, s in enumerate(secs):
        if s.type != SHT_RELA or s.info in debug:
            continue
        for off, symidx, typ, add in relas(s):
            src = piece_of(off) if s.info == ti else None
            ts = syms[symidx]
            if ts[5] == ti:
                pos = add if (ts[3] & 0xF) == STT_SECTION else ts[1]
                edges.append((src, ("p", piece_of(pos))))
            elif ts[5] == 0 and sname(ts):
                # MWCC also refers to a static defined later in the object through an undefined
                # symbol of the same name; mwld resolves it to that static
                if sname(ts) in statics:
                    edges.append((src, ("p", statics[sname(ts)])))
                else:
                    edges.append((src, ("g", sname(ts))))
    return True, globals_, statics, edges


def split(path: Path, out: Path, drop_pieces: set[int] | None = None) -> str:
    """drop_pieces: indexes of this object's function pieces to leave out (see analyze())."""
    raw, secs, header = read(path)
    texts = [i for i, s in enumerate(secs) if s.name == ".text" and s.type == SHT_PROGBITS and s.flags & 4]
    symtab_i = next((i for i, s in enumerate(secs) if s.type == SHT_SYMTAB), None)
    if len(texts) != 1 or symtab_i is None:
        out.write_bytes(raw)
        return "copied (no single .text)"
    if path.name in KEEP_WHOLE or any(d in path.parts for d in KEEP_WHOLE_DIRS):
        out.write_bytes(raw)
        return "copied (kept whole)"
    comment = next((s for s in secs if s.name == ".comment"), None)
    nsyms = len(secs[symtab_i].data) // 16
    if comment is None or len(comment.data) != 0x2C + 8 * nsyms:
        # another compiler's .comment layout (MusyX): can't be rebuilt, mwld fails without it
        out.write_bytes(raw)
        return "copied (unknown .comment)"
    ti = texts[0]
    text = secs[ti]
    syms = symbols(secs[symtab_i])
    starts = sorted({s[1] for s in syms if s[5] == ti and (s[3] & 0xF) == 2 and s[2] > 0})  # STT_FUNC, sized
    if len(starts) < 2:
        out.write_bytes(raw)
        return "copied (one function)"
    if starts[0] != 0:
        starts = [0] + starts
    bounds = starts + [len(text.data)]
    pieces = [(bounds[k], bounds[k + 1]) for k in range(len(starts)) if bounds[k + 1] > bounds[k]]
    piece_of = lambda off: next(k for k, (a, b) in enumerate(pieces) if a <= off < b)  # noqa: E731

    rela_i = next((i for i, s in enumerate(secs) if s.type == SHT_RELA and s.info == ti), None)
    rel_text = relas(secs[rela_i]) if rela_i is not None else []
    relocated = {r[0] & ~3 for r in rel_text}
    # every branch leaving its function must have a relocation
    for w in range(0, len(text.data) - 3, 4):
        if w in relocated:
            continue
        ins = struct.unpack_from(">I", text.data, w)[0]
        op = ins >> 26
        if op == 18 and not (ins & 2):
            disp = ins & 0x03FFFFFC
            if disp & 0x02000000:
                disp -= 0x04000000
        elif op == 16 and not (ins & 2):
            disp = ins & 0xFFFC
            if disp & 0x8000:
                disp -= 0x10000
        else:
            continue
        target = w + disp
        if not (0 <= target <= len(text.data)) or piece_of(w) != piece_of(min(target, len(text.data) - 1)):
            out.write_bytes(raw)
            return f"copied (unrelocated branch at .text+0x{w:X})"

    dropped: set[int] = set(drop_pieces or ())

    # new section list: pieces replace .text; every .rela that targets .text is split too. Debug
    # info (.debug/.line and their relocations) is dropped: not needed in the DOL, and its
    # references to every function would keep dead pieces alive. MWCC's .comment (a 0x2C-byte
    # header, then 8 bytes per symbol in symbol-table order: mwld reads symbol attributes from it,
    # e.g. that inline functions' local statics are shared) is rebuilt for the new symbol order.
    debug = {i for i, s in enumerate(secs) if s.name in (".debug", ".line")}
    debug |= {i for i, s in enumerate(secs) if s.type == SHT_RELA and s.info in debug}
    new_secs: list[Section] = []
    remap: dict[int, int] = {}
    piece_index: list[int] = []
    for i, s in enumerate(secs):
        if i in debug:
            continue
        if i == ti:
            for k, (a, b) in enumerate(pieces):
                if k in dropped:
                    piece_index.append(None)
                    continue
                align = text.align
                while align > 4 and a % align:
                    align //= 2
                piece_index.append(len(new_secs))
                new_secs.append(Section(".text", SHT_PROGBITS, text.flags, 0, 0, 0, align, 0, text.data[a:b]))
            first = next((x for x in piece_index if x is not None), None)
            if first is not None:  # every function of the object can be unused
                remap[i] = first
        elif i == rela_i:
            continue  # rebuilt below
        else:
            remap[i] = len(new_secs)
            new_secs.append(s)

    def where(shndx, value):
        """(new shndx, new value) for a position in an old section."""
        if shndx == ti:
            k = piece_of(min(value, len(text.data) - 1)) if text.data else 0
            if piece_index[k] is None:
                return None
            return piece_index[k], value - pieces[k][0]
        if 0 < shndx < 0xFF00 and shndx in remap:
            return remap[shndx], value
        return shndx, value

    # symbol table: null, one section symbol per section, then the old non-section symbols
    old_section_sym = {s[5]: idx for idx, s in enumerate(syms) if (s[3] & 0xF) == STT_SECTION}
    new_syms = [[0, 0, 0, 0, 0, 0]]
    comment_src = [0]  # old symbol index whose .comment entry each new symbol gets
    old_of_new = {v: k for k, v in remap.items()}
    text_sec_sym = old_section_sym.get(ti, 0)
    sec_sym = {}
    for n in range(1, len(new_secs)):
        if new_secs[n].type in (SHT_PROGBITS, 8) and new_secs[n].flags & 2:
            sec_sym[n] = len(new_syms)
            new_syms.append([0, 0, 0, STT_SECTION, 0, n])
            old = old_of_new.get(n)
            comment_src.append(old_section_sym.get(old, text_sec_sym) if n not in piece_index else text_sec_sym)
    sym_map = {}
    locals_, globals_ = [], []
    for idx, s in enumerate(syms):
        if idx == 0 or (s[3] & 0xF) == STT_SECTION:
            continue
        if s[5] in debug:
            continue
        w = where(s[5], s[1])
        if w is None:
            continue  # defined in a dropped function
        shndx, value = w
        (locals_ if (s[3] >> 4) == 0 else globals_).append((idx, [s[0], value, s[2], s[3], s[4], shndx]))
    for idx, s in locals_:
        sym_map[idx] = len(new_syms)
        new_syms.append(s)
        comment_src.append(idx)
    first_global = len(new_syms)
    for idx, s in globals_:
        sym_map[idx] = len(new_syms)
        new_syms.append(s)
        comment_src.append(idx)
    for n, s in enumerate(new_secs):
        if s.name == ".comment" and len(s.data) == 0x2C + 8 * len(syms):
            entries = [s.data[0x2C + 8 * i: 0x2C + 8 * i + 8] for i in range(len(syms))]
            s.data = s.data[:0x2C] + b"".join(entries[k] for k in comment_src)

    def retarget(symidx, addend):
        s = syms[symidx]
        if (s[3] & 0xF) == STT_SECTION:
            w = where(s[5], addend)
            if w is None:
                raise ValueError(f"{path}: a relocation into a dropped function")
            shndx, value = w
            if shndx in sec_sym:
                return sec_sym[shndx], value
            return 0, addend
        if symidx not in sym_map:
            raise ValueError(f"{path}: a relocation against a dropped symbol")
        return sym_map[symidx], addend

    def pack_relas(rs):
        return b"".join(struct.pack(">IIi", off, (sym << 8) | typ, add) for off, sym, typ, add in rs)

    # relocations inside the old .text, split per piece
    per_piece: dict[int, list] = {}
    for off, symidx, typ, add in rel_text:
        k = piece_of(off)
        if k in dropped:
            continue
        sym, add2 = retarget(symidx, add)
        per_piece.setdefault(k, []).append([off - pieces[k][0], sym, typ, add2])
    symtab_new = None
    for n, s in enumerate(new_secs):
        if s.type == SHT_SYMTAB:
            symtab_new = n
    rela_secs = []
    for k, rs in sorted(per_piece.items()):
        rela_secs.append(Section(".rela.text", SHT_RELA, 0, 0, symtab_new, piece_index[k], 4, 12, pack_relas(rs)))
    # the other relocation sections: retarget symbols, remap their target section
    for n, s in enumerate(new_secs):
        if s.type == SHT_RELA:
            rs = []
            for off, symidx, typ, add in relas(s):
                sym, add2 = retarget(symidx, add)
                rs.append([off, sym, typ, add2])
            s.data = pack_relas(rs)
            s.info = remap.get(s.info, s.info)
            s.link = symtab_new
    new_secs += rela_secs
    # symtab
    st = new_secs[symtab_new]
    st.data = b"".join(struct.pack(">IIIBBH", *s) for s in new_syms)
    st.info = first_global
    # section names: rebuild .shstrtab
    shstr_i = header["e_shstrndx"]
    shstr_new = remap[shstr_i]
    names = b"\0"
    name_off = []
    for s in new_secs:
        if s.type == SHT_NULL:
            name_off.append(0)
            continue
        name_off.append(len(names))
        names += s.name.encode() + b"\0"
    new_secs[shstr_new].data = names
    # symtab's link to .strtab
    st.link = remap[secs[symtab_i].link]

    # write
    out_b = bytearray(raw[:0x34])
    offsets = []
    for s in new_secs:
        if s.type in (SHT_NULL, 8):
            offsets.append(0)
            continue
        while len(out_b) % max(s.align, 4):
            out_b.append(0)
        offsets.append(len(out_b))
        out_b += s.data
    while len(out_b) % 4:
        out_b.append(0)
    shoff = len(out_b)
    for n, s in enumerate(new_secs):
        size = getattr(s, "size", len(s.data)) if s.type == 8 else len(s.data)
        out_b += struct.pack(">IIIIIIIIII", name_off[n], s.type, s.flags, s.addr, offsets[n], size,
                             s.link, s.info, s.align, s.entsize)
    struct.pack_into(">I", out_b, 0x20, shoff)
    struct.pack_into(">HHH", out_b, 0x2E, 40, len(new_secs), shstr_new)
    out.write_bytes(bytes(out_b))
    return f"split into {len(pieces) - len(dropped)}" + (f", {len(dropped)} dropped" if dropped else "")


def reachability(info: dict, roots_file: Path) -> dict:
    """Pieces nothing can reach, per object. Roots: the names in roots_file (dol_roots.txt: globals,
    and "# static unit:name" lines), every always-kept section and every object that isn't split."""
    defs = {}  # global name -> (object, piece)
    statics = {}  # (unit, name) -> (object, piece)
    for o, (split_ok, g, st, edges) in info.items():
        for name, k in g.items():
            defs[name] = (o, k)
        for name, k in st.items():
            statics[(o.stem, name)] = (o, k)
    live, todo = set(), []

    def mark(node):
        if node not in live:
            live.add(node)
            todo.append(node)

    def follow(o, target):
        if target[0] == "p":
            mark((o, target[1]))
        elif target[1] in defs:
            mark(defs[target[1]])

    for line in roots_file.read_text(encoding="utf-8").splitlines():
        m = line.split("#", 1)
        name = m[0].strip()
        if name and name in defs:
            mark(defs[name])
        elif len(m) > 1 and m[1].strip().startswith("static "):
            key = m[1].strip()[7:].split()[0]
            unit, sym = key.split(":", 1)
            if (unit, sym) in statics:
                mark(statics[(unit, sym)])
    by_src = {}
    for o, (split_ok, g, st, edges) in info.items():
        for src, target in edges:
            if src is None:
                follow(o, target)
            else:
                by_src.setdefault((o, src), []).append(target)
    while todo:
        o, k = todo.pop()
        for target in by_src.get((o, k), ()):
            follow(o, target)
    drops = {}
    for o, (split_ok, g, st, edges) in info.items():
        if not split_ok:
            continue
        pieces = pieces_of(o)[0]
        dead = {k for k in range(len(pieces)) if (o, k) not in live}
        if dead:
            drops[o] = dead
    return drops


def main() -> None:
    if sys.argv[1] == "--batch":
        rsp_in, out_dir, rsp_out = Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4])
        roots_file = Path(sys.argv[6]) if len(sys.argv) > 6 and sys.argv[5] == "--roots" else None
        out_dir.mkdir(parents=True, exist_ok=True)
        objs = [Path(x) for x in rsp_in.read_text(encoding="utf-8").split()]
        info = {o: analyze(o) for o in objs if o.name != "ap_mod.o"}
        drops: dict[Path, set[int]] = {}
        if roots_file:
            drops = reachability(info, roots_file)
        outs, stats, dropped_n = [], {}, 0
        for src in objs:
            if src.name == "ap_mod.o":
                outs.append(str(src))
                continue
            dst = out_dir / (str(src).replace("\\", "/").replace("/", "__"))
            how = split(src, dst, drops.get(src))
            dropped_n += len(drops.get(src, ()))
            kind = how.split(" (")[0].split(" into")[0]
            stats[kind] = stats.get(kind, 0) + 1
            if "unrelocated" in how:
                print(f"split_text: {src}: {how}")
            outs.append(str(dst))
        rsp_out.write_text("\n".join(outs) + "\n", encoding="utf-8")
        print(f"split_text: {stats}, {dropped_n} unused functions dropped")
    else:
        print(split(Path(sys.argv[1]), Path(sys.argv[2])))


if __name__ == "__main__":
    main()
