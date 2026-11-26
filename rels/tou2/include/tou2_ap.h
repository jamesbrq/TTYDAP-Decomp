// The tou2 area's AP code (rels/tou2/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */
extern const ApAreaGroups ap_tou2_area_groups;

// rels/tou2/ap/tou2_ap.cpp
USER_FUNC(ap_tou2_condtions_check);
USER_FUNC(ap_tou2_RawkBelt);  // dispatch: tou_champion_belt | RawkBelt
