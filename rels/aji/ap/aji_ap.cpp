// aji (X-Naut Fortress): the AP mod's code for this area (was the aji subrel's).
// C names (ap_aji_*) for the area's scripts: rels/aji/include/aji_ap.h.

#include "BossPreview.h"
#include "ttyd/evt_npc.h"
#include "ttyd/evtmgr_cmd.h"
#include "ttyd/swdrv.h"

#include <cstdint>

using namespace ttyd;
using namespace ttyd::swdrv;

extern "C"
{
    // USER_FUNC(ap_aji_checkIntermission, out): 1 during one of Peach's intermissions (by the mod's
    // per-chapter progress bytes), else 0.
    int32_t ap_aji_checkIntermission(evtmgr::EvtEntry *evt, bool)
    {
        int currentSW = swByteGet(1711);
        bool isIntermission = false;
        if (currentSW >= 8 && currentSW <= 11)
            isIntermission = true;
        currentSW = swByteGet(1713);
        if (currentSW >= 11 && currentSW <= 13)
            isIntermission = true;
        currentSW = swByteGet(1703);
        if (currentSW >= 20 && currentSW <= 25)
            isIntermission = true;
        currentSW = swByteGet(1715);
        if (currentSW >= 8 && currentSW <= 10)
            isIntermission = true;
        currentSW = swByteGet(1717);
        if (currentSW >= 18 && currentSW <= 22)
            isIntermission = true;
        currentSW = swByteGet(1706);
        if (currentSW >= 43 && currentSW <= 45)
            isIntermission = true;
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], isIntermission ? 1 : 0);
        return 2;
    }

    // evt_boss: Magnus 2.0's activation also reveals a replacement boss
    int32_t ap_aji_Magnus2Reveal(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (firstCall) mod::boss_preview::SetMagnus2Revealed();
        return evt_npc::evt_npc_set_anim(evt, firstCall);
    }
}
