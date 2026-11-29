// The tou area's AP code (rels/tou/src/tou_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

// rels/tou/src/tou_ap.c
void ap_tou_prolog(void);
USER_FUNC(ap_tou_setRanking);
USER_FUNC(ap_tou_checkShorts);
USER_FUNC(ap_tou_iri_13_get_item);
USER_FUNC(ap_tou_iri_13_item_entry);
