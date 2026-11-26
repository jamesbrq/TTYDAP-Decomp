// tou2 (Glitzville arena): the AP mod's code for this area (was the tou2 subrel's).
// C names (ap_tou2_*) for the area's scripts: rels/tou2/include/tou2_ap.h.

#include "OWR.h"
#include "ttyd/evtmgr_cmd.h"

#include <cstdint>

using namespace ttyd;
using mod::owr::gState;

extern "C"
{
    int32_t tou_champion_belt(evtmgr::EvtEntry *evt, bool firstCall); // tou2.c

    // USER_FUNC(ap_tou2_condtions_check, out): the seed's arena-conditions setting
    int32_t ap_tou2_condtions_check(evtmgr::EvtEntry *evt, bool)
    {
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], gState->apSettings->touConditions);
        return 2;
    }

    // The champion's belt only for Rawk Hawk himself (a replacement boss gets no belt)
    int32_t ap_tou2_RawkBelt(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (gState && gState->apSettings && gState->apSettings->bossRandomizer &&
            gState->bossLoadouts[21].enemyIds[0] != 0x40)
            return 2;
        return tou_champion_belt(evt, firstCall);
    }
}
