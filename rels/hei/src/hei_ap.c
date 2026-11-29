// hei (Petal Meadows): the AP code of this area (was the hei subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md).
// C names (ap_hei_*) for the area's scripts: rels/hei/include/hei_ap.h.

#include "hei_ap.h"
#include "evt/evt_mario.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario.h"

// nokotaro_nakama starts once Mario's x <= 500, assuming he came from Petalburg (east). Entering from hei_13 (west)
// fires it at once, and the walk to x=450 drops Mario across an unbuilt bridge. Only report a position once he is
// east of the river, where Koops spawns (x=300).
USER_FUNC(ap_hei_KoopsJoinMarioPos) {
    s32 result = evt_mario_get_pos(event, isFirstCall);

    if (marioGetPtr()->position.x < 300.0f) {
        evtSetFloat(event, event->args[1], 1000.0f);
    }
    return result;
}
