// jin (Creepy Steeple): the AP mod's code for this area (was the jin subrel's).
// C names (ap_jin_*) for the area's scripts: rels/jin/include/jin_ap.h.

#include "OWR.h"
#include "ttyd/evtmgr_cmd.h"

#include <cstdint>

using namespace ttyd;
using mod::owr::gState;

extern "C"
{
    // USER_FUNC(ap_jin_BossReplaced, out): 1 if the boss randomizer replaced Doopliss's rematch
    // (bossLoadouts[6], vanilla 0x4F); ranperu_lastbattle then skips the copied partners' dialogue
    // and camera pans and Vivian's reply (what the subrel did when the area loaded).
    int32_t ap_jin_BossReplaced(evtmgr::EvtEntry *evt, bool)
    {
        const bool replaced = gState->apSettings->bossRandomizer && gState->bossLoadouts[6].enemyIds[0] != 0x4f;
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], replaced ? 1 : 0);
        return 2;
    }
}
