// The aji area's AP code (rels/aji/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */
extern const ApAreaGroups ap_aji_area_groups;

// rels/aji/ap/aji_ap.cpp
USER_FUNC(ap_aji_checkIntermission);
USER_FUNC(ap_aji_Magnus2Reveal);
