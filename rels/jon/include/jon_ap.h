// The jon area's AP code (rels/jon/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */
extern const ApAreaGroups ap_jon_area_groups;

// rels/jon/ap/jon_ap.cpp
USER_FUNC(ap_jon_FloorEnemyInfo);
USER_FUNC(ap_jon_FloorEnemyBattleInfo);
USER_FUNC(ap_jon_BonetailRoar);  // dispatch: evt_snd_sfxon_3d_ex | NOP
