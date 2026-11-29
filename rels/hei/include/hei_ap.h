// The hei area's AP code (rels/hei/src/hei_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_hei_area_groups;

// rels/hei/src/hei_ap.c
USER_FUNC(ap_hei_KoopsJoinMarioPos);
