// AP: what the area RELs call in main.dol for the enemy and boss randomizers and the area-held pointers
// (src/ap/area_api.c, ported from TTYDAP rel/source/area_api.cpp). Area RELs link against main.dol, so their
// C and scripts use these by name.

#pragma once

#include <dolphin/types.h>
#include "evt/evt_cmd.h"
#include "driver/npcdrv.h"

/** An area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). A NULL table means
 *  the area has none. */
typedef struct ApAreaGroups {
    BattleGroupSetup* const* groups;    // battleGroupList[groupStart..groupEnd]
    s32 groupStart;
    s32 groupEnd;
    BattleGroupSetup* const* bosses;    // bossGroupList[bossStart..bossEnd]
    NpcBattleSelect* const* bossSetups; // bossSetupList[bossStart..bossEnd]
    s32 bossStart;
    s32 bossEnd;
} ApAreaGroups;

/** The randomizers' rewrite of the area REL that just loaded; the area's _prolog calls it. */
void ap_apply_area_groups(const ApAreaGroups* groups);

/** USER_FUNC(ap_evt_get_setting, offset, out): one byte of the AP settings block (include/ap/ap.h
 *  AP_SETTING_*). */
USER_FUNC(ap_evt_get_setting);

// Pointers into area RELs main.dol needs (it can't import REL symbols): the area sets them in _prolog and
// clears them in _epilog, so they're valid exactly while it is loaded.
extern BattleGroupSetup* ap_las17_groups[4]; // las_17's four groups (the field enemy randomizer keeps their order)
extern void (*ap_tou_ranking_reset)(void);  // the Glitz Pit ranking reset (the arena warp)
