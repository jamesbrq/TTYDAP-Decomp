// The rsh area's AP code (rels/rsh/src/rsh_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_rsh_area_groups;

// rels/rsh/src/rsh_ap.c
USER_FUNC(ap_rsh_SmorgReplaced);
USER_FUNC(ap_rsh_SmorgTransformSound);
void ap_rsh_SmorgSwarmDisplay(void);
USER_FUNC(ap_rsh_SmorgFusion);
USER_FUNC(ap_rsh_SmorgDefeated);
