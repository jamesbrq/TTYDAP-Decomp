# Plan: replace custom.rel/custom2.rel with unit packs built from the decomp

Status (2026-11-25): built with loading at battle start, not yet tested in game.

* `ap/unit_ids.json`: unit id -> unit symbol and the area copy each pack is built from (checked
  against custom.rel/custom2.rel: every unit-specific symbol is byte-identical), plus "extras" (the
  boss scripts `boss_script.cpp` patches, static in the decomp: unit + local symbol).
* `ap/tools/unit_packs.py`: 142 packs (163 unit ids) in `build/G8ME01/ap_packs`, plus the field
  table `ap_unit_info.inc` for the mod. Packs import only vanilla DOL symbols (module ids 0x2000+).
* Mod (TTYDAP sandbox): `source/unit_packs.cpp`, `include/unit_packs.h`. `GetUnitKindById` returns
  the loaded unit during a battle and a field stub otherwise; hooks on `BattleInit`/`BattleEnd`
  (init subrel) load the group's packs, swap stubs for real units, and undo it after. Per-load
  patches: Crump's tutorial removal, Doopliss without Vivian's comeback (was jin's subrel). No
  custom RELs, no VM system; subrels are built with `-DAP_DOL` too.
* Apworld: `data/units/pack000..141.rel` under `/mod/units/`; custom.rel/custom2.rel not shipped.

## What the two RELs are

`custom.rel` (1.1 MB) and `custom2.rel` (790 KB) hold copies of battle units from every area, so
the enemy and boss randomizers can put any unit anywhere: 106 regular enemies (module 0x28) and
65 bosses (module 0x29). Both stay loaded the whole game. That's about 1.4 MB of code and data,
plus about 470 KB of relocations; on console they're paged through the mod's VM system
(`vm_*.cpp`, a DSI handler). Their source isn't in the TTYDAP repo, only the built files, and they
exist for US only.

The decomp has every one of these units as its own source file (`rels/<area>/src/unit/unit_*.c`,
386 files, many duplicated per area). Of the 163 units the mod uses:

* 128 depend only on the DOL;
* 35 depend on siblings in the same family (Cortez + weapons, Gloomtail/Hooktail parts, the X-Naut
  groups, Magnus + fists, Mister Mite + satellites, Shadow Sirens + zoom helpers, ...).

Sizes: 2–25 KB for most units, up to ~55 KB for the largest bosses.

## Design

### Unit packs

One small REL per unit family (about 130 packs), built by the decomp from the same objects as the
vanilla area RELs, so they match vanilla behaviour exactly. Each imports only the DOL (which now
includes the mod). Because they're built from source, they exist for every version the decomp
builds (US, EU, JP).

### Field data in the DOL

What the mod needs outside battles is small: unit type, level, HP, height/width, and part 0's
model name and idle pose (BossPreview, OWR's group setup, FieldEnemy). The build generates a table
of these from the decomp sources (about 170 entries, a few KB) and puts it in the DOL.
`GetUnitKindById` keeps working for battles; field code reads the table.

### Loading

The mod loads the packs a fight needs, links them, applies its patches (stat scaling,
`boss_script.cpp`), points the battle group at the pack's `BattleUnitKind`, and unloads them
afterwards. Two possible timings:

1. **On area entry** (recommended first): load the packs for every randomized enemy placed in the
   area, next to the area's subrel, and free them on leaving. This matches when OWR patches groups
   today, so little mod logic changes. Peak cost: the area's enemy types, typically 50–200 KB.
2. **At battle start**: load only the fight's units (at most 5 + parts), typically 20–80 KB. This
   needs a hook in battle setup and DVD reads during the battle transition.

### What goes away

* `custom.rel`, `custom2.rel`: about 1.4 MB resident (1.9 MB on disc).
* `aplink.rel`'s custom-REL half (the las/tou part stays).
* On console, the VM paging system (`vm_customrel`, `vm_dsi`, `vm_prefetch`, `vm_ttyd`, about
  1,700 lines) and its page cache.

## Follow-up: the area RELs' own units

Battle units are about 45% of the area RELs' code and data (2.1 MB of 4.7 MB in total): 86% of
`jon` (the Pit), 80% of `tou2`, 58% of `las`. Once packs exist, area RELs can be built without
their units and load them as packs too, randomizer or not. In the Pit, that would mean holding a
floor's 1–3 units instead of 438 KB of them.

## EU and JP

* The packs and the field table are built per version from the decomp.
* The mod itself links against the decomp's symbols by name, so it builds for each version the
  decomp builds. The one exception is the 38 lst aliases for names the decomp keeps `static`.
  Making those symbols global in the decomp source removes the lst from the mod's DOL build
  entirely. This doesn't change any code or matching hashes, only symbol binding.
* What stays version-specific: the client's fixed RAM addresses and Rom.py's DOL file offsets.
  Those should come from the build's symbol map per version instead of constants.

## Open questions

* Load timing (above).
* Memory placement of packs: heap 0 like the subrels, or a reserved region, to avoid fragmentation
  when packs come and go every area or battle.
* The units' assets (models, animations) are separate files already loaded by name; packs don't
  change that.
