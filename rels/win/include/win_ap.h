// The win area's AP code (rels/win/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */
extern const ApAreaGroups ap_win_area_groups;

// rels/win/ap/win_ap.cpp
USER_FUNC(ap_win_BossReplaced);
