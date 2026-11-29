// AP: the enemy and boss randomizers' rewrite of an area's battle groups (src/ap/ap_randomizer.c; ap/archive/PLAN-mod-port.md
// phase 8b). Ported from TTYDAP rel/source/OWR.cpp (ResetOriginalKindMap, ReserveAreaTables, RegisterOriginalKind,
// ApplyEnemyGroup(s), ApplyBossGroups, GetFieldBattleLevel).
//
// As an area REL loads (its _prolog, src/ap/area_api.c) its formations get the units of their loadout (enemies.bin,
// bosses.bin; include/ap/state.h) and each slot records the vanilla unit it replaced: stat scaling
// (include/ap/scaling.h) gives the replacement that unit's HP, level, DEF and ATK.

#pragma once

#include <dolphin/types.h>

struct BattleGroupSetup;
struct BattleUnitKind;
struct BattleUnitSetup;
struct NpcBattleSelect;

/** mod::battle_unit::BattleGroupIndexRange: the area's group indices, start..end inclusive. */
typedef struct ApGroupRange {
    s32 start;
    s32 end;
} ApGroupRange;

/** A battle slot and the vanilla unit it replaced (OrigKindEntry). */
typedef struct ApOrigKindEntry {
    struct BattleUnitSetup* setup;
    struct BattleUnitKind* kind;
    s32 maxHp;  // the vanilla unit's native max HP
    s32 level;  // and level
    BOOL boss;  // a boss slot (boss randomizer)
} ApOrigKindEntry;

/** A new area REL (before its _prolog): the slots of the outgoing area are stale. */
void ap_randomizer_ResetOriginalKindMap(void);
/** The area's tables, sized from its group counts (before the two below). */
void ap_randomizer_ReserveAreaTables(s32 enemyGroups, s32 bossGroups);
/** groups[i] for i in range: the area's entries of the battle group list. */
void ap_randomizer_ApplyEnemyGroups(struct BattleGroupSetup* const* groups, const ApGroupRange* range);
/** groups[i] / setups[i] for i in range: the area's entries of bossGroupList / bossSetupList. */
void ap_randomizer_ApplyBossGroups(struct BattleGroupSetup* const* groups, struct NpcBattleSelect* const* setups,
                                   const ApGroupRange* range);
/** The slot's record, NULL if the randomizer didn't place a unit there. */
ApOrigKindEntry* ap_randomizer_LookupOriginal(struct BattleUnitSetup* setup);

/** The level field badge checks compare with Mario's (npcdrv.c): the group's scaled level when stat scaling will
 *  change it in battle (BtlUnit_Entry has not run yet), else its first unit's; 255 for an empty group. */
s32 ap_GetFieldBattleLevel(struct BattleGroupSetup* group);
