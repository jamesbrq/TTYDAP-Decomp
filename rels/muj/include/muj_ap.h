// The muj area's AP code (rels/muj/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */
extern const ApAreaGroups ap_muj_area_groups;

// rels/muj/ap/muj_ap.cpp
extern s32 ap_muj_whacka_items[8]; // the Whacka's eight item checks (Rom.py writes them)
USER_FUNC(ap_muj_coconut_remove);
USER_FUNC(ap_muj_WhackaPrepare);
