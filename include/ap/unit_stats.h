// AP: the enemy and boss randomizers' per-unit tables (src/ap/ap_unit_stats.c; ap/archive/PLAN-mod-port.md phase 8b). Ported
// from TTYDAP rel/source/ttyd/battle_unit.cpp (the chapter stats, the ATK tables) and rel/include/ttyd/battle_unit.h
// (GetEnemyYPosition, GetEnemyXPosition, GetBossMsgMap). Unit ids are BattleUnitType numbers.

#pragma once

#include <dolphin/types.h>
#include "version.h"

// REL module ids (OSModuleInfo.id): the area RELs in name order from 1; JP and PAL have dig and qiz, PAL tst too
// (TTYDAP seq_mapchange.h RelId). Only the ids the randomizers test.
#define AP_REL_AJI 2
#define AP_REL_BOM 3
#if VERSION == VERSION_US
#define AP_REL_AREA_SHIFT 0 // no dig.rel
#else
#define AP_REL_AREA_SHIFT 1
#endif
#define AP_REL_DOU (5 + AP_REL_AREA_SHIFT)
#define AP_REL_EKI (6 + AP_REL_AREA_SHIFT)
#define AP_REL_GON (8 + AP_REL_AREA_SHIFT)
#define AP_REL_GRA (10 + AP_REL_AREA_SHIFT)
#define AP_REL_HEI (11 + AP_REL_AREA_SHIFT)
#define AP_REL_JIN (13 + AP_REL_AREA_SHIFT)
#define AP_REL_JON (14 + AP_REL_AREA_SHIFT)
#define AP_REL_LAS (16 + AP_REL_AREA_SHIFT)
#define AP_REL_MOO (17 + AP_REL_AREA_SHIFT)
#define AP_REL_MRI (18 + AP_REL_AREA_SHIFT)
#define AP_REL_MUJ (19 + AP_REL_AREA_SHIFT)
#define AP_REL_PIK (21 + AP_REL_AREA_SHIFT)
// after pik: JP and PAL have qiz.rel
#define AP_REL_TIK (24 + 2 * AP_REL_AREA_SHIFT)
#define AP_REL_TOU (25 + 2 * AP_REL_AREA_SHIFT)
#define AP_REL_TOU2 (26 + 2 * AP_REL_AREA_SHIFT)
// after tou2: PAL has tst.rel
#if VERSION >= VERSION_DEMO_EU
#define AP_REL_WIN 31
#else
#define AP_REL_WIN (28 + 2 * AP_REL_AREA_SHIFT)
#endif

/** A chapter's enemy stats for the enemy stat scaling (mod::battle_unit::BattleStatRelValues). */
typedef struct ApChapterStats {
    u32 rel;    // AP_REL_*
    s16 baseHp; // max HP of a scaled enemy
    s8 level;   // its level
} ApChapterStats;

/** The scaling stats of an area REL (OSModuleInfo.id), NULL for areas without them. */
const ApChapterStats* ap_unit_stats_GetBattleStats(u32 rel);
/** The ATK the randomizers give a boss's / an enemy's attacks when it fights elsewhere; -1 if it has none. */
s32 ap_unit_stats_GetBossAtk(s32 unitType);
s32 ap_unit_stats_GetEnemyAtk(s32 unitType);
/** A randomized enemy's height in its battle slot (fliers and ceiling units above the ground). */
f32 ap_unit_stats_GetEnemyYPosition(u8 id);
/** A randomized boss's x position in the boss slot; defaultX for units without their own. */
f32 ap_unit_stats_GetEnemyXPosition(u8 id, f32 defaultX);
/** The map whose messages a boss's scripts use (loaded into message table 15), NULL for non-bosses. */
const char* ap_unit_stats_GetBossMsgMap(u8 id);
