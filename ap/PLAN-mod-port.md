# Plan: port the AP mod into the decomp

Written 2026-11-28. Goal: the AP mod stops being a separate GCC C++ codebase (TTYDAP `rel/`, built into
`ap_mod.o` from the `ap-proto/rel` sandbox) and becomes ordinary decomp source. Afterwards the TTYDAP `rel/`
code is only an archive reference: nothing builds from it and it isn't committed here.

This extends `GUIDELINES.md` (layout free, no mod RELs, source edits not runtime patches) to the mod's own
code.

## 1. What there is today

**Size:** 26 .cpp files, about 16,000 lines, plus 240 lines of asm. 129 headers, 96 of them hand-written C++
copies of game declarations.

**Build:**
- devkitPPC GCC with `-std=gnu++23 -fno-exceptions -fno-rtti -Oz -DAP_DOL` builds one relocatable object.
- `ld -r` links it into a single `.ap` section, and objcopy renames `snprintf` to `ap_snprintf`.
- `configure.py --ap-mod ap_mod.o` links that object into main.dol.

**Coupling with the decomp:**

| Mechanism | What it is |
|---|---|
| Hooks (`ap/dol_hooks.txt`) | 142 `ap_hook_*` / `ap_vanilla_*` pairs, about 205 references in decomp C. The decomp calls `ap_hook_F` if set, else its own `ap_vanilla_F`. The mod sets the pointers at boot (`AP_DOL_HOOK`). |
| Back-calls (`ap/mod_api.txt` → `include/ap/mod.h`) | About 70 mod functions and scripts that decomp C and area scripts call, `#define`d to their GCC-mangled names. |
| `apdol_*` references | 39 decomp statics the mod reads, resolved at link time (`addr2sym.py`, `ap_ldscript.py`, `ap_relink.py`). Plus about 289 plain game names the mod declares itself. |
| Generated tables | `include/generated/ap_unit_*.inc` (from `ap/tools/unit_packs.py`), `ap_dol_refs.inc`, `ap_dol_hooks.h`. |
| Fixed low-memory contract | Shared with Rom.py and the client, see below. |

**Fixed low-memory contract:**

| Address | Contents |
|---|---|
| `0x80003220` | APSettings |
| `0x800032A4` | client address table |
| `0x80003400` / `0x80003B00` | maniac / tattle items |
| `0x80003244` | seed |
| `0x80004600` / `0x80004700` | item / sender rings |
| `0x80004800` / `0x80004850` / `0x800048C0` | teleport / boss / test-battle mailboxes |
| `0x80000FFC` / `0x80001000` | received items |

**Modules (lines):**

| Module | Lines | Role |
|---|---|---|
| `OWR.cpp` | 4920 | items, entrance and enemy/boss randomizers, stat scaling, battle/sound/menu hooks, warps, deathlink, RTA |
| `GhostPeers.cpp` | 3270 | multiplayer ghosts, recolour, SFX replay, hide-and-seek, lobby HUD |
| `BossPreview.cpp` | 1197 | boss-room previews and scene cameras (called by area scripts) |
| `AP/main.cpp` | 990 | shop, tattle and starstone scripts and natives called by area scripts |
| `tracker.cpp` | 859 | in-game logic tracker (bytecode), pause map, panel tint |
| `FieldEnemy.cpp` | 729 | field enemy randomizer |
| `MirrorMode.cpp` | 724 | mirror mode (17 hooks) |
| `init/OWR.cpp` | 542 | hook installation, music and marker tables, item-table patches |
| `errorHandling.cpp` | 428 | per-frame heap checks, on-screen errors |
| `ClientTeleport.cpp` | 353 | client mailboxes (teleport, boss, test battles) |
| `unit_packs.cpp` | 344 | unit pack loading and stub units |
| `init/StateManager.cpp` | 290 | APSettings mapping, loads warp/enemy/boss tables from disc |
| `SmartHeap.cpp` | 193 | smart heap guard and diagnostics |
| `util.cpp`, `common.cpp` | 311 | accessors and helpers |
| `boss_script.cpp` | 157 | boss HP-scaling script patches |
| `SaveBlock.cpp` | 156 | item save block (door interiors) |
| `battle_unit.cpp` | 92 | stat tables |
| `rel_shrink.cpp`, `printf.cpp`, `area_api.cpp`, `mod.cpp`, `ap_dol.cpp`, `init/main.cpp`, `*/gamePatches.cpp` | ~380 | infrastructure |
| `rels/<area>/ap/*.cpp` (in the decomp, 14 files) | ~1330 | area-only AP C++ built with the mod's headers and GCC (`ap/tools/build_area_obj.py`) |

## 2. Target

* **Language: C, compiled by the decomp's mwcc with `AP_MOD`**, like every other AP edit. mwcc 2.6 is a pre-C++11
  compiler (no `constexpr`, `auto`, lambdas, range-for, `nullptr`, inline variables, `enum class`), so even a
  C++ port would mean rewriting most lines. C matches the rest of the decomp and needs no second toolchain.
* **Where it lives:**
  * `src/ap/<module>.c`, linked into main.dol like any DOL source.
  * `include/ap/<module>.h` for the declarations.
  * Logic only one area uses moves into that area (`rels/<area>/src` or `rels/<area>/ap`), per GUIDELINES 3.
* **Hooks become direct code.** Each `ap_hook_F` / `ap_vanilla_F` pair goes away:
  * the game function calls the AP code at the right point;
  * or the AP behaviour is written into the function under `#ifdef AP_MOD`;
  * whichever reads better.
  * No function pointers, trampolines or `patch::` runtime writes.
* **The mod's game declarations go away.** AP code includes the decomp's own headers (`EventEntry`,
  `smartEntry`, `BattleUnitKind`, `MarioWork`...). `apdol_*` link resolution and the `.lst` name lookups go too,
  since decomp statics become globals where AP code needs them.
* **Scripts use the decomp's EVT macros and `USER_FUNC`.** Natives become ordinary decomp user funcs.
* **Generated tables:** `unit_packs.py` writes its `.inc` into `include/ap/generated/` instead of the mod's tree.
* **One header holds the fixed low-memory contract** (addresses and struct layouts, with compile-time offset
  checks), shared by every AP file. Rom.py and the client don't change.
* **Version differences** use the decomp's `VERSION` macros and real struct members, not per-version offset
  tables (MirrorMode's and GhostPeers' `constexpr` offsets disappear).
* **Dropped:** `patch.cpp` / `patch.h`, `cxx.cpp` (operator new), `printf.cpp` (MSL's `snprintf` is fine now
  the layout is free), `rel_shrink.cpp` if unit packs keep their own path, `patch_ih.S` (unreferenced),
  `ap_link.h`, `relmgr.h`, `common_types.h`, the `.ap` section and `ap_boot`'s ctor loop. Boot becomes a plain
  `ap_init()` called from `marioStInit`.

### C++ → C conversion rules

| C++ | C |
|---|---|
| classes (`OWR`, `StateManager`, errorHandling's) | structs + functions taking the struct; singletons become file globals |
| namespaces | `ap_<module>_` prefixes; anonymous namespace → `static` |
| references | pointers |
| `constexpr` / `static constexpr` | `static const`, `enum`, or `#define` |
| lambdas (2) | static functions |
| templates (`patch.h`, util) | gone (no runtime patching) or per-type functions |
| `std::min/max/clamp/copy` | macros / `memcpy` |
| range-for, `auto`, `decltype` | explicit loops and types |
| default arguments | explicit arguments |
| default member initializers, the 3 static ctors | explicit init in `ap_init()` |
| `new`/`delete` | `__memAlloc` / `__memFree` |
| `__builtin_isfinite` | a small `isfinite` helper |
| `__builtin_return_address` | `__return_address()` (mwcc) or drop the caller tracking |
| `__attribute__((packed))` | `#pragma pack` (mwcc supports it) |
| raw NUL bytes in literals | `'\0'` |

## 3. How to get there: phases

The mod keeps working at every step. During the port `ap_mod.o` still links, minus the modules already moved:
- `ship.py` passes the ported list to the archive's `build_dol_obj.py` (a small exclude option added there);
- the remaining C++ calls ported C code through `extern "C"` declarations;
- ported C calls remaining C++ through the existing `mod.h` name mapping.

These are the only edits the archive copy gets, and they're mechanical. Each phase ends with `ship.py` on all
three versions and its in-game checklist.

| Phase | Contents | Lines | Notes |
|---|---|---|---|
| **0. Infrastructure** | `src/ap/` in configure.py (AP builds only); the low-memory contract header; a C view of `APSettings`/`StateManager` state with offset checks (both sides read the same memory until phase 8); MIN/MAX/isfinite helpers; build-dir plumbing | — | No behaviour change. |
| **1. Leaves** | `area_api`, `SaveBlock` (2 hooks → `door_entry`/`evt_door_param` edits), `SmartHeap` (2 hooks; keep only the empty-list recovery), `common`/`util`, `battle_unit` stat tables, `asm_main.s` data (`monosiriSWArr`, marker prefixes) as a C table, `gamePatches` | ~1000 | Small, few dependants. |
| **2. Unit packs** | `unit_packs` + `boss_script`; generated `.inc` move; `rel_shrink` kept or folded in | ~600 | Battle start/end paths; test boss randomizer fights. |
| **3. Mirror mode** | 17 hooks become `#ifdef AP_MOD` edits in camdrv, dispdrv, mot_plane/roll, imgdrv, psnd calc3D, battle files | ~720 | Mostly mechanical; test with mirror mode on. |
| **4. Tracker, client mailboxes** | `tracker` (2 hook bodies → mobjdrv kururing and animdrv draw edits), `ClientTeleport` | ~1200 | Mailbox layouts are client protocol: offset checks. |
| **5. Field enemies, boss previews** | `FieldEnemy` (8 hooks → npcdrv/evt_npc edits), `BossPreview` (cameras and dialogue called by area scripts; `animPoseDrawMtx`) | ~1900 | Retest the duplicate-enemy and init-retry cases (tik_01 Piranha, las_04). |
| **6. Ghosts** | `GhostPeers` (+ its 418-line header: packed peer structs shared with the Python client) | ~3700 | Keep byte layouts exact (offset checks against the client's constants); 24-ghost frame budget check. |
| **7. Area scripts and natives** | `AP/main.cpp`: shop, tattle, starstone scripts and user funcs → decomp EVT; area-only pieces move into their areas. The area C++ in `rels/<area>/ap/*.cpp` (14 files) → C in the areas | ~2300 | Removes most of `mod_api.txt` and `build_area_obj.py`. |
| **8. Core** | `OWR.cpp`, `init/OWR.cpp`, `StateManager`, `errorHandling`, `mod.cpp`, `init/main.cpp`, `ap_dol.cpp`. About 40 hooks become edits in pouch, msgdrv, seq_mapchange, battle, psnd, win_item/win_log, evt_mario/party, swdrv, OSLink... | ~6300 | Last because everything depends on its state; split into sub-steps: state + item receive → entrance randomizer → enemy/boss randomizers + scaling → battle/sound/menu hooks → warps/deathlink/RTA. |
| **9. Remove the bridge** | Stop linking `ap_mod.o`; drop `--ap-mod`, `mod_api.txt`/`mod.h`, the `ap_hook_`/`ap_vanilla_` layer and `dol_hooks.txt`/`dol_hooks.py`, `addr2sym.py`, `ap_ldscript.py`, `ap_relink.py`, `mod_lst.py`, `ap_dol_refs.inc`; `ship.py` loses `build_mod`; devkitPPC no longer needed | — | The TTYDAP `rel/` tree becomes reference only. |

## Phase 0: done (2026-11-28, branch `ap-mod-port`)

* `configure.py` collects `src/ap/*.c` for AP builds (`config.ap_c_sources`); `tools/project.py` compiles them with
  the game's C flags plus `AP_MOD` and links them into main.dol after the game objects. `ap_ldscript.py` sees them
  too, so later the mod's remaining C++ can import names defined in ported C.
* **No small data in `src/ap`** (`-sdata 0 -sdata2 0`) while `ap_mod.o` still links: its globals live in its own
  section, so the r13-relative access Metrowerks emits for small externs can't link to them. Revisit in phase 9.
* `include/ap/lowmem.h`: the fixed low-memory contract (addresses shared with Rom.py and the client).
* `include/ap/state.h`: the C view of `mod::owr::StateManager` (`ApState`) and compile-time layout checks against
  the C++ layout, measured with devkitPPC (`StateManager` 0x3A2C bytes, the same on US and JP) and against
  `APSettings`. A wrong value fails the build ("illegal constant expression").
* `src/ap/ap_state.c`: `ap_state()` (the mod's `gState`, through `ap_gState` in `mod.h`) and `ap_settings()`,
  kept by `ap/dol_force_active.txt` so the C-to-C++ link is exercised from the start.
* Hybrid build: `ap/mod_port.json` lists mod sources already ported; `ship.py` passes them to the archive's
  `build_dol_obj.py --exclude` (the archive copy's only change). Port a file and add it there in the same commit.

## Phase 1: done (2026-11-28)

| Mod source | Now | Notes |
|---|---|---|
| `area_api.cpp` | `src/ap/area_api.c`, `include/ap/area_api.h` | calls the C++ randomizers (`ReserveAreaTables`, `ApplyEnemyGroups`, `ApplyBossGroups`) through `mod.h`; `ReserveAreaTables` marked `KEEP_FUNC` in the archive |
| `asm/asm_main.s` | `src/ap/ap_tables.c` | byte-identical table |
| `gamePatches.cpp` | `src/ap/ap_party.c`, `include/ap/partner.h` | `evt_map.c` calls `ap_partyOrFailsafe` |
| `SaveBlock.cpp` | `src/ap/ap_save_block.c`, `include/ap/save_block.h` | door hooks → direct calls in `evt_door.c`; `chkfilterVec` global under `AP_MOD`; OWR calls the C names |
| `SmartHeap.cpp` | `src/memory.c` | only the record recovery and the failed-allocation record return; hooks, scans and the mri checkpoints dropped |

Learned:
* **A header in `include/ap/` must not share a game header's name**: `#include "party.h"` inside it finds itself first.
* **Removing a C++ caller can drop its callee** from `ap_mod.o` (`--gc-sections`): mark what C now calls `KEEP_FUNC`.
* **Statics made global:** `ap_ldscript.py` now falls back to the global name for `apdol_*` aliases.
* **Deferred from phase 1:** `common.cpp`, `util.cpp` and `battle_unit.cpp` are used by most remaining C++ modules;
  porting them now would mean editing every caller in the archive. They move with their last callers (phase 8),
  with C copies of the pieces ported code needs before then (as `ap_party.c` did for the partner spawn).

## Phase 2: done (2026-11-28)

| Mod source | Now | Notes |
|---|---|---|
| `unit_packs.cpp` | `src/ap/ap_unit_packs.c`, `include/ap/unit_packs.h` | `ap_unit_packs_*`; the archive's `unit_packs.h` keeps `mod::unit_packs::` as inline forwarders, so its callers don't change |
| `rel_shrink.cpp` | folded into `ap_unit_packs.c` (`makeRelFixed`) | the heap-block shrink is `ap_OSShrinkHeapBlock` in `OSAlloc.c` (`AP_MOD` only), using the allocator's own `DLInsert` |
| `boss_script.cpp` | `src/ap/ap_boss_script.c`, `include/ap/boss_script.h` | names unchanged (OWR calls them through `extern "C"`); the Fuzzy Horde's replacement event is decomp EVT |
| generated tables | `build/<version>/include/ap_generated/*.inc` | `ship.py` copies them there instead of into the mod; `unit_packs.py` emits C (`NULL`) |

Learned:
* **The build compiles with `-once`: a file can't be included twice**, even as an X-macro list (the second include
  is empty). `unit_packs.py` writes the stub list twice (`ap_unit_stubs.inc`, `ap_unit_stub_ptrs.inc`).

## Phase 3: done (2026-11-28)

`MirrorMode.cpp` → `src/ap/ap_mirror.c`, `include/ap/mirror.h` (`ap_mirror_*`).
* **17 hooks become direct calls:** each generated `ap_hook_F` wrapper now calls `ap_vanilla_F` with mirror mode
  around it (camdrv, dispdrv, mapdrv, imgdrv, cam_shift, mario_sbr, mot_plane/roll, battle_event_cmd,
  ac_shot_target, pmario_sound, GXGeometry, GXFrameBuf). The GX library files declare their one function locally
  instead of including game headers.
* **Call-site redirects renamed:** the 14 `mod_api.txt` mirror entries (`ap_mirrorEffLoadPosMtx`...) are
  `ap_mirror_*` in C, including gra_05's `ap_mirror_KeyGetStickX` (in `dol_force_active.txt`: only the REL uses it).
* **Raw offsets → fields:** the mod's per-version constants became `MarioWork.wStickDir1`/`targetYaw`,
  `BattleWork.padWork[0]`/`stageObjects`, `PartyEntry.stickX`, `CameraEntry.view`, `ImageEntry` fields.
* mapdrv's display-list cull table (`makeDisplayList`'s static const, the mod's `main_cullingDlTable`) is a
  writable file-scope table set by `mapSetMirroredCulling`. The archive's OSLink hook calls
  `ap_mirror_SyncCulling` through `MirrorMode.h`, now an inline forwarder; `InstallMirrorModeHooks` is gone.
* Fixed (also in v0.14.1): Sweet Treat's HP/FP totals (`sac_genki.c`, `iconNumberDispGx3D` in world space) read
  reversed; now `ap_mirror_IconNumberDispGx3D` (local x reflected) with the 2-digit centring offset mirrored.

## Phase 4: done (2026-11-28)

| Mod source | Now | Notes |
|---|---|---|
| `tracker.cpp` | `src/ap/ap_tracker.c`, `include/ap/tracker.h` | its 2 hooks → direct calls in `evt_mobj.c` `mobj_kururing_floor` and `animdrv.c` `_animPoseDrawMtx`; the map markers read as win_log.c's `TubuDt` (`ApMapMarker`, size checked) |
| `ClientTeleport.cpp` | `src/ap/ap_client_teleport.c`, `include/ap/client_teleport.h` | the three mailboxes (`lowmem.h`) get size and no-overlap checks; NPC fields by name (`battleInfo.groupSetup`, `NpcWork.total`) |

* The archive's `tracker.h` / `ClientTeleport.h` are inline forwarders (OWR.cpp, mod.cpp call them unchanged);
  the hook installs in `init/OWR.cpp` are gone.
* Cooksanity's ingredient list is copied into `ap_tracker.c` (a constant table; the C++ copy in
  `rel_patch_definitions.h` stays until OWR.cpp and the gor area code move, phases 7-8).

## Phase 5: done (2026-11-28)

| Mod source | Now | Notes |
|---|---|---|
| `FieldEnemy.cpp` (+ `FieldEnemyInit.h`) | `src/ap/ap_field_enemy.c`, `include/ap/field_enemy.h` | its 8 hooks → direct calls in `evt_npc.c` (setup, set_tribe, slave_entry, set_anim) and `npcdrv.c` (npcExecAllInitEvt, npcWaitAllInitEvtEnd, npcDelete, npcDeleteGroup); the tribe and AI tables by name (`npcTribe`, `npc_ai_type_table`) |
| `BossPreview.cpp` | `src/ap/ap_boss_preview.c`, `include/ap/boss_preview.h` | its `animPoseDrawMtx` hook → a direct call; the 8 scene natives the boss rooms' scripts call are `ap_boss_preview_*` (17 area files renamed, off `mod_api.txt`) |

* ttyd-tools names → decomp fields: `EvtEntry.threadId` = `eventId`, `wThisPtr` = `ownerNPC`, `wActiveMsgWindowId` =
  `printWindowId`; the NPC's sound fields `moveLeft/RightSfxId` = `footstepSfxA/B`, `unkSfxId` = `footstepStride`,
  `wbSoundDataDirty_counter` = `footstepToggle`, `wInitInSetupDataBaseSoundRelated` = `footstepAccum`; the pose's
  evaluated group positions (0x15C/0x160) = `worldPositions` / `numWorldPositions`.
* **Statics that start at -1 need explicit initialisers in C** (the C++ had member defaults): the preview's extra
  poses would otherwise start at pose 0, which the first map change released.
* Functions only the RELs use (the scene natives, the setters the area C++ calls through the archive's
  `BossPreview.h` forwarders, `ap_field_enemy_PlaceScriptedSpawn` for jon_ap.cpp) are in `dol_force_active.txt`.

## Phase 6: done (2026-11-28)

| Mod source | Now | Notes |
|---|---|---|
| `GhostPeers.cpp` | `src/ap/ap_ghosts.c`, `include/ap/ghosts.h` | `ap_ghosts_*`, the block is `ap_ghost_state`; its `animPoseAutoRelease` hook → a direct call (`ap_ghosts_AutoRelease`, which runs `ap_boss_preview_BeforeAutoRelease` first); the recolour stays the `ap_hook_animPoseRecolor` pointer `ap_ghosts_Init` sets |

* The archive's `GhostPeers.h` keeps the block's C++ structs (OWR.cpp reads `selfGameRole`, `StateManager.h` holds
  `GhostState*`) with `g_ghostState` a reference to the C `ap_ghost_state`, plus inline forwarders. `mod.cpp` passes
  the C draw functions to `dispEntry` directly: an inline forwarder whose address is taken is emitted as a weak
  mangled copy.
* **The protocol structs need no packing under mwcc:** every field of PeerSlot, SharedBlock, the lobby header and
  member and GhostState sits at its natural alignment, so the C structs are plain and the C++ `packed` changes nothing.
  `ghosts.h` asserts each of the C++ static_asserts (PeerSlot 220, `gameRole` 0xB6, `colorIndex` 0xB7, the 25
  GhostState offsets, the total) plus every PeerSlot field's offset in a comment.
* Raw offsets → fields: MarioWork `currMotionId`, `multiTimer` (the swing frame), `displayDirection`,
  `wPlayerCollisionBox`, `paperAnimGroupId[0]`, `paperPoseId`, `dokanType`, `animName`/`trigFlags`/`dispFlags`
  (`MARIO_TRIG_FLAG_CHG_ANIM`, `MARIO_DISP_FLAG_EVT_POSE`), `position`/`dispOfs`/`dispOfs2`; CameraEntry `viewYaw`,
  `view`, `projection`. The spin hammer's sound was raw 0x2D0 on every version, right on US/EU only: now
  `mot.hammer2.sfxId` (0x2B8 on JP, where the mod wrote -1 over `bottomlessResetPosition.y`).
* Statics made global under `AP_MOD` (`// AP:`): `paper_plane` (mot_plane.c), `paper_ship` (mot_ship.c),
  `_npcHitCheckHammerAllMotion` (npcdrv.c).
* No statics with non-zero defaults: the C++ set its -1 pose ids and `animDirty` in `Init` after a memset, and the
  C does the same.

## 4. Checks at every phase

* `ship.py` on US, EU and JP: build, patch reproduction, item-word checks.
* Apworld/client protocol unchanged: the client address table, APSettings, rings and mailboxes keep their
  layouts. Compile-time offset checks in the contract header; Rom.py and the client aren't touched.
* RAM: compare the image size and the default/smart heap free space against `RAM-LAYOUT.md` (gor_01, JP).
  mwcc's code size differs from GCC `-Oz`; the 204 KiB `.ap` is the budget to stay under.
* In game (Dolphin, JP and US): a per-phase checklist, plus a fixed smoke route through Rogueport → a battle
  → an area change → the pause menu tracker → a save/load.
* `tests/` and the parity test for the website patcher still pass. The patcher only changes if Rom.py does,
  which this port shouldn't need.

## 5. Risks

* **Behaviour drift in 16k lines of rewritten code.** Port mechanically, module by module, with the archive
  open side by side. Retest each phase's features, not just boot.
* **Code size and speed under mwcc.** The ghosts' per-frame cost was tuned under GCC (24 ghosts ≈ 16 ms).
  Re-measure with the frame profiler after phase 6.
* **Hidden coupling through the shared state object.** `OWR`/`StateManager` is used everywhere. The phase-0 C
  view must match the C++ layout exactly until phase 8 replaces it.
* **Client protocol.** GhostPeers', ClientTeleport's and the item rings' layouts are read by the Python client;
  a silent size or padding change breaks multiplayer.
* **Phase 8 is large.** Budget it as its own project with sub-steps, each buildable.

## 6. Decisions to make first

1. **C (recommended) or mwcc C++.** C++ would still need most features rewritten and would be the only C++ in
   the decomp.
2. **Phased with the hybrid build (recommended) or one big switch.** Phased keeps a working build at every step,
   at the cost of a few mechanical `extern "C"` edits in the archive copy.
3. **Which diagnostics survive.** errorHandling's per-frame heap checks and SmartHeap's scans cost time every
   frame or allocation; keep a cheap form, make them a debug build option, or drop them.
4. **Dead features to drop rather than port:** the debug-mode patch in `gamePatches`, unreferenced asm, any
   mod feature no longer used.

## GSW 0 removed (2026-11-28)

Rule: **no reachable GSW 0** (GSW_STORY_PROGRESS) in the AP builds. The mod keeps story progress in GSW(1700..1720);
GSW 0 means nothing in AP and still drifts (vanilla scripts the mod never patched wrote it). The port had matched
v0.14 exactly (verify_area.py, the init subrel's DOL redirects): v0.14 itself left these accesses, live or only made
unreachable. All 76 (on JP, US, EU) are converted to the AP byte or flag for the same story point (the user's
"GSW(0) Removal Documentation" table, cross-checked with the code's existing conversions; the code wins where they
differ) or deleted where dead or never read. `ap/tools/...` scan: only `tou_01.c` init_bijyo (cosmetic: the table
has no AP values for the Major League sub-steps it needs) and `seq_e3.c` (demo builds only) remain.

Behaviour changes, approved: the Pianta Changer's rates follow the badge shop's stages; gra_00 sets the
first-meeting flag GSWF(6044) it reads; sys.c's chapter-title music check uses GSW(1709) (stays at 11 after Beldam:
later titles keep the music); pmario's Boggly Woods and chapter-3 Bowser music windows are approximated. Fixes on
the way: rsh_05_a's second-ride crash (no variant flag: variant A), gor_01's luigi_f1_fade_check `CALL(7)` (a v0.14
patch meant for f2), tou_05's Grubba scene replaying (GSW(1703) = 4 on sign-up).
