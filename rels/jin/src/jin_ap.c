// jin (Creepy Steeple): the AP code of this area (was the jin subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md).
// C names (ap_jin_*) for the area's scripts: rels/jin/include/jin_ap.h.

#include "jin_ap.h"
#include "ap/state.h"
#include "manager/evtmgr_cmd.h"

// USER_FUNC(ap_jin_BossReplaced, out): 1 if the boss randomizer replaced Doopliss's rematch (bossLoadouts[6],
// vanilla 0x4F); ranperu_lastbattle then skips the copied partners' dialogue and camera pans and Vivian's reply (what
// the subrel did when the area loaded).
USER_FUNC(ap_jin_BossReplaced) {
    BOOL replaced = ap_settings()->bossRandomizer && ap_state()->bossLoadouts[6].enemyIds[0] != 0x4f;

    (void)isFirstCall;
    evtSetValue(event, event->args[0], replaced ? 1 : 0);
    return EVT_RETURN_DONE;
}
