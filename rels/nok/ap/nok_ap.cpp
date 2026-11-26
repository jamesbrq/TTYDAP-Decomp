// nok (Petalburg): the AP mod's data for this area (was the nok subrel's).
// C names (ap_nok_*) for the area's scripts: rels/nok/include/nok_ap.h.

#include <cstdint>

extern "C"
{
    // Routing Slip (98): same guard as the Puni Elder (mri). The select window
    // doesn't check the pouch, so only sign a slip that was actually removed.
    int32_t ap_nok_routing_slip_tbl[] = {98, -1};
}
