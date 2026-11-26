# Plan: the AP mod inside main.dol (decomp build, GCC objects)

Goal: build the mod (TTYDAP `rel/`, C++23, devkitPPC GCC) as part of the decomp's DOL link instead
of shipping it as `mod.rel`. Decomp RELs and DOL code can then call the mod directly, and the mod
calls the game by name. That is what lets the area subrels (gor first) disappear completely.

Status (2026-11-25): phase 1 built and working in Dolphin (boot, play, boss randomizer). main.dol links with the mod, keeps the
vanilla layout (`layoutcheck.py`), all subrels and aplink.rel are rebuilt against it, and the apworld
patches main.dol (`Rom.py patch_dol`). Changes from the plan below: one `.ap` section instead of
five (`.init`'s slack only fits one startup-table entry), and the boot call sits at
`marioStInit+0x308` (the `bl seqSetSeq`).

**Superseded in part (2026-11-26): see `GUIDELINES.md`.** The layout is free (the DOL and RELs may
shift) and all mod RELs, including subrels, init and aplink, are to be removed.

## Rules for phase 1

* **Append-only.** Every vanilla DOL symbol keeps its address and size. The mod goes into new
  output sections after the vanilla ones. This keeps working, unchanged:
  * the client's fixed addresses (`0x803DB890` received index, `0x8041E900` Mario pointer, the
    low-memory block `0x800031F8`–`0x80004700`, `0x80003B00` tattle items, …);
  * `Rom.py`'s DOL offsets (item table at file offset `0x30D8A8`, `size_table`, starting coins, …);
  * every vanilla REL on the disc (they hold absolute DOL addresses);
  * the DOL half of `ttyd.us.lst` that the subrels and `custom*.rel` use.
* **One DOL source edit, size-neutral:** the boot call in `marioStInit` (below). Anything that
  would move code waits for phase 3.
* **The vanilla build stays available** (`configure.py` without `--ap`), so the layout can always
  be checked against it.

## Phase 1: build integration

### 1. The mod as one GCC object (TTYDAP `rel/`)

New make target `ap_mod.o`, next to the existing `mod.us.rel` target:

* compile the mod's sources with the current flags plus
  `-fno-function-sections -fno-data-sections -fno-threadsafe-statics -g0`;
* leave out the REL-only pieces: `_prolog`/`_epilog`/`_unresolved`, and the REL loader stub
  (`US.bin`);
* `powerpc-eabi-ld -r` everything into one object, together with the libgcc helpers the code
  needs (`crtresxgpr.o`/`crtsavgpr.o` for `-Oz`'s `_restgpr_*_x`/`_savegpr_*`, plus 64-bit
  division and similar if they're referenced);
* `objcopy`: rename the sections to `.ap_text`, `.ap_rodata`, `.ap_data`, `.ap_bss` and
  `.ap_ctors`, and drop `.comment`/`.gnu.attributes`. The `.ap_` prefix matters: if the mod's
  `.ctors` merged into the vanilla `.ctors`, `.rodata`/`.data` would move.

### 2. Area-REL references move into a small glue REL

mod.rel imports 335 symbols from RELs, which a DOL can't do (the DOL has no import table):

| Mod object | References | Module |
|---|---|---|
| `OWR.o`, `BossPreview.o` | 163 + 163 | custom.rel (0x28), custom2.rel (0x29) |
| `boss_script.o` | 9 | custom2.rel (0x29) |
| `FieldEnemy.o` | 4 | las (0x10) |
| `main.o` | 1 | tou (0x19), `tou_rankingReset` |

The data and code that touch these symbols (mostly unit/battle-group tables) move into
`ap_link.rel`. It's a tiny REL loaded once at boot and kept loaded, linked after `custom*.rel`.
In its `_prolog` it registers its tables with the DOL-side mod (`ap_register_link(&tables)`).
OSLink relocates it like any REL, so the las/tou references behave exactly as they do in mod.rel
today: valid while that area is loaded.

### 3. Decomp build (`ttyd-decomp`)

* `configure.py --ap <path to ap_mod.o>`: turns on everything below and defines `AP_MOD` for the
  decomp sources.
* `tools/project.py`: extra DOL link inputs (the dtk template only links configured units).
* `config/G8ME01/config.yml` gets an `ldscript_template` (supported by our dtk): the vanilla
  template plus
  * after `.sbss2`, before `.stack`: `.ap_text`, `.ap_ctors`, `.ap_rodata`, `.ap_data`, `.ap_bss`.
    The stack and the arena start (`__ArenaLo`) move up by the mod's size. No vanilla symbol
    moves;
  * absolute aliases for the 18 lst names that don't match a decomp global (statics such as
    `wp`, `name$412`, `@52`):
    `_battleWorkPtr = 0x8041EB90;`, `g_StatusWindowWork = 0x8041EBEC;`, … (generated from the
    lst; valid because the layout is append-only).
* `src/mario/mariost.c`: under `AP_MOD`, `seqSetSeq(0, 0, 0)` at the end of `marioStInit`
  becomes `ap_boot(0, 0, 0)` (same call shape, same size). This is the spot Rom.py hooks today
  (`marioStInit+0x2FC`, file offset `0x6CE38`).
* `ap_boot` (mod side, `extern "C"`) does what the REL loader and `_prolog` do now: clear
  `.ap_bss`, run `.ap_ctors`, load `ap_link.rel`, run `mod::main()`, then call
  `seqSetSeq(0, 0, 0)`.
* `include/ap/mod_api.h`: `extern "C"` declarations of what decomp code may call or read from
  the mod (`ap_cook_give_item`, `ap_check_recipe_goal`, `ap_state`, …). The mod exports these
  through a small shim file instead of exposing mangled C++ names.

### 4. Checks after building

* `ap/tools/layoutcheck.py` (new): every symbol of the vanilla `MarioSt.elf` has the same
  address and size in the AP build, and the vanilla DOL sections are byte-identical except the
  one `bl` in `marioStInit`.
* All other output files still match `build.sha1` (the RELs aren't touched in phase 1).
* The mod's undefined symbols all resolve: 273 by matching names (checked), 18 through the
  aliases, 1 (`_start`) is REL-only and goes away.

### 5. Subrels and patcher

* **Subrels** import mod symbols today as module `0x1000` (mod.rel). Regenerate those lines of
  `temp.us.lst` as absolute addresses (`ADDR:name`) from the AP `MarioSt.elf`, then rebuild all
  subrels. `custom.rel`/`custom2.rel` import only themselves and the DOL, so they're unaffected.
* **Patcher (`Rom.py`):** ship `main.dol` as a bsdiff4 patch against the US DOL (SHA-1
  checked), applied first. Drop the `US.bin` write, the branch at `0x6CE38` and the
  `files/mod/mod.rel` file; add `ap_link.rel`. The seed and settings writes stay as they are
  (same offsets).
* **Heaps:** Rom.py enlarges heaps through `size_table` (`0x804151B8`), probably to make room
  for mod.rel. With the mod in the DOL the arena is smaller by the same amount and mod.rel no
  longer takes heap space, so recheck those sizes. Measure free heap in Rogueport before and
  after.

### 6. Test in Dolphin (and on console, if you can)

Boot, new file and saved file, receiving items from the client, an area with a subrel, boss and
enemy randomizer (the `custom*.rel` tables through `ap_link.rel`), cooking, death link,
multiplayer ghosts, and the console VM path (`LoadBothCustomRelsVM`).

## Phase 2: use it

1. Finish gor. Cooking, monosiri, boss groups and the Crump tutorial call the mod directly from
   `rels/gor/src`. The irai asm hooks become C changes in `gor_irai.c`. The gor subrel goes
   away.
2. Port the other areas the same way, one REL at a time (each ships as a bsdiff4 patch).

## Phase 3: dead-strip the DOL (and other layout-changing edits)

**Result (2026-11-25): not worth enabling.** The first measurement (466 KB) was wrong: it counted
symbols of the object files, but the original link already dropped every function nothing
referenced. Counted against the linked vanilla DOL (`ap/tools/deadcode.py`, fixed), only
**137 KB** is unreachable: 11 KB code (2 KB if all data stays) and 126 KB data (.data 59 KB,
.rodata 48 KB, .bss 11 KB, .sdata 7 KB). mwld strips functions but never data, so the data could
only go by splitting data sections per symbol, and MWCC refers to string pools and array ends by
section offset, which splitting can silently break. A trial link with the cut-down FORCEACTIVE
(`configure.py --ap-strip`, roots from `ap/tools/dol_roots.py`) saved 164 bytes of code.

What was built for it and is kept: `ap/tools/split_text.py` (one section per function, MWCC
`.comment` rebuilt, unused functions dropped by piece-level reachability; MusyX and OS.o must stay
whole), `dol_roots.py`, `--ap-strip`, and the two-pass alias link (`ap_relink.py`), which also
matters for any other edit that moves DOL code.

**Prerequisites done (2026-11-25):** nothing depends on fixed DOL addresses any more, except the
`.init` low-memory block (never moves) and other versions' `#ifdef TTYD_JP/EU` arms:
* mod/subrel sources: `AP_DOL(apdol_<unit>__<symbol>, offset)` (TTYDAP `include/ap_dol.h`,
  converted by `ap/tools/addr2sym.py`); anonymous strings became literals / name comparisons; the
  crash-screen text scale became a decomp source edit (`error_handler.c`, AP_MOD);
* the mod's aliases are resolved through their symbols from the linked ELF, with a second link if
  they moved (`ap_ldscript.py`, `ap_relink.py`); the subrels' lst is remapped the same way
  (`mod_lst.py --refs`); unit packs link against the build's own ELF;
* Rom.py and the client take addresses from `data/dol_symbols.json` (`ap/tools/dol_symbols.py`,
  apworld `dol_symbols.py`).
All of it was checked to give the same addresses as before in today's append-only build.

Dropping it moves every DOL address after the first removed byte, so the append-only rule ends.
What has to stop depending on fixed addresses first (the same work EU/JP support needs, since
every address differs per version anyway):

1. **Mod and subrel sources: 208 raw addresses** into moving sections (97 .text, 74 .rodata,
   16 .data, 10 .bss, ...), mostly hooks and patch points in `subrels/init/source/OWR.cpp` (74) and
   `gamePatches.cpp` (47). They become symbol (+ offset) references; the subrels' lst already
   contains every decomp DOL name (`mod_lst.py`). Offsets inside a function stay valid: dead
   stripping moves functions, it doesn't change their code. (Later many of these become decomp
   source edits instead of runtime patches.)
2. **Rom.py: 71 DOL file offsets** (item table, heap sizes, seed data, Dolphin-mode patches):
   computed from symbols through a table the build writes into the apworld, or moved into the
   decomp source / the mod where they're really code changes.
3. **The client: 16 RAM addresses**: from the same per-build table.
4. **The mod's 38 lst aliases** (decomp statics): a second link pass with the statics' new
   addresses, or make those statics global in the decomp.
5. **All area RELs** are rebuilt against the new DOL (their DOL relocations are absolute) and ship
   as bsdiff4 patches; subrels and unit packs are relinked against the new symbol table.

The `.init` low-memory block (AP settings at 0x80003220, rings at 0x80004600/0x80004700, ...) never
moves: `.init` is all roots.
## Risks and open questions

* **mod.rel assumptions about being a REL:** `rel_shrink`, `relmgr`'s module list, `OSLink`
  hooks, `KEEP_*` visibility macros. Audit these before step 1.
* **mwld with one large `ld -r` object:** relocation types beyond the ones tested (REL24,
  ADDR16_HA/LO, ADDR32), e.g. REL14, ADDR16_HI.
* **The asm in `asm_main.s`** writes `b 0` return branches into its own text at run time. It
  still works from the DOL (text is writable), but the cache flushes must stay.
* **DOL sections:** `.ap_text` and `.ap_ctors` take a free text slot, the data sections take
  free data slots (5 + 5 free). `.ap_bss` is cleared by `ap_boot`, so it doesn't rely on the
  SDK's bss table.
* **Where the mod source lives:** TTYDAP keeps it for now, and the decomp build takes the
  object by path. Moving it into this repo can come later.

## Feasibility checks (2026-11-25)

* A C++23 test object (`std::array`, `constexpr`, lambda, template, a global with a
  constructor) from devkitPPC GCC 13.1 links into gor.plf with mwld 2.6. With the section
  flags above every section lands where it should, including the constructor in `.ctors`.
* Of the 312 lst DOL symbols mod.rel uses, 294 have the same decomp name. 18 are statics
  (aliases above).
* None of mod.rel's 570 globals clash with a decomp DOL global.
* The US DOL uses 2 of 7 text and 6 of 11 data sections.
* dtk supports `ldscript_template` (`$SECTIONS`, `$LAST_SECTION_SYMBOL`).
