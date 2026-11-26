# Archipelago mod on the decomp (branch `ap-mod`)

The TTYD Archipelago mod (TTYDAP) patches area RELs at run time from per-area "subrels" that hold
copies of the scripts they change. On this branch those changes are made in the area's source
instead, so the area REL is rebuilt with them and the subrel shrinks or goes away.

**Read `GUIDELINES.md` first** (2026-11-26): the DOL and RELs may shift, and every mod REL
(subrels, init, aplink) is to be eliminated. The append-only rules below describe how phase 1 was
built; they are no longer requirements.

Status (2026-11-26): no mod RELs except the unit packs. All 26 area subrels are gone (their changes
are in the area sources: scripts, C, and C++ in `rels/<area>/ap`); init.rel's code runs from main.dol
(TTYDAP `source/init/`, called at boot) and aplink.rel is replaced by pointers las and tou register
in their `_prolog`. The mod's 70 function hooks on DOL code are direct edits (`ap/dol_hooks.txt`,
`ap/tools/dol_hooks.py`), so main.dol's vanilla sections move (the layout is free; `.init` stays at
file offset 0x100). The mod's raw instruction and script patches on DOL code
(init's ApplyMainAssemblyPatches / ApplyMainScriptPatches, gamePatches, MirrorMode, SaveBlock,
SmartHeap) are source edits too ("AP:" comments): the DOL's C calls the mod's helpers by name through
`include/ap/mod.h` (`ap/mod_api.txt`), and owns the tables the mod fills (win_log.c's map markers,
msgdrv.c's 16 message tables). What the mod still writes at boot is game data, not code: the item
table's names, prices and seed-dependent BP/FP costs, the music shuffle, the map marker copies.
Those writes go through symbols, so they follow the layout. The mod's asm stubs for the old patches
are gone; mod functions only C (DOL or area RELs) calls must be `KEEP_FUNC`, or the mod build drops them
(dtk then fails on the REL, or ap_relink on the DOL). The fork is built and tested for the US release only.

## Building

```sh
python configure.py --version G8ME01 --non-matching
ninja
```

`--non-matching` skips the hash check (the modded RELs no longer match); every file the mod has not
touched must still match `config/G8ME01/build.sha1`:

```sh
while read h f; do [ "$(sha1sum "$f" | cut -d' ' -f1)" = "$h" ] || echo "DIFF $f"; done < config/G8ME01/build.sha1
```

Keep a vanilla build in `build/ap_baseline/` (`<area>.plf`, `<area>.rel` from a matching build);
the tools compare against it.

## The mod in main.dol (`--ap-mod`)

The mod (TTYDAP `rel/`, C++23, devkitPPC GCC) can be linked into main.dol instead of shipping as
mod.rel; see `PLAN-mod-in-dol.md`. The layout is append-only: every vanilla symbol, address and
DOL file offset stays the same, and the mod is one extra section (`.ap`) after the vanilla ones.

**To build and ship, run `python ap/tools/ship.py`.** It rebuilds everything every time (unit tables,
the mod object, main.dol and every REL, the area unit lists, the unit packs against that main.dol) and
regenerates all the apworld data from that build (main.dol and REL patches, `data/units`,
`dol_symbols.json`, `json/locations.json` from `ap/item_anchors.json`), then checks it. Layouts shift
with every change and REL/pack relocations into main.dol are absolute, so no step is skipped or reused
from an earlier build. The steps it runs, for reference:

```sh
# 1. TTYDAP rel/: the mod as one object (sections merged into .ap, unused code dropped)
python build_dol_obj.py                          # -> rel/ap_mod.o
# 2. decomp: link it into main.dol and check the layout against a vanilla build
python configure.py --version G8ME01 --ap-mod <TTYDAP>/rel/ap_mod.o
ninja
python ap/tools/layoutcheck.py build/ap_baseline/MarioSt.elf build/G8ME01/MarioSt.elf     build/ap_baseline/MarioSt.dol build/G8ME01/MarioSt.dol
# 3. the lst the subrels link against: the mod's symbols as DOL addresses
python ap/tools/mod_lst.py <TTYDAP>/rel/include/ttyd.us.lst <TTYDAP>/rel/ap_mod.o     build/G8ME01/MarioSt.elf -o <TTYDAP>/rel/build.dol/temp.us.lst     --refs <TTYDAP>/rel/include/generated/ap_dol_refs.inc     --rename snprintf=ap_snprintf vsnprintf=ap_vsnprintf
# 3b. the apworld's symbol table for Rom.py and the client
python ap/tools/dol_symbols.py build/G8ME01/MarioSt.elf <apworld>/data/dol_symbols.keys     -o <apworld>/data/dol_symbols.json
# 4. build every subrel (and subrels/aplink) with MAPFILE=<TTYDAP>/rel/build.dol/temp.us.lst
#    and CPPFLAGS=-DAP_DOL
# (before 1: python ap/tools/unit_packs.py, then copy build/G8ME01/ap_packs/ap_unit_{info,defense,stubs}.inc
#  to <TTYDAP>/rel/include/generated/; it also writes include/ap/unit_stubs.h. After a change to which
#  units an area needs: python ap/tools/area_units.py (ap/area_units.json) and rerun configure.py)
# 5. ship main.dol as a bsdiff4 patch against the US DOL (Rom.py patch_dol)
```

Things that kept the phase-1 layout append-only (checked by `layoutcheck.py`; no longer required,
see `GUIDELINES.md`):

* one section only: mwld adds a 12-byte startup-table entry per section at the end of `.init`,
  and the vanilla `.init` has 16 bytes of slack before `.text`;
* the mod keeps its own copies of functions the vanilla link dead-stripped (`snprintf`,
  `vsnprintf`, renamed `ap_*` in the object); using the decomp's would add code mid-`.text`;
* names the decomp keeps static get absolute aliases from the mod's lst (`ap_ldscript.py`);
* `dol_tail.py` writes the new section at the end of the file (dtk puts text sections first).

The mod can't import REL symbols from the DOL: the few it needs (custom*.rel units and events,
las/tou) come from `aplink.rel` (TTYDAP `include/ap_link.h`, `subrels/aplink`).

## Tools (`ap/tools`)

| Tool | What it does |
|---|---|
| `evtdis.py` | Disassembles event scripts from a PLF or the mod's subrel ELF, with word indexes. |
| `dis.sh <area> <module> <lst names>` | `evtdis` on the vanilla build, by the mod's lst names. |
| `patchview.py` | Lists an `Apply*Patches()` function's `script[N] = v` patches next to the vanilla command they hit. |
| `modevt.py` | Converts scripts written with the mod's macros (ttyd-tools) to the decomp's macros, mod names to decomp names. |
| `srcedit.py` | Library for the port: edits by script, by US word index (`WordEdits`), forward-declaration sizes. |
| `verify_port.py` | Compares the modded build with the mod's compiled subrel, patch by patch. |
| `lstmap.py regen` | Rewrites the mod's `ttyd.us.lst` / `temp.us.lst` entries for a rebuilt REL. |
| `ap_ldscript.py` | Linker script for `--ap-mod` builds: the mod's `.ap` section after the vanilla ones, aliases. |
| `layoutcheck.py` | Checks that an `--ap-mod` main.dol keeps every vanilla address and byte (expected changes listed). |
| `dol_tail.py` | Keeps the vanilla DOL file offsets, puts new sections at the end of the file. |
| `mod_lst.py` | The subrels' lst with the mod's symbols as DOL addresses (and every decomp DOL name). |
| `addr2sym.py` | Turns raw main.dol addresses in the mod's sources into `AP_DOL(apdol_<unit>__<symbol>, off)`. |
| `ap_relink.py` | Links main.dol for `--ap-mod`, again if the mod's aliases moved. |
| `dol_symbols.py` | The apworld's `data/dol_symbols.json` (addresses for Rom.py and the client). |
| `deadcode.py` | Which vanilla DOL code/data nothing loaded can reach (sizes per section/object). |
| `unit_packs.py` | The unit packs (one REL per unit family and area variant), the mod's stub table and `include/ap/unit_stubs.h` (`PLAN-unit-packs.md`). |
| `area_units.py` | `ap/area_units.json`: the unit objects each area REL leaves out (`tools/project.py`); battles load them from unit packs. |
| `split_rel.py` | The second REL of a split area (`ap/rel_splits.json`: gor_02/gor_03 in `gor2.rel`), linked like the unit packs; ninja runs it. `seq_mapchange.c` `getAreaName` loads it for those maps. |
| `rel_buffer.py` | Sizes the area-REL buffer (and the default heap) from the build's largest area REL: `include/ap/rel_buffer.h`. |
| `ship.py` | The whole build and the apworld data from it, every step every time, then checks (see above). |
| `item_anchors.py` | The AP world's item locations as object + word anchors (`ap/item_anchors.json`); `resolve` writes the build's offsets and expected words into `json/locations.json` (run after every shipped build), `create` makes anchors from checked offsets. |
| `remap_offsets.py` | Moves the AP world's item offsets (`json/locations.json`) to the rebuilt REL and checks the bytes. |
| `port_subrel.py` | Ports a subrel's script patches (index patches, `writePatch` hooks and the subrel scripts they run) into the area sources; removes the ported statements from the subrel. |
| `verify_area.py` | Checks a ported area against what the subrel did at run time (vanilla + patches from the pre-port subrel ELF), command by command; `--remap` moves `locations.json` offsets through the same alignment. |
| `subrel_prune.py` | Removes the scripts, strings and declarations a subrel no longer uses after the port. |
| `build_area_obj.py` | An area's C++ (`rels/<area>/ap/*.cpp`, GCC with the mod's headers) as one object for the REL link (ninja runs it). |
| `mod_api.py` | `include/ap/mod.h` from `ap/mod_api.txt`: C names (#defines) for the mod's main.dol functions. |
| `area_groups.py` | An area's battle-group tables for the enemy/boss randomizers and the `_prolog` call that applies them. |
| `subrel_unroll.py` | Unrolls a subrel's `for (int w : {...}) sym[w] = v;` loops for the porter. |
| `fix_sizes.py` | Updates the forward-declared sizes of scripts edited by hand. |
| `dol_hooks.py` | The mod's hooks on DOL functions as direct edits (`ap/dol_hooks.txt`): F calls `ap_hook_F` when the mod set it, else the game's body `ap_vanilla_F`; rewrites the mod's `patch::hookFunction` calls to `AP_DOL_HOOK`. |
| `us_edit.py` | Hand edits to a script's US-build lines, in order. |
| `patch_site.py` | Where a mod patch `<lst name or decomp name>[index]` lands: the vanilla split object's instructions around that word (with relocations), to find the C it belongs to. |

## Porting the subrels' script patches (all areas, scripted)

All 26 area subrels went through this (2026-11): 4179 of 5218 patch statements are now in the area
sources; what stays in the subrels is C/asm patches, patches that use the subrel's own natives or
tables, and every patch of a script the subrel still indexes (a script is ported whole or not at
all: leftover `sym[N]` patches and hooks that `GOTO(&sym[N])` index vanilla words the port moves).

1. Keep a copy of the subrel sources and their compiled `<area>.us.elf` (the pre-port state);
   `verify_area.py --preport` reads it.
2. `port_subrel.py <areas> --apply`; `ninja`; only those RELs may change (main.dol stays the same).
3. `verify_area.py <areas>`: every patched script must equal the run-time result, every other data
   symbol must be unchanged. Labels the port adds are ids 100..127 (evtmgr keeps 16 labels per
   script with s8 ids); a hook ending in `EVT_END` ends the script there (its END_SCRIPT word).
4. `subrel_prune.py <areas> --apply`; `lstmap.py regen` each module, starting from the original
   `ttyd.us.lst`; `mod_lst.py`; rebuild every subrel (aplink imports las/tou).
5. `verify_area.py <areas> --remap <vanilla locations.json> <out> [--fallback <remap_offsets.py
   output>]` for the AP world's item offsets (the second "30 Coins" offset is in pik.rel).
6. `ship.py`: bsdiff4 patches against the disc RELs into the apworld's `data/rel_patches/` +
   `index.json` (area -> SHA-1 of the US file), which `Rom.py` `patch_rels` applies, and everything
   else the apworld takes from the build (item offsets from `ap/item_anchors.json` included).

## Removing an area's subrel (phase 2)

What the porter can't express as script words is moved by hand, so the subrel can be deleted:

1. The subrel's own functions go to `rels/<area>/ap/<area>_ap.cpp` (C++, compiled with the mod's
   headers, linked into the area REL) under C names `ap_<area>_X`, declared for the area's C in
   `rels/<area>/include/<area>_ap.h`; the porter maps the subrel's `X` to them. Mod functions in
   main.dol get C names in `ap/mod_api.txt` (`ap/tools/mod_api.py`). Rerun configure.py after adding
   `rels/<area>/ap`.
2. Load-time code: battle groups via `area_groups.py`; anything else becomes a function the area's
   `_prolog` calls.
3. Patches that depended on a seed setting when the area loaded: a native that decides at run time
   (header comment `// dispatch: A | B`, which verify_area accepts where the subrel wrote A or B) or
   a script IF on `ap_evt_get_setting` (offsets in `include/ap/ap.h`).
4. C/asm patches become C edits; hooks the porter can't place are written into the script by hand.
5. `verify_area.py <area>` (after deleting the subrel: every pre-port statement then counts as
   ported). Differences reviewed by hand are listed in `ap/port/<area>.accept` (`-v` prints the
   diff). Then `--remap` for locations.json; offsets that moved into new objects are set by symbol.

## Porting an area by hand, in order

1. Port the `Apply*Patches()` function into the area's source (scripted with `srcedit` + `modevt`;
   index patches and hook scripts are mechanical, C and asm patches are written by hand). Code the
   mod keeps in mod.rel and that the area calls becomes C in the area (see `ap_irai_complete_item_get`)
   or, later, in the DOL; settings are read from the AP block at 0x80003220 (`include/ap/ap.h`).
2. Build, check that only that REL changed, run `verify_port.py` until nothing differs.
3. Remove the ported function from the subrel; `lstmap.py regen` the mod's lst files for that
   module; rebuild the subrel (and anything else that imports the module).
4. `remap_offsets.py` for the AP world's offsets; ship the REL as a bsdiff4 patch against the disc
   file (`Rom.py` `patch_rels`, keyed by the original file's SHA-1).
