// The tou area's AP code (rels/tou/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

// rels/tou/ap/tou_ap.cpp
void ap_tou_prolog(void);
USER_FUNC(ap_tou_setRanking);
USER_FUNC(ap_tou_checkShorts);
USER_FUNC(ap_tou_iri_13_get_item);
USER_FUNC(ap_tou_iri_13_item_entry);
