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
| `rels/<area>/ap/*.cpp` (in the decomp, 14 files) | ~1330 | area-only AP C++ built with the mod's headers and GCC (`ap/tools/build_area_obj.py`; C since phase 7) |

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

## Phase 7: done (2026-11-28)

| Mod source | Now | Notes |
|---|---|---|
| `AP/main.cpp`: shop (`main_buy_evt_evt`, `giveShopItem`, `setShopFlags`, `checkShopFlag`, `shopItemDescription`, `goods`) | `src/ap/ap_shop.c`, `include/ap/shop.h` (`ap_shop_*`); the buy script is `ap_buy_evt_evt` in `evt_shop.c` | it calls evt_shop's static `get_ptr`/`get_buy_evt`; the shop work by name (`ShopWork.items`/`itemFlags`/`cur`), the helpers take `wp`, the native reads `evtShopGetWork()` (`evt_shop.c`, `AP_MOD`) |
| tattle (`main_partyChristineAttack_Monosiri_evt`, `checkTattleItem`, `monosiriItemCheck`, `monosiriRemapWord1/Static` + tables) | `src/ap/ap_tattle.c`, `include/ap/tattle.h` (`ap_tattle_*`) | the remaps stay in the DOL (their vanilla-id cache must outlive the gor REL); `btlataudevtPresentItem_Get` global under `AP_MOD` |
| starstone scripts and natives, `handleIntermissionSkip`, `itemHandleStarstone`, `powerupBlkStarstoneRotation` | `src/ap/ap_starstone.c`, `include/ap/starstone.h` | evt_sub.c's names kept (`ap_starstone_cam_z`...); `main_evt_sub_starstone_evt` is `ap_starstone_save_evt`; `stone_ry` global under `AP_MOD`; ItemEntry/EffStarStoneWork/IconEntry fields instead of offsets |
| `bero_las_deny`, `lasStarsCheck` | `evt_bero.c` (static, `AP_MOD`) | it runs evt_bero's static `bero_case_init_check` |
| `irai_complete_item_get` (+ reward script), `evt_msg_numselect`, `applyExpMultiplier`, `getBlockVisibility` | `src/ap/ap_misc.c`, `include/ap/misc.h` (names unchanged, so the 14 area callers didn't change) | `g_numericInput` stays in OWR.cpp: `ap_owr_numericInput` (`ApNumericInput`, size-checked) |
| the `KEEP_VAR` message keys (`goombellaName`...) | `src/ap/ap_item_names.c` (`ap_<name>`) | OWR.h declares them `extern "C"`; init/OWR.cpp's 56 uses renamed |
| `OWR.cpp` `winItemBuildPartyList` | static in `win_item.c` (`AP_MOD`) | its only caller |
| `rels/<area>/ap/*.cpp` (16 files) | `rels/<area>/src/<area>_ap.c` (gor: `gor_ap.c` + `gor_ap_01.c`) | exported names unchanged; the area scripts didn't change |

* **Area AP C in the normal area build:** configure.py collects `rels/<area>/src/<area>_ap*.c` in AP builds
  (`config.ap_area_sources`); project.py compiles them with the REL's flags plus `AP_MOD` and appends them to the
  module's link after its units. A split area's AP objects are shared like any unit unless `rel_splits.json` "kept"
  names them (`gor_ap_01`); the `ap_sources` key, the GCC rules and `build_area_obj.py` are gone.
* **Smallest area code: `-inline off` and no MSL PCH.** The PCH puts 160 bytes of math constants into every unit
  (kept only to match vanilla units); without it and without inlining the 16 files are 9.0 KiB of code + 0.4 KiB data
  instead of 10.8 + 2.9. gor.rel (the REL buffer's sizing area) is 252 bytes bigger than with the GCC object.
* `mod_api.txt`: 21 entries gone (the natives, scripts and helpers above; `winItemBuildPartyList`); 3 new ones for
  what the C now reads in the C++ (`ap_owr_numericInput`, cooksanity's `ap_owr_cookGiveItem` and
  `ap_owr_checkRecipeGoal`). `GetFieldBattleLevel` stays (OWR internals, phase 8).
* REL-only DOL functions in `dol_force_active.txt`: `ap_irai_complete_item_get`, `ap_evt_msg_numselect`,
  `ap_tattle_RemapWord1/Static` (the area code's other calls, `ap_state`/`ap_settings` and the boss-preview and
  field-enemy setters, were there already).
* verify_area: the only new differences are the natives now C (`ap_irai_complete_item_get`, `ap_evt_msg_numselect`
  where the subrel had the mod's C++ symbols): gor (3), tik (2, one through tik_06_init_evt's child), rsh (1), win (1).
* ttyd-tools → decomp: `mario->unk_19c` = `moveDirection`; `TOU_FLAG_WIN` = `RANK_FLAG_BEATEN`; icon flag 0x100 =
  `ICON_FLAG_CAM_EFFECT_A`; `BrickType::HIDDEN_*` = `MOBJ_BRICK_HIDDEN_*`; `PartySlotId::kFollower` =
  `PARTY_SLOT_FOLLOWER`; `evt_memcard::unk_evt_803bac3c` = `evt_memcard_save_wrapper` (US/EU).

## Phase 8a: done (2026-11-28)

| Mod source | Now | Notes |
|---|---|---|
| `init/StateManager.cpp` | `src/ap/ap_state.c` (`ap_state_Init`, the three loaders), `include/ap/state.h` | **C owns the state**: `ap_state_Init` (called first in the archive's `initMain`, where StateManager's constructor ran inside `new Mod()`) allocates `ApState` on the default heap (where the Mod object held it), zeroes it, points it at the low-memory tables, clears the flag ring and loads enemies.bin / bosses.bin / warp.txt. `ap_state()` returns `ap_state_ptr`; the C++ keeps `StateManager` as a layout only (static_asserts against the same offsets) and `gState` is `inline StateManager *&gState = ap_state_ptr` (OWR.h), as phase 6's `g_ghostState`. `OWR` no longer has a `state` member. `ap_gState` is off `mod_api.txt` |
| `common.cpp`, `util.cpp` | `src/ap/ap_util.c`, `include/ap/util.h` (`ap_GetCurrentMap`, `ap_ptrIsValid`, `ap_getTextMultilineIncrement`, `ap_getStageRankFromLevel`) | the archive's `common.h` / `util.h` are inline forwarders (spawnPartnerOrFollower → phase 1's `ap_spawnPartnerOrFollower`; `intToFloat` a plain cast). Dropped (no callers): the button checks, `GetStorySequence` (GSW 0), `GetPitSequence`, `GetSavedFlagValue`, `HasKeyItemInInventory`, `GetBattleWindowDataOffset`, `GetStatusWindowHeight` and common's address tables |
| `errorHandling.cpp` | `src/ap/ap_error.c`, `include/ap/error.h` | its 2 hooks → direct calls in `npcdrv.c` npcNameToPtr and `animdrv.c` animPoseMain; the three info objects (Mod members) are file statics; `mod.cpp` calls `checkHeaps`/`drawErrorMessages` through the archive's `errorHandling.h` forwarders. OSAlloc.c (`AP_MOD`) gives `ap_OSNumHeaps` / `ap_OSHeapList` for its static `HeapArray`; `MapAllocEntry` moved from memory.c into memory.h (with `mapalloc_size`, `R_battlemapalloc_size`) |
| `OWR.cpp` 388-1150: checkIfInGame(NotBattle), OWR::RecieveItems, replaceMultipleCharacters, msgWindow_Entry_Hook, MsgAnalizeHook, the number prompt window, the ingredient toast, the received-item feed; `OWR::DrawString` | `ap_util.c` (`ap_checkIfInGame*`, `ap_DrawString`), `src/ap/ap_items.c` / `include/ap/items.h` (receive, toast, feed), `src/ap/ap_messages.c` / `include/ap/messages.h` (`ap_numericInput`, the msgdrv hooks) | msgWindow_Entry / msgAnalize hooks → direct calls in `msgdrv.c` (with `ap_msgMain` / `ap_msgDisp` wrappers for its statics, `AP_MOD`). OWR.h keeps `RecieveItems`/`DrawString` and the free helpers as inline forwarders, so Update, the RTA code and the remaining callers don't change |
| `OWR.cpp` 3200-4040: applyShopFlagLive, DeleteFieldItemForFlag, HandleMobjForFlag, swSetHook, g_badgeVanillaFp, badgeFpDescription, msgSearchHook, the key-item helpers, checkCrystalStarGoal, checkRecipeGoal, pouchGetItemHook(Impl), sandersBombHitPositionHook, pouchCheckItemHook, pouchRemoveDiscardedItem, pouchRemoveItemHook; `DrainReceivedFlags`; `ap_cooking::gCookGiveItem` | `ap_items.c` (`ap_items_*`, `ap_cookGiveItem`), `ap_messages.c` (`ap_messages_Search`, `ap_badgeVanillaFp`), `unit_party_sanders.c` | 6 hooks → direct calls (`mario_pouch.c` pouchGetItem / pouchCheckItem / pouchRemoveItem, `swdrv.c` swSet, `msgdrv.c` msgSearch, sanders' `_get_bomb_hit_position` fix written into the file). itemdrv.c / mobjdrv.c give `ap_itemGetFieldWork` / `ap_mobjGetFieldWork` (`AP_MOD`) for their static `work[0]`; the shop's work is phase 7's `evtShopGetWork()`; cooksanity's index is `ap_tracker_IngredientIndex` (ap_tracker.c's copy of the table, now public) |

* **10 hooks gone** from `dol_hooks.txt` (msgSearch, pouchGetItem, msgAnalize, msgWindow_Entry, pouchRemoveItem,
  pouchCheckItem, sanders' bomb position, swSet, npcNameToPtr, animPoseMain) and their `AP_DOL_HOOK` lines from the
  archive's init/OWR.cpp and init/main.cpp. `mod_api.txt`: `ap_gState`, `ap_pouchRemoveDiscardedItem` (itemdrv.c
  calls `ap_items_PouchRemoveDiscardedItem`), `ap_owr_numericInput` (ap_misc.c reads `ap_numericInput`),
  `ap_owr_cookGiveItem` and `ap_owr_checkRecipeGoal` (gor_ap_01.c uses `ap_cookGiveItem`, `ap_items_CheckRecipeGoal`,
  both in `dol_force_active.txt`) are gone; nothing new was needed (the ported C calls no C++).
* `mod.h` no longer pulls in `ap/state.h` and `ap/misc.h`: the 14 files that used misc.h's natives through it include
  it themselves.
* `printf.cpp` stays (the remaining C++ calls `ap_snprintf`; the decomp's MSL has no snprintf and `__pformatter` is
  static there). The C uses `ap_util_snprintf`: `vsprintf` into 256 bytes, then snprintf's cut and return value.
* ttyd-tools → decomp: the mod's `MessageData.command_count` (0x10) = `MsgWinData.nextEntry`, not `charCount`: the
  `<numselect>` insert overwrites entry 0 and sets `nextEntry` to 1 (kept as it is: that is how msgWindow_Entry finds
  the 0xFFF0 entry); `TextCommand` flags/type/char_or_param1/param2/param3 = `MsgChar` value/glyph/x/y/iconY; the
  mod's `Window.alpha` (0x4) = `WindowEntry.priority`, `Window.param` = `type`, `msgData` = `userdata`, `mainFunc` =
  `main`; `windowDispGX_Waku_col`'s (camera, &color, x, y, w, h, curve) = the decomp's (x, y, w, h, curve, 0, color);
  `SmartAllocationData` pNext/pPrev/usedSize = `smartEntry` next/prev/size, `SmartWork` pFirstUsed/pFirstFree =
  `allocHead`/`head`; `HeapInfo`/`ChunkInfo` = OSAlloc's `HeapDesc`/`Cell`; item work entries' `collectFlag`, `mode`
  (`ITEM_MODE_GET`); map objects' `animName`, `state` (0x1DC), `flagVar` (0x1E4); `SQUARE_DIAMOND_BADGE_P` (the
  Briefcase) = `ITEM_UNUSED_DEFEND_BADGE_P`, `INVALID_ITEM_PAPER_0053/0054` = `ITEM_GOLDBOB_GUIDE_2/3_UNUSED`,
  `INVALID_ITEM_006F-0071` = `ITEM_FREE_SLOT_1-3_UNUSED`; `MENU_UP/DOWN_POINTER` = `ICON_ARROW_UP/DOWN`;
  the received-item index (marioSt + 0xC78) = `gp->gSW[1792]` as a u32, the dirty flag GSW(1696) = `gp->gSW[1696]`.
* Behaviour notes: the state is zeroed on allocation (the C++ `new Mod()` left `iraiItem`, `msgWorkUnused` and the
  boss loadouts past the file's count uninitialised); the error notes' state starts zeroed (the C++ heap object's
  buffer pointer was uninitialised); pouchGetItem stays vanilla while `ap_state()` is NULL (before boot, when the hook
  wasn't set). The other hooks were set at boot too and now run from the start, which changes nothing before a file
  loads.

## Phase 8b: done (2026-11-28)

| Mod source | Now | Notes |
|---|---|---|
| `OWR.cpp`: ResetOriginalKindMap, ReserveAreaTables, RegisterOriginalKind, ApplyEnemyGroup(s), ApplyBossGroups, LookupOriginalEntry, GetFieldBattleLevel; OWR.cpp / OWR.h's Crump party, champion / zako stages and SwapBossStage | `src/ap/ap_randomizer.c`, `include/ap/randomizer.h` (`ap_randomizer_*`, `ap_GetFieldBattleLevel`) | `area_api.c` calls `ap_randomizer_*` (`ApGroupRange` moved into randomizer.h); npcdrv.c's two badge checks call `ap_GetFieldBattleLevel` by its C name |
| `OWR.cpp`: BtlUnit_Entry_Hook, ExecAllUnitBattleEndEvent_Hook, ScaleUnitStats, NativeBossStats, GetData_FromTable, PartyLvPowerReference, AlterDamageCalculation, the scale-exclusion tables, ApplyBossScriptPatches | `src/ap/ap_scaling.c`, `include/ap/scaling.h` (`ap_scaling_*`) | |
| `OWR.cpp`: InterruptStopHook, BattleCheckConcludedHook, IsFirstStrikeUnsafe, btlseqFirstAct_Hook, npcSetupBattleInfoHook | `src/ap/ap_battle_hooks.c`, `include/ap/battle_hooks.h` (`ap_battle_*`) | BattleCheckConcluded keeps phase 4's `ap_client_teleport_TakeForcedBattleEnd` first |
| `OWR.cpp`: BattleInit_Hook, BattleEnd_Hook | `battle.c` | BattleInit calls `ap_unit_packs_OnBattleInit` then the game's body; BattleEnd the game's body then `ap_unit_packs_OnBattleEnd` (the C++ order) |
| `source/ttyd/battle_unit.cpp` (+ battle_unit.h's GetEnemyYPosition, GetEnemyXPosition, GetBossMsgMap) | `src/ap/ap_unit_stats.c`, `include/ap/unit_stats.h` (`ap_unit_stats_*`) | the C++ `RelId` enum is `AP_REL_*` per version (US has no dig/qiz, PAL adds tst); in `mod_port.json`; the archive's battle_unit.h keeps the inline helpers (no C++ callers left) |

* **9 hooks gone** from `dol_hooks.txt` (BtlUnit_Entry, _ExecAllUnitBattleEndEvent, npcSetupBattleInfo,
  BattleCalculateDamage, btlevtcmd_InterruptStop, BattleCheckConcluded, btlseqFirstAct, BattleInit, BattleEnd) and
  their `AP_DOL_HOOK` lines and trampolines from the archive's init/OWR.cpp and OWR.cpp / OWR.h. Each wrapper calls
  the C, which calls `ap_vanilla_F`; `_ExecAllUnitBattleEndEvent` (a full replacement in the C++) is the game's
  function again with its one AP change written in: the event comes from `ap_scaling_BattleEndEvent` (a randomized
  boss runs the replaced boss's).
* `mod_api.txt`: `ap_owr_ReserveAreaTables`, `ap_owr_ApplyEnemyGroups`, `ap_owr_ApplyBossGroups`,
  `ap_GetFieldBattleLevel` and the `ApGroupRange` typedef are gone; nothing new (the ported C calls no C++). The C++
  calls `ap_randomizer_ResetOriginalKindMap` (OWR::OnModuleLoaded) through `extern "C"` in OWR.h. No
  `dol_force_active.txt` additions (no REL-only functions).
* **A game file can't read an `src/ap` global directly:** game units compile with `-sdata 48`, so a small extern
  (`ap_ghost_state`) gets an r13-relative access the `-sdata 0` definition can't satisfy (link error "Small data
  relocation"). npcdrv.c calls `ap_battle_NpcSetupBattleInfo` instead of testing the ghost state itself.
* battle_stage.c's static `screen_wp` (the mod's `main_tou_gamen_screen_wp`) stays static (tou_03.c has its own):
  `ap_BattleStageClearScreenWork` (`AP_MOD`) clears it for the stage swap.
* ttyd-tools → decomp: BattleWorkUnit `true_kind` = `initialKind`, `current_kind` = `currentKind`, +0xC =
  `alliance`, +0x104 = `attributeFlags` (0x20000 `kInactive`), +0x10C = `currentHp`; BattleWork +0xEF4 = `flags`
  (0x10 `BATTLE_FLAG_ESCAPED`, 0x20 `BATTLE_FLAG_INTERRUPT_STOP`), +0x2738 = `fbatInfo` (+8 `firstAttack`); EvtEntry
  +0x160 = `unitId`; BattleWeapon `damage_function(_params)` = `hpDamageFn` / `hpDamageWork`, `target_property_flags`
  0x100000 = `TARGET_PROP_RECOIL`, `item_id` = `itemId`; `BattleSetupWeightedLoadout` = `NpcBattleSelect`
  (`group_data` / `stage_data` = `groupSetup` / `stageData`); BattleStageData `current_stage_data_dir` =
  `specificStageDataDir`, `num_props` / `props` = `numObjects` / `objects`, `bg_b_scroll_evt_code` /
  `bg_b_rotate_evt_code` = `bgBEvt` / `bgCEvt`; BattleStageObjectData `type` = `spawnSpecialUnitType`;
  BattleUnitSetup `addl_target_offset_x` = `hitOffsetX`; BattleGroupSetup `unk_1c` = `reserved_1C`; kind
  `data_table` (DataTableEntry id/data) = `dataTable` (BattleDataEntry tag/data); `msgWork[60]` (table 15's first
  word) = `msgGetWork()->entries[15].length`.
* Kept as the C++ had them: the mod's unit levels are signed (`int8_t`; the C records them through `s8` where the
  C++ widened them), the HP nerf ratios truncate (`origHp * nativeHp / 31` etc.), the party-level ATK rescale rounds
  half up (`(param * atk + native / 2) / native`, at least 1 for a non-zero param, at most 99).

## Phase 8c: done (2026-11-28)

| Mod source | Now | Notes |
|---|---|---|
| `mod.cpp` (updateEarly, draw), `init/main.cpp` (initMain), the OWR constructor (`init/OWR.cpp`), `OWR.cpp` OWR::Update | `src/ap/ap_main.c`, `include/ap/main.h` (`ap_main_Init`, `ap_main_StMain`) | **boot:** mariost.c's marioStInit calls `ap_main_Init()` and then its own `seqSetSeq(SEQ_LOGO)`, where it called `ap_boot` (the same moment). The order is initMain's: the state, the error notes, the OWR constructor's music shuffle, map markers, item table and client mailboxes, then the unit stubs, the ghosts and `fontmgrTexSetup`. **frame:** marioStMain calls `ap_main_StMain` (heap check, the update, tracker panels, ghosts, the four `dispEntry`s, then `ap_vanilla_marioStMain`) |
| `OWR.cpp` seqSetSeqHook, seq_gameInitHook, _load_Hook, logoSkip, OSLinkHook / OnModuleLoaded, SequenceInit, GSWF_ARR | `src/ap/ap_seq.c`, `include/ap/seq.h` (`ap_seq_*`) | called by seqdrv.c, seq_game.c, seq_mapchange.c, seq_logo.c and OSLink.c |
| `OWR.cpp` getDestination, entranceSequenceUpdate, setFirstVisitSW, kErFirstVisitRooms | `src/ap/ap_entrance.c`, `include/ap/entrance.h` | |
| `OWR.cpp`: the RTA timer, run integrity, wall clock, credits results, paper-mode persistence, MarioEntryHook, DVDMgrOpenHook | `src/ap/ap_rta.c`, `include/ap/rta.h` (`ap_rta_*`) | called by mario.c marioEntry and dvdmgr.c DVDMgrOpen |
| `OWR.cpp`: WinItemMainHook, WinLogMainHook, the tracker hint and screen, the warp scripts and user funcs; `customWarp.h`; the marker copy (`init/OWR.cpp`) | `src/ap/ap_screens.c`, `include/ap/screens.h` | called by win_item.c and win_log.c; `mobj_save_blk_sysevt` is global under `AP_MOD` (evt_mobj.c) |
| `OWR.cpp`: deathlink_evt, deathLinkSafeToTrigger, the game-over check | `src/ap/ap_deathlink.c`, `include/ap/deathlink.h` | seqdrv.c gives `ap_seqGetState()` (`AP_MOD`) for its static `seqWork.state` |
| `OWR.cpp`: DisplayStarPowerOrbs, DisplayStarPowerNumber, SetMaxSP | `src/ap/ap_star_power.c`, `include/ap/star_power.h` | called by statuswindow.c (gaugeDisp, statusWinDisp) and mario_pouch.c pouchGetStarStone; the last `mod_api.txt` entry (`ap_DisplayStarPowerOrbs`) is gone |
| `OWR.cpp`: psndBGMOn_f_d_Hook and the SFX hooks; `init/OWR.cpp`: the music shuffle | `src/ap/ap_sound.c`, `include/ap/sound.h`; pmario_sound.c | `__psndSFXOn` / `psndSFXOff` call `ap_ghosts_OnLocalSfx*` themselves (they read the static `pssfx`); `SoundBGMEntry` moved into pmario_sound.h, and psbgmlist's 262 entries are checked there |
| `OWR.cpp`: partySetForceMoveHook, evtMarioSetPoseHook, evtPartyJumpPosHook | `src/ap/ap_field_fixes.c`, `include/ap/field_fixes.h` | called by party.c, evt_mario.c and evt_party.c |
| `init/OWR.cpp`: ApplyItemDataTablePatches | `src/ap/ap_item_data.c`, `include/ap/item_data.h` | `partnerBattleWeaponArr[i * 4 + j]` = `winPartyDt[i].waza[j]` (the waza tables in that order). For the generator's state, MSL rand.c gives `ap_randGetSeed()` (`AP_MOD`); the C `srand`s the seed, then restores the old state |
| `init/OWR.cpp`: the fast-travel markers (tubuDt 64, 91, 92) | `win_log.c` tubuDt (`#ifdef AP_MOD` entries) | a source edit instead of the boot write. `ap_winLogTubuDt()` gives ap_screens.c the table; `ApMapMarker` moved into `include/ap/tracker.h`; `ap_rshNode` / `ap_las_09Node` are dropped |
| `init/gamePatches.cpp` (debug mode from boot) | seq_title.c: `work2` starts with `debug = -1` (`AP_MOD`) | titleInit already set it; the static initialiser covers boot to the title (error_handler.c's crash screen) |
| `ap_dol.cpp` (ap_boot: the .ap_bss clear, the ctor loop, mod::main) | gone | nothing calls it, and the .ap section is empty |

* **All 18 hooks are gone** from `dol_hooks.txt`: OSLink, seq_logoMain, seq_gameInit, seqSetSeq, partySetForceMove,
  evt_mario_set_pose, evt_party_jump_pos, statusWinDisp, pouchGetStarStone, winItemMain, winLogMain, marioEntry, _load,
  __psndSFXOn, psndSFXOff, DVDMgrOpen, psndBGMOn_f_d and marioStMain. Each `ap_hook_F` pointer and its dispatch is now a
  direct call, and the C calls `ap_vanilla_F` (the 8b convention).
* **The two lists are empty.** `dol_hooks.txt` and `mod_api.txt` have no entries; mod.h keeps its `>` includes.
* **The archive's AP_DOL_HOOK installs went with their files.** The six sources above are in `mod_port.json` whole
  (not edited). build_dol_obj.py now builds only printf.cpp, patch_ih.S, all_source/cxx.cpp, patch.cpp and the runtime
  asm. gc-sections drops all of them, so `ap_mod.o`'s `.ap` is 0 bytes. The object still carries undefined symbols
  (`ap_boot` from its `-u` root, for one), which mwld ignores.
* **No C++ is left in the link.** No mangled symbol remains in MarioSt.elf on any version, and `dol_force_active.txt`
  needed nothing new (no REL-only functions).
* The only `ap_hook_` left is phase 6's C-to-C `ap_hook_animPoseRecolor` (animdrv.c, set by `ap_ghosts_Init`).
* **Kept as the C++ had them:**
  * With no Star Power yet (maximum 0), or with the status window off screen (y outside 100..330), the HUD isn't
    drawn at all: the C++ hook returned before calling the game's.
  * The hooks now run from boot, not from initMain. seqSetSeq, DVDMgrOpen and psndBGMOn_f_d check `ap_state()` for
    the pre-boot case; the other hooked functions aren't reached before boot.
* **Differences from the C++:**
  * The C++ partySetForceMove hook had the wrong signature (three floats), so the game's `s32 frames` in r4 reached
    the game as whatever r4 held after the hook's own calls. The C passes it.
  * The C++ statusWinDisp hook called the game's function without its (unused) arguments.
  * The `new Mod()` object (a few bytes of the default heap) is gone.
  * JP's image is 0x620 bytes bigger than in 8b.
* ttyd-tools → decomp:
  * WinPauseMenu `itemMenuState` / `itemSubmenuId` / `itemsCursorIdx` / `keyItemIds` = `item.state` / `item.mode` /
    `item.cursor` / `item.skip`; `logMenuState` / `mapCursorIdx` = `log.state` / `log.mapSel`; `buttonsPressed` =
    `buttonTrg`.
  * `win_log::mapMarkers` = win_log.c's `tubuDt` (`isLocation` = `big`, `unk_0x05` = `type`).
  * `Player::prevFollowerId` = `prevPartyMemberId[1]`; EvtEntry `sleepTimeMs` = `userdata[0]`;
    `g_StatusWindowWork + 0x24` = `wp->y`; the FieldBattleInfo at fbat + 0x30 = `fbatGetPointer()->info.result`.
  * `main_psbgmlist` = `psbgmlist` (`filename` = `path`); `main_next` = MSL rand.c's `next`;
    `main_mobj_save_blk_sysevt` = `mobj_save_blk_sysevt`; `msgWork[4 * i]` = `msgGetWork()->entries[i].length`.
  * The mod's custom icons (IconType AP_ITEM .. SAVE_BLOCK) = `include/ap/icons.h` (after JP's 536 icons, US's and
    PAL's 572); `RelId::END` = `AP_REL_ID_DMO + 3`.

**What phase 9 still has to remove:** only the bridge; no logic is left in C++.
* `ap_mod.o` and `--ap-mod`. configure.py's AP switch is still `config.ap_mod_obj`: it turns on `-DAP_MOD` for
  every source and the `src/ap` build, so phase 9 needs a plain AP option in its place. Then ship.py's `build_mod`,
  `mod_port.json`, the archive's `build_dol_obj.py` run and devkitPPC can go.
* `mod_api.txt`, `mod_api.py` and `include/ap/mod.h`. About 50 files include mod.h for its three includes: give them
  `ap/area_api.h` or `<dolphin/gx.h>` directly.
* The `ap_vanilla_` layer. About 60 game functions are still split into `ap_vanilla_F` + `F` (the wrappers of phases
  1-8c): fold each AP call into the function, then drop `dol_hooks.txt`, `dol_hooks.py` and the "the mod's hook"
  comments.
* `addr2sym.py`, `ap_ldscript.py` (and its `.ap` placement), `ap_relink.py`, `mod_lst.py` and `ap_dol_refs.inc`.
* Optional:
  * `-sdata 0 -sdata2 0` for src/ap (there's no GCC object to link against any more).
  * The `ApState` layout asserts measured against the C++ StateManager can go (the layout isn't client-visible);
    APSettings' asserts stay.
  * `ap_hook_animPoseRecolor` as a direct call.

## Phase 9: done (2026-11-28)

**The bridge is gone.** Nothing builds from the archive (`ap-proto/rel` stays as a read-only reference) and no GCC,
devkitPPC or C++ is involved: the AP build is the decomp's mwcc build with `AP_MOD`.

| Removed | Now |
|---|---|
| `ap_mod.o` (printf.cpp, patch_ih.S, cxx.cpp, patch.cpp, the runtime asm, `-u ap_boot`), `configure.py --ap-mod OBJ` / `--ap-mod-lst` | `configure.py --ap` (`config.ap_build`): `AP_MOD` for every source, `src/ap/*.c` in main.dol, the areas' `<area>_ap*.c`, unit packs, split RELs. `--ap-strip` stays (`ap/dol_roots.txt`) |
| ship.py's `build_mod` (the archive's `build_dol_obj.py` and its `--exclude`), `--mod`, the `mod_api.py` step | ship.py runs `configure.py --ap` + ninja; its steps are renumbered 1-6 |
| `ap/mod_port.json`, `ap/mod_api.txt`, `ap/tools/mod_api.py`, `include/ap/mod.h` | the 103 files that included mod.h include `ap/area_api.h` (the 49 that use its names, and tou_ap.h, whose area sources do; nok_ap.h takes `<dolphin/types.h>`) or nothing (objects checked equal with mod.h's includes put back) |
| `ap/dol_hooks.txt`, `ap/tools/dol_hooks.py` | the `ap_vanilla_` layer folded (below) |
| `ap/tools/ap_relink.py`, `addr2sym.py`, `mod_lst.py`; ap_ldscript.py's `.ap` section, `_stack_end` after it and the alias block | `ap_ldscript.py <lcf> -o <out> [--roots]` only edits FORCEACTIVE (`ap/dol_force_active.txt`, kept: the area RELs' DOL imports). The AP C was never in `.ap` (it links into the game's sections), so `_stack_end` is dtk's `_f_sbss2 + SIZEOF(.sbss2)` again: the same address the empty `.ap` gave |
| `ap_hook_animPoseRecolor` | `ap_ghosts_Recolor` (direct call from animdrv.c's two materialProc paths); it returns NULL until `ap_ghosts_Init` (a `recolorOn` flag where it set the pointer) |

`SymbolTable` moved from ap_ldscript.py into dol_symbols.py (ship's step 5 uses it; patch_site.py imported it there
until the cleanup deleted it). dol_roots.py no longer reads the mod's object, lst or subrels. verify_area.py (deleted
in the cleanup) kept its own copy of mod_api.py's `mod_symbols`.

**The `ap_vanilla_F` layer** (70 bodies in the source, 61 of them symbols in 8c's ELF). The game's function is its body again, with the AP call in `#ifdef AP_MOD` at the
point the wrapper made it (first: after the declarations, or as the first declaration where an initializer would
otherwise run before it; last: before the closing brace or the single `return`). AP functions that wrapped the
body became hooks with the same effect: `BOOL` "go on" / "handled" results, in/out arguments
(`ap_seq_SetSeq(seq, &map, &bero)`, `setup = ap_battle_NpcSetupBattleInfo(setup)`, `mode = ap_mirror_CullMode(mode)`),
split before/after parts (`ap_seq_BeforeLoad` / `ap_seq_AfterLoad`, `ap_mirror_ImageDrawBegin` / `End` with an
`ApMirrorImageDraw` on the caller's stack, `ap_star_power_GetStarStone(id, maxSP)`).
* **Folded (53):** camShiftMain, mot_plane, mot_plane_post, mot_roll, battleAcMain_ShotTarget, marioGetStick, camMain,
  dispDraw, test_kururing_mapdisp, imgDisp, imgDisp_ProjPlane, imgCapture_Prim, GXSetCullMode, GXSetTexCopySrc, calc3D,
  btlevtcmd_BtlStageObjSetRotate / GetRotate (mirror mode); btlevtcmd_InterruptStop, btlseqFirstAct,
  npcSetupBattleInfo, BattleInit, BattleEnd; animPoseMain, npcNameToPtr; animPoseAutoRelease; npcDelete,
  npcDeleteGroup, npcWaitAllInitEvtEnd; msgWindow_Entry; seqSetSeq, seq_gameInit, seq_logoMain, _load; swSet;
  pouchGetStarStone; mobj_kururing_floor; DVDMgrOpen, marioEntry; marioStMain; partySetForceMove,
  evt_mario_set_pose, evt_party_jump_pos; door_entry, evt_door_param; psndBGMOn_f_d, __psndSFXOn, psndSFXOff;
  statusWinDisp; winItemMain, winLogMain; _get_bomb_hit_position; smartAlloc, smartFree (identity wrappers).
* **Helpers kept (17)** where the AP code calls the game's body with other arguments, several times, without its AP
  part, or through a function pointer: `<F>_vanilla` in AP builds (`#ifdef AP_MOD` on the definition line; other
  builds keep the game's name and linkage), and F is the AP's, under `#ifdef AP_MOD`: pouchGetItem, pouchCheckItem,
  pouchRemoveItem (the full-pouch discard), msgSearch, msgAnalize, BtlUnit_Entry, BattleCalculateDamage,
  BattleCheckConcluded, animPoseDrawMtx (the boss previews), _animPoseDrawMtx (static: the wrapper keeps the tracker
  tint and the AP PROF counters around the whole body), npcExecAllInitEvt (also run from npcWaitAllInitEvtEnd),
  evt_npc_setup / set_tribe / slave_entry / set_anim (callWithArgs), OSLink (the unit packs link without the
  per-area reset).
* The folds keep the linkage the game had (`static` for btlseqFirstAct, calc3D, __psndSFXOn, statusWinDisp, imgDisp,
  imgDisp_ProjPlane, imgCapture_Prim, door_entry, _get_bomb_hit_position, ...: checked against `main`).
* **Where the order moved (no behaviour change):**
  * imgCapture_Prim: the capture flag is set after the inactive-shadow early return (it only steers
    GXSetTexCopySrc, which that path doesn't reach), instead of set and restored around it.
  * evt_door_param and btlevtcmd_InterruptStop: the AP call runs after the native's declarations, whose
    initializers only read arguments (`evtGetValue`) and `_battleWorkPointer`.
  * evt_mario_set_pose, btlseqFirstAct, marioEntry: after a pointer copy (`marioGetPtr()`, `wp->fbatInfo`, `mp`).
  * psndBGMOn_f_d: the "jingles only" check after the three FAKE parameter copies.
  * __psndSFXOn and marioGetStick: the AP part only at the final return; the early returns are the ones the wrapper
    skipped too (`-1`; forced movement, where `ap_mirror_MarioStick` changes nothing).
  * _get_bomb_hit_position: the Blooper check uses the body's own target unit (the wrapper looked it up again and
    returned on NULL, which the body had already dereferenced).
* The game files' AP prototypes for mirror mode (GXGeometry.c, GXFrameBuf.c) are under `#ifdef AP_MOD`.

**Results:** ship.py ok on all three (JP 34, US 32, EU 35 REL patches, 150 packs, 565 item words); no new
warning kind. No `ap_vanilla_`, `ap_hook_` or bridge symbol in MarioSt.elf; the only names gone besides those are the
AP functions replaced above (`ap_seq_Load`, `ap_mirror_ImageDraw`, `ap_ghosts_AutoRelease`, the three
`ap_field_*` wrappers, `ghostRecolor`) and renumbered function statics. main.dol is 1696 (US) / 1664 (EU, JP)
bytes smaller than 8c and the arena starts 0x680 lower on all three (the wrappers' code); the REL buffer is
unchanged (230 / 230 / 229 KiB). The GSW 0 scan is unchanged (tou_01 init_bijyo, seq_e3, comments).

**Not done in phase 9 (optional in 8c's list):** small data for src/ap, the `ApState` asserts against the C++
StateManager, the porting tools that read the archive. All three are done in the cleanup below.

**Vanilla build:** `configure.py --version G8ME01` (no `--ap`, separate build dir) still doesn't link: 36 objects
fail as they did before this phase (area scripts whose AP-sized forward declarations get too many initializers
without `AP_MOD`, evt_shop.c's `ap_buy_evt_evt` and evt_bero.c's `ap_bero_las_deny` used outside `AP_MOD`). Every
file phase 9 folded compiles without `AP_MOD`.

## Cleanup: done (2026-11-28)

**Small data in src/ap.** configure.py's `ap_c_cflags` lose `-sdata 0 -sdata2 0`: src/ap builds with the game's
`-sdata 48 -sdata2 6` (`cflags_sdata`), so its small globals sit in `.sdata`/`.sbss`/`.sdata2` with the game's and a
game unit can read one r13-relative (US: 15 objects / 265 bytes in `.sdata`, 114 / 667 in `.sbss`, 346 / 1413 in
`.sdata2`). The SDAs stay well inside their 64 KiB: `.sdata`+`.sbss` end 0x2A8C (US), 0x2CD4 (EU), 0x2674 (JP)
above `_SDA_BASE_`, `.sdata2`+`.sbss2` 0x2B4C / 0x2BEC / 0x2684 above `_SDA2_BASE_`. Smaller code (r13/r2-relative
loads in place of `lis`/`addi` pairs): main.dol is 2240 (US) / 2336 (EU, JP) bytes smaller, the arena starts 0x8C0
(US) / 0x920 (EU) / 0x900 (JP) lower; the REL buffer is unchanged (230 KiB). Every main.dol address after `.text`
moves with it, including the four client-table symbols (`marioSt`, `psnd`, `mario:mp`, `animdrv:work`) and
`itemDataTable`: the client and Rom.py take them from `dol_symbols.json` / the disc's APSY table, as after any
build; nothing the client reads is AP data outside the fixed low-memory block (`include/ap/lowmem.h`).
* The one accessor the 8b lesson added, `ap_battle_NpcSetupBattleInfo`, is gone: npcdrv.c's npcSetupBattleInfo
  tests `ap_ghost_state->selfGameRole` itself (`ap/ghosts.h`). `ap_seqGetState` stays: seqdrv.c's `seqWork` is
  static, which small data doesn't change; so do the game-side accessors for other statics (`ap_msgButtonTrg`,
  `ap_winLogTubuDt`, `ap_mobjGetFieldWork`, ...).

**ApState asserts.** The ten asserts that measured `ApState`, `ApEnemyLoadout` and `ApEntranceData` against the C++
StateManager are gone, and so is `msgWorkUnused` (17 unused words kept only for the C++ offsets: 68 bytes of default
heap). Only the AP C uses the state, through the struct: the client doesn't read it, and the disc tables
(enemies.bin, bosses.bin, warp.txt) are parsed field by field. APSettings' asserts stay (Rom.py writes it at
`AP_SETTINGS_ADDR` and the client reads and writes its bytes), as do the ghost structs' (the client writes them).
Comments that named the C++ StateManager/OWR as the live counterpart now don't (state.h, ap.h, ap_state.c,
ap_party.c, boss_script.h, tou.c); "ported from OWR.cpp" provenance comments stay.

**Archive tools deleted:** port_subrel, verify_area, verify_port, lstmap, modevt, subrel_prune, area_groups,
patch_site, deadcode, dis.sh, and with them what only they used: patchview (the archive's lst, lstmap/evtdis),
subrel_unroll (verify_area), remap_offsets (lstmap; item_anchors.py replaced it), `ap/port/*.accept`
(verify_area's reviewed differences), `ap/dol_dead.txt` (deadcode's output) and dol_symbols.py's `VANILLA_ELF`
(patch_site's). None was a step of ship.py, configure.py or tools/project.py, or used by the apworld. Kept:
evtdis.py (disassembles a PLF's scripts; its lst lookup is gone, statics are `<unit>:<name>`), srcedit.py with
fix_sizes.py and us_edit.py (script edits in the sources). README's tools table, GUIDELINES and the source comments
that named a deleted tool are updated.

**Results:** ship.py ok on all three (US 32, EU 35, JP 34 REL patches, 150 packs, 565 item words); no new warning
kind. nm against phase 9: the same functions but `ap_battle_NpcSetupBattleInfo`; data symbols move between
sections (17 `.rodata` constants into `.sdata2`, AP globals into `.sdata`/`.sbss`) and the `...bss.0` /
`...rodata.0` anchors of src/ap go. The GSW 0 scan is unchanged.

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
