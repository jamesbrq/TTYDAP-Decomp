// The mri area's AP code (rels/mri/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */
extern const ApAreaGroups ap_mri_area_groups;

// rels/mri/ap/mri_ap.cpp
extern s32 ap_mri_routing_slip_tbl[]; // evt_win_item_select table: the Routing Slip
USER_FUNC(ap_mri_GuideStartPos);
USER_FUNC(ap_mri_waitForGuidePuniSetup);
