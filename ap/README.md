# Archipelago mod on the decomp (branch `ap-mod`)

The TTYD Archipelago mod (TTYDAP) patches area RELs at run time from per-area "subrels" that hold
copies of the scripts they change. On this branch those changes are made in the area's source
instead, so the area REL is rebuilt with them and the subrel shrinks or goes away.

**Read `GUIDELINES.md` first** (2026-11-26): the DOL and RELs may shift, and every mod REL
(subrels, init, aplink) is to be eliminated. The append-only rules below describe how phase 1 was
built; they are no longer requirements.

Status (2026-11-28): no mod RELs except the unit packs. All 26 area subrels are gone (their changes
are in the area sources: scripts and C, the AP-only C in `rels/<area>/src/<area>_ap*.c`). The mod itself
is C in the decomp (`src/ap/*.c`, `include/ap/*.h`; `archive/PLAN-mod-port.md`), compiled by mwcc with `AP_MOD`
and linked into main.dol like any DOL source: no GCC, no C++, nothing built from TTYDAP `rel/` (the
archive copy in `ap-proto/rel` is a read-only reference). The game's functions call the AP code
directly (`#ifdef AP_MOD` blocks, "AP:" comments); where the AP code wraps a game function's whole body
(calls it with other arguments, several times, or not at all), the body is `<name>_vanilla` in AP builds
and the game's name is the AP's. main.dol's sections move (the layout is free; `.init` stays at file
offset 0x100). What the AP code writes at boot is game data, not code: the item table's names, prices and
seed-dependent BP/FP costs, the music shuffle. Those writes go through symbols, so they follow the layout.
Area RELs import DOL names a vanilla REL doesn't: those are in `ap/dol_force_active.txt`, or the link drops
them (dtk then fails on the REL). US, EU and JP are built (`ship.py --version`).

## Building

```sh
python configure.py --version G8ME01 --ap     # the AP build (implies --non-matching); ship.py runs this
ninja
```

`--non-matching` skips the hash check (the modded RELs no longer match); every file the mod has not
touched must still match `config/G8ME01/build.sha1`:

```sh
while read h f; do [ "$(sha1sum "$f" | cut -d' ' -f1)" = "$h" ] || echo "DIFF $f"; done < config/G8ME01/build.sha1
```

Keep a vanilla build in `build/ap_baseline/` (`<area>.plf`, `<area>.rel` from a matching build);
the tools compare against it.

## The AP build (`--ap`)

`configure.py --ap` defines `AP_MOD` for every source, adds `src/ap/*.c` to main.dol and the areas'
`<area>_ap*.c` to their RELs, leaves the unit objects to the unit packs (`ap/area_units*.json`), builds the
split areas' second RELs (`ap/rel_splits.json`) and links main.dol with `ldscript_ap.lcf`
(`ap/tools/ap_ldscript.py`: dtk's script plus `ap/dol_force_active.txt`; with `--ap-strip`, only the roots
in `ap/dol_roots.txt` stay forced).

**To build and ship, run `python ap/tools/ship.py`.** It rebuilds everything every time (unit tables,
main.dol and every REL, the area unit lists, the unit packs against that main.dol) and
regenerates all the apworld data from that build (main.dol and REL patches, `data/units`,
`dol_symbols.json`, `json/locations.json` from `ap/item_anchors.json`), then checks it. Layouts shift
with every change and REL/pack relocations into main.dol are absolute, so no step is skipped or reused
from an earlier build. The steps are listed in its docstring (`python ap/tools/ship.py --help`).

The append-only layout of phase 1 (`archive/PLAN-mod-in-dol.md`: one extra `.ap` section for the GCC object,
absolute aliases for the decomp's statics, `layoutcheck.py`, `dol_tail.py` moving the new section to the
end of the file) is gone with the GCC object (`archive/PLAN-mod-port.md` phase 9). `dol_tail.py` now only checks that
`.init` is still first at file offset 0x100 and keeps dtk's DOL.

## Tools (`ap/tools`)

| Tool | What it does |
|---|---|
| `ship.py` | The whole build and the apworld data from it, every step every time, then checks (see above). |
| `apversion.py` | The game version every tool builds for (`AP_VERSION`, set by ship.py; US by default). |
| `ap_ldscript.py` | Linker script for `--ap` builds: dtk's, with `ap/dol_force_active.txt` (and `--ap-strip`'s roots) in FORCEACTIVE. |
| `dol_roots.py` | `ap/dol_roots.txt`: the DOL symbols an `--ap-strip` link must keep (what the RELs, unit packs and apworld use). |
| `dol_tail.py` | Keeps `.init` first at file offset 0x100 (Rom.py writes the low-memory block by offset); phase 1: new sections at the end of the file. |
| `dol_symbols.py` | The apworld's `data/dol_symbols.json` (addresses for Rom.py and the client). |
| `unit_packs.py` | The unit packs (one REL per unit family and area variant), the mod's stub table and `include/ap/unit_stubs.h` (`PLAN-unit-packs.md`). |
| `area_units.py` | `ap/area_units.json`: the unit objects each area REL leaves out (`tools/project.py`); battles load them from unit packs. |
| `split_rel.py` | The second REL of a split area (`ap/rel_splits.json`: gor_02/gor_03 in `gor2.rel`), linked like the unit packs; ninja runs it. `seq_mapchange.c` `getAreaName` loads it for those maps. |
| `split_text.py` | Splits an object's `.text` into one section per function, so mwld can dead-strip function by function. |
| `rel_buffer.py` | Sizes the area-REL buffer (and the default heap) from the build's largest area REL: `include/ap/rel_buffer.h`. |
| `item_anchors.py` | The AP world's item locations as object + word anchors (`ap/item_anchors.json`); `resolve` writes the build's offsets and expected words into `json/locations.json` (run after every shipped build), `create` makes anchors from checked offsets. |
| `evtdis.py` | Disassembles event scripts from a PLF, with word indexes (statics as `<unit>:<name>`). |
| `srcedit.py` | Library for script edits in the sources: by script, by US word index (`WordEdits`), forward-declaration sizes. |
| `fix_sizes.py` | Updates the forward-declared sizes of scripts edited by hand. |
| `us_edit.py` | Hand edits to a script's US-build lines, in order. |
| `layoutcheck.py` | Phase 1 (append-only layout): checks that main.dol keeps every vanilla address and byte. No longer applies. |

The porting tools that read the TTYDAP archive (port_subrel, verify_area, verify_port, lstmap, modevt,
subrel_prune, area_groups, patch_site, deadcode, dis.sh, patchview, subrel_unroll, remap_offsets) were
deleted once the port was done (`archive/PLAN-mod-port.md`, cleanup).

## History: the subrel port

All 26 area subrels were ported into the area sources (2026-11) with scripted tools that compared the
build against the archive's subrels (`archive/PLAN-mod-port.md`, `GUIDELINES.md`); those tools were deleted
after the port. An area's AP-only C is in `rels/<area>/src/<area>_ap.c` (declared in
`rels/<area>/include/<area>_ap.h`, compiled with the area's flags and `AP_MOD`, linked into its REL;
rerun configure.py after adding one); its battle groups for the randomizers are a `const ApAreaGroups`
table in its battle database that its `_prolog` applies (`ap_apply_area_groups`). Settings that decide a
script's path at run time are a native that decides (`// dispatch: A | B`) or a script IF on
`ap_evt_get_setting` (offsets in `include/ap/ap.h`).
