// The tou2 area's AP code (rels/tou2/src/tou2_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_tou2_area_groups;

// rels/tou2/src/tou2_ap.c
USER_FUNC(ap_tou2_condtions_check);
USER_FUNC(ap_tou2_RawkBelt);  // dispatch: tou_champion_belt | RawkBelt
