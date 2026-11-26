# Guidelines for the AP mod on the decomp

Set 2026-11-26. These override the earlier "append-only" and "keep the vanilla layout" rules in
`PLAN-mod-in-dol.md` and `README.md`. Where an older document disagrees, this one wins.

## 1. The layout is free

* **The DOL and the RELs may shift.** Code and data may move, grow and shrink anywhere. No vanilla
  address, size or file offset has to stay the same. A tool's layout check is a diagnostic, not a
  gate.
* **Nothing outside the build holds a fixed address or offset.** Rom.py, the client and the
  apworld's JSON get every DOL address, REL offset and file offset from tables the build writes
  (`data/dol_symbols.json` today, and an equivalent for REL item offsets). A hand-written
  `0x80xxxxxx` or REL offset is a bug.
* **The one fixed contract** is the `.init` low-memory block (AP settings at `0x80003220`, rings at
  `0x80004600`/`0x80004700`, …), shared by the mod, Rom.py and the client. It stays because it's a
  convenient protocol, not because the layout is frozen.
* Workarounds that only exist to keep the layout are no longer required and can be removed when they
  get in the way:
  * the single `.ap` section;
  * the mod's own `ap_snprintf`/`ap_vsnprintf` copies;
  * absolute aliases for decomp statics (make the statics global instead);
  * `dol_tail.py`;
  * the whole-script rule for ported area scripts;
  * remapping item offsets against the vanilla RELs.

## 2. No mod RELs

The goal is that the disc carries only the game's own files, plus the unit packs (6): `main.dol` and the area RELs, rebuilt
by the decomp and shipped as bsdiff4 patches. The mod doesn't load any REL of its own. The remaining
mod RELs are listed here, each with the step that removes it:

| REL | Replaced by |
|---|---|
| `mod.rel`, `custom.rel`, `custom2.rel` | gone already (mod in main.dol, unit packs) |
| the 26 area subrels (`mod/subrels/<area>.rel`) | the area's source in `rels/<area>/src` (done 2026-11-26) |
| `init.rel` (runtime DOL hooks: `OWR.cpp`, `gamePatches.cpp`, `StateManager.cpp`) | done as a first step: its code runs from main.dol at boot (TTYDAP `source/init/`); its 70 function hooks and its raw code/script patches are source edits (`ap/dol_hooks.txt`, "AP:" comments; the DOL's C calls the mod through `include/ap/mod.h`) |
| `aplink.rel` (REL symbols the mod needs: las, tou, units) | done: las and tou set `ap_las17_groups` / `ap_tou_ranking_reset` in `_prolog`, clear them in `_epilog` |
| unit packs (`mod/units/pack*.rel`) | **stay**: the one exception, see 6 |

## 3. Source edits, not runtime patches

* A change to the game is made in the decomp source where the game's code lives: an area's C file,
  or a DOL source file under `#ifdef AP_MOD`. Don't write `script[N] = x` index patches,
  `writePatch` hooks, branch hooks into DOL functions, or asm trampolines.
* The game calls the mod by name, and the mod calls the game by name. Area RELs link against the DOL,
  so area code can call mod functions in `main.dol` directly.
* Mod logic used by one area goes in that area's source. Logic shared between areas, or kept across
  area loads, goes in the mod (`main.dol`).
* Subrel tables and natives move with the scripts that use them, into the area or into the mod.

## 4. Item locations come from the build

* Rom.py writes randomized items at REL offsets. Those offsets come from the build: a symbol (or a
  label inside a script) at each item word, resolved into a table the build writes for the apworld.
  They are not hand-kept byte offsets into one particular REL file.
* That table is `ap/item_anchors.json`: each location's item word as object + word index (statics as
  `<file.c>:<symbol>`; main.dol's fixed AP block by offset), with the word the build must hold there.
  `ap/tools/ship.py` (the one way to build what ships) resolves them into the apworld's
  `json/locations.json` with the expected words every time; it fails if an anchored word changed.
  Rom.py refuses to write over a word that isn't the expected one, so a stale json can't corrupt a
  script (it once wrote 64 gor items over script commands: every gor map change crashed).
* An edit that moves an item word (a ported script) updates its anchor; `item_anchors.py create`
  rebuilds anchors from offsets checked by hand. `verify_area.py --remap` and `remap_offsets.py`
  only map vanilla offsets for that.

## 5. Checking the work

* Layout and hash checks can't prove a change any more, because everything is allowed to move.
  A port is checked by what it does:
  * compare each script against the vanilla script plus the mod's change, command by command
    (`verify_area.py`, with the pre-port snapshot in `build/ap_preport/`);
  * for DOL hooks, compare the edited function against the hook it replaces;
  * test in Dolphin.
* Before removing a subrel or the init REL, snapshot its sources and compiled ELF into
  `build/ap_preport/`, so the checker keeps a reference.
* Files the mod doesn't touch still match `config/G8ME01/build.sha1`, as long as nothing they
  depend on has moved. Once the DOL shifts, every REL is rebuilt and none of them match.

## 6. Unit packs: the one exception (decided 2026-11-26)

The enemy and boss randomizers can put any unit in any battle, so units load on demand. The 150
unit-pack RELs (`mod/units/pack*.rel`) stay: their payoff is too large to give up. Putting every unit
in `main.dol` would cost about 1.4 MB of RAM, and building units into the areas would need per-seed
REL patches.

Every battle uses them, randomized or not (2026-11-26): the area RELs no longer link their unit
objects (2.1 MB of unit data in all; jon's REL went from 678 KB to 105 KB). Each area's battle groups
point at the mod's unit stubs (`include/ap/unit_stubs.h`), and a unit whose copy differs between areas
has a pack and a stub per area variant, so each area keeps its own. Only units without a randomizer
id (the tutorials' lecture units, Mario's act unit) stay in their areas.

Area RELs load only their sections into the REL buffer (`gp->mapAlloc`, `AP_REL_BUFFER_SIZE`): the
relocation and import tables, about a third of each file, are linked from the file's copy, which is
freed after the link (`seq_mapchange.c`). The buffer went from 670 KiB to 416 KiB; gor's sections
(420,632 bytes) are the largest, and a larger area stops the game with a message instead of
overrunning it.

Rules for the packs:
* load them only for a battle, and free them after it;
* build them from the decomp objects, linked against the current `main.dol`, so they move with it;
* import only the DOL: no other REL, and no mod REL;
* keep them as plain units, with no mod logic in them.

## 7. Unchanged

* The fork builds and tests the US release only. EU/JP come later, through the same symbol tables.
* Never ship Nintendo code: only bsdiff4 patches against the user's files.
* The user's TTYDAP checkout stays untouched. Mod changes go in the sandbox
  `ap-proto/rel`, until the mod source moves into this repository.
* Nothing is committed unless the user asks.

## 6. RAM: what a fixed size costs

* Every heap size is fixed at boot and the smart heap (boss models, animations) gets the rest, so any
  fixed buffer sized for a worst case costs that much smart heap everywhere. Size such things from the
  build (`include/ap/rel_buffer.h` from `rel_buffer.py`) or per area at run time (the mod's scaling
  tables, `ReserveAreaTables`), not with a static worst case.
* An area REL far larger than the rest is split (`ap/rel_splits.json`, `split_rel.py`): the REL buffer is
  the largest area REL. gor was 410 KiB with mri next at 311; gor + gor2 are 230 + 209.

