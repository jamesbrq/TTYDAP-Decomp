# Plan: the AP mod on the European (G8MP01) and Japanese (G8MJ01) releases

Status (2026-11-26): Phases 0-4 done for EU and JP: `ship.py --version G8MP01|G8MJ01` builds and checks everything,
Rom.py patches all three releases (JP: Japanese mod text, its own icon/win patches) and the client reads JP's
MarioWork layout. JP's script merges, struct offsets and icon ids are in; see the memory notes. Phase 6 (Dolphin)
is open for both: nothing has run on EU or JP hardware/emulator yet.

## Where we start

- **The decomp is ready.** All seven versions match byte for byte, JP and EU included. Differences live in
  `#if VERSION` blocks in one source tree, so the AP edits (decomp C, area C, `AP:` comments) compile for every
  version once the AP build is pointed at it.
- **The AP layers are US-only.** Each one assumes US somewhere:

| Layer | US assumption |
|---|---|
| `ap/tools/*.py` | 13 tools hard-code `build/G8ME01`; `ship.py` builds and checks US only |
| Mod (sandbox `ap-proto/rel`) | `build_dol_obj.py` passes `-DTTYD_US`; 22 `#ifdef TTYD_US` blocks have no JP/EU arm (FieldEnemy 14, MirrorMode 5, SmartHeap 3); hand-written struct headers (`include/ttyd/mario.h`, `memory.h`, `seq_mapchange.h`) carry a few JP/EU layouts from the REL days; raw offsets into game structs (MarioWork `+0x22C`, `+0x3D`, NPC `+0x248`, ...) are US |
| apworld | One `data/` tree (`main.dol.bsdiff4`, `rel_patches/`, `units/`, icon/win patches, `dol_symbols.json`); one `json/locations.json` of US offsets; one `DOL_PATCH_SOURCE_SHA1`; `UNIT_PACK_COUNT = 150`; files written to `msg/US/` and `w/us/` |
| Client | `EXPECTED_GAME_ID = b"G8ME01"`; Dolphin settings written to `G8ME01.ini`; `dol_addr` reads the US symbol table; game-struct offsets in `ttyd_runtime.py`/`TTYDClient.py` are US |
| RAM | The heap table (`memory.c`, `AP_MOD`) and every measurement are US |

- **Version-neutral already:**
  - the low-memory AP block (`0x80003100`+: settings, mailboxes, item rings), which the mod defines itself;
  - item and location ids, logic, options;
  - item anchors, which are object names plus word indices, not offsets;
  - unit ids and the multiplayer protocol (map, animation and model names are the same strings in every version).
- **Discs: in place.** `orig/G8MP01/` and `orig/G8MJ01/` hold the ISOs and their extracted `sys/` and `files/`.
  Every file matches the decomp's expected hash: 33 for EU, 32 for JP.

## Order: EU first, then JP

EU is the same code as US with different text and video. JP is a different build of the game (code differences
in more places, Shift-JIS text, a different message layout). Doing EU first proves the per-version pipeline on
the easy case.

## Phase 0: discs (done 2026-11-26)
1. EU and JP discs placed and extracted; all files match `config/<id>/config.yml` hashes.
2. Finding: this tree no longer builds a vanilla EU (or JP, or US). The AP edits are partly unconditional: 88
   resized script arrays, rewritten script lines and the hooked DOL functions. The subrel port also put each AP
   script under `#if VERSION == VERSION_US`, with the vanilla script in the `#else` arm. The vanilla reference
   is the committed tree (HEAD, or a worktree of it). Phase 1 makes the AP build compile for EU and JP; it
   doesn't restore vanilla builds on this branch.

## Phase 1: the AP build per version (decomp)

**EU done (2026-11-26):**
- **`AP_MOD` everywhere.** Until now configure.py defined `AP_MOD` for only three sources. Every other `#ifdef AP_MOD`
  edit (emblem models, the animation heap, ...) compiled its vanilla branch on US too. It's now defined for every C
  source of an AP build.
- **The port's 135 `VERSION == VERSION_US` blocks are `defined(AP_MOD)`.** The 23 PAL differences inside them were
  merged into the AP scripts: 17 automatically, 5 by hand (muj_00's 50 Hz camera, gor_02, three in tou.c); nok_01
  needed none. tou_03's EU-only chapter-3 checks use `GSW(1703)` like the shared lines.
- **18 script arrays the port sized for US are unsized again** (as in HEAD), so each version's script sets the length.
- **Mod:** `build_dol_obj.py --version EU` (`ap_mod.eu.o`, `-DTTYD_EU`). The 22 US-only blocks (FieldEnemy,
  MirrorMode, SmartHeap) cover EU too, since EU shares US structs.
- **Tools:** `ap/tools/apversion.py` (`AP_VERSION`).
  - `ship.py --version`; per-version `ap/area_units_<v>.json` and `ap/rel_buffer.json`, with every version in
    `include/ap/rel_buffer.h`.
  - Unit packs skip `tst` (EU/JP's debug area).
  - Item anchors keep per-version word indices (`"words"`), found by matching the neighbouring script words against
    US. One so far: the Old Letter, `master_talk` word 469 on US, 475 on EU.
- **Result:** EU writes the apworld's `data/G8MP01/` and `json/locations_G8MP01.json` (not used by Rom.py until
  Phase 3): 35 REL patches, 150 packs, 565 checked item words, REL buffer 231 KiB (gor). US still ships identically:
  same sizes and checks.
- **Check for later versions:** scratchpad `ap_lines_by_version.py` lists the AP lines US compiles but another
  version doesn't. For JP, run it with `--jp`.

1. **Pass a version everywhere.** `ship.py --version <id>` (default all three); every `ap/tools` script takes the
   version and reads `build/<id>`. One shared `ap/item_anchors.json`, `ap/unit_ids.json` and `ap/dol_hooks.txt`.
   Per-version outputs: `include/ap/rel_buffer_<id>.h`, `ap/rel_splits.json` (sizes may differ, so splits may be
   per version), `ap/area_units.json`.
2. **Turn the port's 135 `#if VERSION == VERSION_US` blocks (78 files) into `#if defined(AP_MOD)`**, so every
   version's AP build takes the AP script. Most vanilla arms differ between versions only for the demos. The
   release differences an AP arm must carry over:
   - **EU:** 14 blocks in 12 files (aji_06, dou_11, gor_01, gor_02, muj_00, muj_20, nok_01, rsh_03, tou, tou_01,
     tou_06, tou_03), the PAL-only lines.
   - **JP:** 42 blocks in 29 files: lines only US/EU have (`>= VERSION_US`) and JP-only lines.
   - Port those lines into the AP arm under the same `#if VERSION`, then check each version's AP script against
     its vanilla one (verify_area per version).
3. **Build `--ap-mod` for EU, then JP.** Fix what breaks: unresolved symbols (statics the mod reads that are
   named differently or inlined in another version), hooks whose functions differ (`ap/dol_hooks.txt`), and
   area splits that no longer fit or are no longer needed.
4. **Item anchors per version.** `item_anchors.py resolve --version <id>` writes that version's offsets and expect
   words. A JP script may differ from US (other word indices), so expect some anchors to need a per-version
   word. The resolver already refuses mismatches, which is the check.
5. **Unit packs per version**, built against that version's DOL; the pack count may differ.
6. `ship.py` checks every version: patches reproduce each build, and every item word is what Rom.py expects.

## Phase 2: the mod per version (sandbox)
1. **Compile flag:** `build_dol_obj.py` takes the version (`-DTTYD_US` / `-DTTYD_EU` / `-DTTYD_JP`). ship.py
   builds the mod object once per version.
2. **Struct layouts from the decomp, not by hand.** The biggest risk is a field the mod reads at a US offset in a
   JP struct.
   - **Recommendation:** generate an offsets header per version from the decomp's own headers. A small C file of
     `offsetof()`s for every game field the mod touches, built by the version's compiler setup, written to
     `include/ap/offsets_<id>.h`.
   - Then replace the hand-written layouts and raw `+0x...` offsets with those names.
   - The same table also serves the client (Phase 4).
3. **The 22 US-only blocks** (FieldEnemy, MirrorMode, SmartHeap): give each an EU/JP arm, or make it
   version-neutral through `AP_DOL` symbols and the generated offsets. Many guard US addresses that have
   symbols now.
4. **Text.** The mod's messages go in two files: `mod.txt` (11 KiB, fixed) and `desc.txt` (per seed).
   - **EU:** the game reads `msg/<lang>/` by `gp->language` (US for English, DE, FR, SP, IT). First step: write the
     English files into every language folder, so nothing is missing in any language. Translations can follow.
   - **JP:** Shift-JIS, read from `msg/JP/`. Needs a decision: English text in the JP font (check which Latin
     glyphs the JP font has), or a translation.
   - `w/us/win.tpl` (the tracker's map markers) likewise goes in each language's `w/<lang>/` on EU.

## Phase 3: the apworld
1. **Detect the version from the disc.** The patcher reads the input ISO's game id and main.dol SHA-1, and picks
   that version's data. It refuses anything else, as it does now.
2. **One data tree per version:**
   - `data/<id>/`: `main.dol.bsdiff4`, `rel_patches/`, `units/`, icon/win patches, `dol_symbols.json`, and the pack
     count.
   - Offsets in `json/offsets_<id>.json` (written by ship.py), keyed by location name.
   - `locations.json` keeps everything shared: names, ids, tags, logic.
   - Size: the apworld's data grows from 3.3 MB to about 10 MB.
3. **Per-version file paths:** message and window-texture folders per language (EU), `msg/JP` (JP).
4. Rom.py's special cases (Tattle unit table, DOL-offset items such as Dazzle, Battle Trunks and the cooking
   items) take their offsets from the version's data, not constants.

## Phase 4: the client
1. Accept `G8ME01`, `G8MP01` and `G8MJ01`. Load that version's `dol_symbols.json` and struct offsets at connect.
2. Every game-struct read in `ttyd_runtime.py`/`TTYDClient.py` (MarioWork, `marioSt + 0xC78`, ghost state reads)
   goes through the version table from Phase 2.
3. Dolphin settings go to the matching `<id>.ini`.
4. Cross-version multiworlds and ghosts should just work: items go by id, ghosts by name strings. Test it
   anyway (Phase 6).

## Phase 5: RAM per version
- **EU at 50 Hz** uses 528-line frame buffers instead of 480: about 120 KiB less arena, taken from the smart heap.
  EURGB60 (60 Hz) is the same as US.
- **JP:** a different DOL size and possibly different engine buffers. The heap table may need its own JP sizes.
- **Re-measure per version** with the room tour (`test_rooms.py`, `heap_watch.py`) and a 24-ghost check, as for
  US. Size the default and map heaps and the REL buffer from each version's numbers.
- **JP battle memory (2026-11-28): US's scheme.** AP JP has no fixed 256 KiB battle heap (`HEAP_BATTLE`): under
  `BATTLE_MAP_SUBHEAP` (memory.h: US and later, or `AP_MOD` JP) each battle carves a sub-heap from the map heap
  (`battleMapAlloc`, returned by `battleMapFree` after `BattleEnd`), and `BattleAlloc`, the battle stage, seq_battle,
  the map allocator's base argument and ap_error's battle map heap check take the US forms. The carve is 0x40000
  (JP's battle heap, the same allocations), not US's 0x64000: JP's BattleWork (100 KiB) stays in the map heap proper
  (battle.c BattleInit, as vanilla JP), where US puts it inside the carve. JP now has US's 5 heaps (smart heap
  index 4) and the 256 KiB goes to the smart heap (about 7811 KiB, from RAM-LAYOUT.md's 7555). In battle the map
  heap holds 356 KiB more than before, 44 KiB less than US's carve; the 441 KiB free in the worst boss fight
  (size_table comment) was measured on US. To confirm on JP: the map heap's free space in Gus's gor_02 fight
  (Cortez) and the field coming back after it. Non-AP JP is unchanged.

## Phase 6: testing
- Per version: `ship.py` checks, the room tour with battles, a full seed playthrough slice (items in split RELs,
  shops, Tattles), entrance randomizer on.
- Cross-version: a US, EU and JP multiworld with ghosts.
- EU: each of the five languages boots and shows the mod's text.

## Decisions needed
1. The EU and JP discs: where they come from (they can't be shipped; the user supplies their own).
2. Text for JP, and translations for EU: English everywhere first, or translations from the start.
3. Whether one apworld ships all three versions (about 10 MB), or the data is fetched per version.
