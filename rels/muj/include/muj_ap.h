// The muj area's AP code (rels/muj/src/muj_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_muj_area_groups;

// rels/muj/src/muj_ap.c
extern s32 ap_muj_whacka_items[8]; // the Whacka's eight item checks (Rom.py writes them)
USER_FUNC(ap_muj_coconut_remove);
USER_FUNC(ap_muj_WhackaPrepare);
