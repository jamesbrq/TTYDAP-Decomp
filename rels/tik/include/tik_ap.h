// The tik area's AP code (rels/tik/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */
extern const ApAreaGroups ap_tik_area_groups;

// rels/tik/ap/tik_ap.cpp
USER_FUNC(ap_tik_checkChapterRequirements);
USER_FUNC(ap_tik_doorStarsCheck);
USER_FUNC(ap_tik_pitCheckpointBuffer);
USER_FUNC(ap_tik_getManiacItem);
USER_FUNC(ap_tik_getManiacPrice);
USER_FUNC(ap_tik_Ch5Threshold);
