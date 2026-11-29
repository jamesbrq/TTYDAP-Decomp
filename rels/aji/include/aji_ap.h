// The aji area's AP code (rels/aji/src/aji_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_aji_area_groups;

// rels/aji/src/aji_ap.c
USER_FUNC(ap_aji_checkIntermission);
USER_FUNC(ap_aji_Magnus2Reveal);
