// gon (Hooktail Castle): the AP code of this area (was the gon subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md).
// C names (ap_gon_*) for the area's scripts: rels/gon/include/gon_ap.h.

#include "gon_ap.h"
#include "ap/state.h"
#include "evt/evt_cam.h"
#include "evt/evt_map.h"
#include "evt/evt_snd.h"
#include "manager/evtmgr_cmd.h"

// Hooktail's replacement is not a dragon (Hooktail, Gloomtail, Bonetail): what the subrel decided when the area
// loaded (the loadouts don't change during play).
static BOOL HooktailReplaced(void) {
    u8 replacement = ap_state()->bossLoadouts[1].enemyIds[0];
    return ap_settings()->bossRandomizer && replacement != 0x17 && replacement != 0x84 && replacement != 0xab;
}

static s32 HooktailPreviewGeometry(EventEntry* event, BOOL isFirstCall) {
    // Called on the native wall restore: keep it hidden until battle so the closer angled shots cannot cross the
    // entrance wall or foreground door.
    EvtWord* original = event->args;
    EvtWord args[4];
    s32 result;

    args[0] = original[0];
    args[1] = 1;
    args[2] = original[2];
    args[3] = original[3];
    event->args = args;
    result = evt_mapobj_flag_onoff(event, isFirstCall);
    event->args = original;
    return result;
}

static s32 RestoreHooktailPreviewCamera(EventEntry* event, BOOL isFirstCall) {
    static const char* const names[2] = {"door10", "kesu"};

    if (isFirstCall) {
        EvtWord* original = event->args;
        s32 i;
        for (i = 0; i < 2; i++) {
            EvtWord args[4];
            args[0] = 1;
            args[1] = 0;
            args[2] = (EvtWord)names[i];
            args[3] = 1;
            event->args = args;
            evt_mapobj_flag_onoff(event, TRUE);
        }
        event->args = original;
    }
    return evt_cam3d_evt_set(event, isFirstCall);
}

// USER_FUNC(ap_gon_HooktailReplaced, out): 1 if a non-dragon replaces Hooktail (shorter waits)
USER_FUNC(ap_gon_HooktailReplaced) {
    (void)isFirstCall;
    evtSetValue(event, event->args[0], HooktailReplaced() ? 1 : 0);
    return EVT_RETURN_DONE;
}

// SFX_STG1_GNB_ROAR2 belongs only to dragon replacements
USER_FUNC(ap_gon_HooktailRoar) {
    if (HooktailReplaced()) {
        return EVT_RETURN_DONE;
    }
    return evt_snd_sfxon_3d_ex(event, isFirstCall);
}

// The 15 ms shake commands interrupt the preceding 4500 ms move. Non-dragons keep the framing steady until that move
// completes.
USER_FUNC(ap_gon_HooktailShake) {
    if (HooktailReplaced()) {
        return EVT_RETURN_DONE;
    }
    return evt_cam3d_evt_set(event, isFirstCall);
}

USER_FUNC(ap_gon_HooktailGeometry) {
    if (HooktailReplaced()) {
        return HooktailPreviewGeometry(event, isFirstCall);
    }
    return evt_mapobj_flag_onoff(event, isFirstCall);
}

USER_FUNC(ap_gon_HooktailCameraRestore) {
    if (HooktailReplaced()) {
        return RestoreHooktailPreviewCamera(event, isFirstCall);
    }
    return evt_cam3d_evt_set(event, isFirstCall);
}
