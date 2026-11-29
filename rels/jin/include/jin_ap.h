// The jin area's AP code (rels/jin/src/jin_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_jin_area_groups;

// rels/jin/src/jin_ap.c
USER_FUNC(ap_jin_BossReplaced);
