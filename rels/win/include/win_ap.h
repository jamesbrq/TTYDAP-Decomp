// The win area's AP code (rels/win/src/win_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_win_area_groups;

// rels/win/src/win_ap.c
USER_FUNC(ap_win_BossReplaced);
