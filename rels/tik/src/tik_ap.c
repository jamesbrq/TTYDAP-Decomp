// tik (Rogueport Underground): the AP code of this area (was the tik subrel's; C since phase 7 of
// ap/archive/PLAN-mod-port.md). C names (ap_tik_*) for the area's scripts: rels/tik/include/tik_ap.h.

#include "tik_ap.h"
#include "ap/state.h"
#include "driver/mapdrv.h"
#include "driver/swdrv.h"
#include "libc_decls.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario_pouch.h"

static const s32 maniacPrices[] = {1, 2, 3, 4, 4, 4, 5, 6, 6, 7, 8, 10, 10, 15, 15};

// USER_FUNC(ap_tik_checkChapterRequirements, out): 1 if Mario has the crystal stars the seed's palace needs
USER_FUNC(ap_tik_checkChapterRequirements) {
    s8 count = 0;
    s32 i;

    (void)isFirstCall;
    for (i = 114; i <= 120; i++) {
        if (pouchCheckItem(i) > 0) {
            count++;
        }
    }
    evtSetValue(event, event->args[0], count >= ap_settings()->palaceStars ? 1 : 0);
    return EVT_RETURN_DONE;
}

// tik_05: lights the Thousand-Year Door's star pedestals for the seed's required stars
USER_FUNC(ap_tik_doorStarsCheck) {
    static char animNameBuffer[16];
    char* animName = animNameBuffer;
    APSettings* settings = ap_settings();
    u8 i;

    (void)event;
    (void)isFirstCall;
    for (i = 0; i < sizeof(settings->requiredStars) / sizeof(u8); i++) {
        sprintf(animName, "anm_hosi_%u", (u32)settings->requiredStars[i]);
        mapPlayAnimationLv(animName, 2, 0);
    }
    return EVT_RETURN_DONE;
}

// USER_FUNC(ap_tik_pitCheckpointBuffer, out): the Pit checkpoint's number prompt, from the deepest floor reached
// (rounded down to ten; also kept in GSW(1724))
USER_FUNC(ap_tik_pitCheckpointBuffer) {
    static char selectBuffer[32];
    char* selectPrompt = selectBuffer;
    s32 value = swByteGet(33) - (swByteGet(33) % 10);

    (void)isFirstCall;
    swByteSet(1724, value);
    sprintf(selectPrompt, "<numselect 10 %d 10 10>\n100", value);
    evtSetValue(event, event->args[0], (EvtWord)selectPrompt);
    return EVT_RETURN_DONE;
}

// USER_FUNC(ap_tik_getManiacItem, n, out): the Star Maniac's n-th item (1-based)
USER_FUNC(ap_tik_getManiacItem) {
    s32 itemNum = evtGetValue(event, event->args[0]);

    (void)isFirstCall;
    evtSetValue(event, event->args[1], (u32)ap_state()->maniacItems[itemNum - 1]);
    return EVT_RETURN_DONE;
}

// USER_FUNC(ap_tik_getManiacPrice, n, out): the Star Maniac's n-th price in star pieces (1-based)
USER_FUNC(ap_tik_getManiacPrice) {
    s32 itemNum = evtGetValue(event, event->args[0]);

    (void)isFirstCall;
    evtSetValue(event, event->args[1], maniacPrices[itemNum - 1]);
    return EVT_RETURN_DONE;
}

// USER_FUNC(ap_tik_Ch5Threshold, out): the chapter-5 progress (GSW(1717)) the underground's init scripts compare with:
// 99 (never) with the enemy randomizer, else 18 (what the subrel chose when the area loaded)
USER_FUNC(ap_tik_Ch5Threshold) {
    (void)isFirstCall;
    evtSetValue(event, event->args[0], ap_settings()->enemyRandomizer != 0 ? 99 : 18);
    return EVT_RETURN_DONE;
}
