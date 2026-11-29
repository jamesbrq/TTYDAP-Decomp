// The tik area's AP code (rels/tik/src/tik_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_tik_area_groups;

// rels/tik/src/tik_ap.c
USER_FUNC(ap_tik_checkChapterRequirements);
USER_FUNC(ap_tik_doorStarsCheck);
USER_FUNC(ap_tik_pitCheckpointBuffer);
USER_FUNC(ap_tik_getManiacItem);
USER_FUNC(ap_tik_getManiacPrice);
USER_FUNC(ap_tik_Ch5Threshold);
