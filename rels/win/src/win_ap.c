// win (Boggly Woods): the AP code of this area (was the win subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md).
// C names (ap_win_*) for the area's scripts: rels/win/include/win_ap.h.

#include "win_ap.h"
#include "ap/state.h"
#include "manager/evtmgr_cmd.h"

// USER_FUNC(ap_win_BossReplaced, out): 1 if the boss randomizer put another boss in place of the Shadow Sirens
// (0x21) in mario_vs_witchtrio; their banter is then skipped (what the subrel decided when the area loaded by
// clearing those words).
USER_FUNC(ap_win_BossReplaced) {
    ApState* st = ap_state();
    BOOL replaced = st != NULL && st->apSettings != NULL && st->apSettings->bossRandomizer &&
                    st->bossLoadouts[23].enemyIds[0] != 0x21;

    (void)isFirstCall;
    evtSetValue(event, event->args[0], replaced ? 1 : 0);
    return EVT_RETURN_DONE;
}
