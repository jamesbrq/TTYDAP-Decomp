// win (Boggly Woods): the AP mod's code for this area (was the win subrel's).
// C names (ap_win_*) for the area's scripts: rels/win/include/win_ap.h.

#include "OWR.h"
#include "ttyd/evtmgr_cmd.h"

#include <cstdint>

using namespace ttyd;
using mod::owr::gState;

extern "C"
{
    // USER_FUNC(ap_win_BossReplaced, out): 1 if the boss randomizer put another boss in place of the
    // Shadow Sirens (0x21) in mario_vs_witchtrio; their banter is then skipped (what the subrel decided
    // when the area loaded by clearing those words).
    int32_t ap_win_BossReplaced(evtmgr::EvtEntry *evt, bool)
    {
        const bool replaced = gState && gState->apSettings && gState->apSettings->bossRandomizer &&
                              gState->bossLoadouts[23].enemyIds[0] != 0x21;
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], replaced ? 1 : 0);
        return 2;
    }
}
