// The jon area's AP code (rels/jon/src/jon_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_jon_area_groups;

// rels/jon/src/jon_ap.c
USER_FUNC(ap_jon_FloorEnemyInfo);
USER_FUNC(ap_jon_FloorEnemyBattleInfo);
USER_FUNC(ap_jon_BonetailRoar);  // dispatch: evt_snd_sfxon_3d_ex | NOP
