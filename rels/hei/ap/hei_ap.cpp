// hei (Petal Meadows): the AP mod's code for this area (was the hei subrel's).
// C names (ap_hei_*) for the area's scripts: rels/hei/include/hei_ap.h.

#include "ttyd/evt_mario.h"
#include "ttyd/evtmgr_cmd.h"
#include "ttyd/mario.h"

#include <cstdint>

using namespace ttyd;

extern "C"
{
    // nokotaro_nakama starts once Mario's x <= 500, assuming he came from
    // Petalburg (east). Entering from hei_13 (west) fires it at once, and the
    // walk to x=450 drops Mario across an unbuilt bridge. Only report a
    // position once he is east of the river, where Koops spawns (x=300).
    int32_t ap_hei_KoopsJoinMarioPos(evtmgr::EvtEntry *evt, bool firstCall)
    {
        const int32_t result = evt_mario::evt_mario_get_pos(evt, firstCall);
        if (mario::marioGetPtr()->playerPosition.x < 300.0f)
            evtmgr_cmd::evtSetFloat(evt, evt->evtArguments[1], 1000.0f);
        return result;
    }
}
