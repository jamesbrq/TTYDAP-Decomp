// The rsh area's AP code (rels/rsh/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */
extern const ApAreaGroups ap_rsh_area_groups;

// rels/rsh/ap/rsh_ap.cpp
USER_FUNC(ap_rsh_SmorgReplaced);
USER_FUNC(ap_rsh_SmorgTransformSound);
void ap_rsh_SmorgSwarmDisplay(void);
USER_FUNC(ap_rsh_SmorgFusion);
USER_FUNC(ap_rsh_SmorgDefeated);
