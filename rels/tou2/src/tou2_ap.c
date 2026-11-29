// tou2 (Glitzville arena): the AP code of this area (was the tou2 subrel's; C since phase 7 of
// ap/archive/PLAN-mod-port.md). C names (ap_tou2_*) for the area's scripts: rels/tou2/include/tou2_ap.h.

#include "tou2_ap.h"
#include "ap/state.h"
#include "manager/evtmgr_cmd.h"

USER_FUNC(tou_champion_belt); // tou2.c

// USER_FUNC(ap_tou2_condtions_check, out): the seed's arena-conditions setting
USER_FUNC(ap_tou2_condtions_check) {
    (void)isFirstCall;
    evtSetValue(event, event->args[0], ap_settings()->touConditions);
    return EVT_RETURN_DONE;
}

// The champion's belt only for Rawk Hawk himself (a replacement boss gets no belt)
USER_FUNC(ap_tou2_RawkBelt) {
    ApState* st = ap_state();

    if (st != NULL && st->apSettings != NULL && st->apSettings->bossRandomizer &&
        st->bossLoadouts[21].enemyIds[0] != 0x40) {
        return EVT_RETURN_DONE;
    }
    return tou_champion_belt(event, isFirstCall);
}
