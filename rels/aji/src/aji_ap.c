// aji (X-Naut Fortress): the AP code of this area (was the aji subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md).
// C names (ap_aji_*) for the area's scripts: rels/aji/include/aji_ap.h.

#include "aji_ap.h"
#include "ap/boss_preview.h"
#include "driver/swdrv.h"
#include "evt/evt_npc.h"
#include "manager/evtmgr_cmd.h"

// USER_FUNC(ap_aji_checkIntermission, out): 1 during one of Peach's intermissions (by the mod's per-chapter
// progress bytes), else 0.
USER_FUNC(ap_aji_checkIntermission) {
    s32 currentSW = swByteGet(1711);
    BOOL isIntermission = FALSE;

    (void)isFirstCall;
    if (currentSW >= 8 && currentSW <= 11) {
        isIntermission = TRUE;
    }
    currentSW = swByteGet(1713);
    if (currentSW >= 11 && currentSW <= 13) {
        isIntermission = TRUE;
    }
    currentSW = swByteGet(1703);
    if (currentSW >= 20 && currentSW <= 25) {
        isIntermission = TRUE;
    }
    currentSW = swByteGet(1715);
    if (currentSW >= 8 && currentSW <= 10) {
        isIntermission = TRUE;
    }
    currentSW = swByteGet(1717);
    if (currentSW >= 18 && currentSW <= 22) {
        isIntermission = TRUE;
    }
    currentSW = swByteGet(1706);
    if (currentSW >= 43 && currentSW <= 45) {
        isIntermission = TRUE;
    }
    evtSetValue(event, event->args[0], isIntermission ? 1 : 0);
    return EVT_RETURN_DONE;
}

// evt_boss: Magnus 2.0's activation also reveals a replacement boss
USER_FUNC(ap_aji_Magnus2Reveal) {
    if (isFirstCall) {
        ap_boss_preview_SetMagnus2Revealed();
    }
    return evt_npc_set_anim(event, isFirstCall);
}
