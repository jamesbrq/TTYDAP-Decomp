// nok (Petalburg): the AP data of this area (was the nok subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md).
// C names (ap_nok_*) for the area's scripts: rels/nok/include/nok_ap.h.

#include "nok_ap.h"

// Routing Slip (98): same guard as the Puni Elder (mri). The select window doesn't check the pouch, so only sign a
// slip that was actually removed.
s32 ap_nok_routing_slip_tbl[] = {98, -1};
