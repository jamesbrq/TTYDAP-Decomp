// The mri area's AP code (rels/mri/src/mri_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_mri_area_groups;

// rels/mri/src/mri_ap.c
extern s32 ap_mri_routing_slip_tbl[]; // evt_win_item_select table: the Routing Slip
USER_FUNC(ap_mri_GuideStartPos);
USER_FUNC(ap_mri_waitForGuidePuniSetup);
