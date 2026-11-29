// AP: small pieces of the mod the game's code and the area scripts call (include/ap/misc.h; ap/archive/PLAN-mod-port.md
// phase 7). Ported from TTYDAP rel/source/AP/main.cpp (irai_complete_item_get, irai_complete_reward,
// irai_complete_item_delete, evt_msg_numselect, applyExpMultiplier, getBlockVisibility).

#include "ap/misc.h"
#include "ap/messages.h"
#include "ap/state.h"
#include "driver/itemdrv.h"
#include "driver/msgdrv.h"
#include "driver/windowdrv.h"
#include "evt/evt_item.h"
#include "evt/evt_mobj.h"
#include "manager/evtmgr.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario.h"
#include <string.h>

static USER_FUNC(irai_complete_item_delete);

static EVT_BEGIN(irai_complete_reward)
    CALL(evt_item_get_item, STRING("irai_c"))
    WAIT_MS(800)
    CALL(evt_item_delete, STRING("irai_c"))
    CALL(irai_complete_item_delete)
    RETURN
EVT_END()

USER_FUNC(ap_irai_complete_item_get) {
    ApState* st = ap_state();

    if (isFirstCall) {
        MarioWork* mario = marioGetPtr();
        st->iraiItem = itemEntry(mario->position.x, mario->position.y, mario->position.z, "irai_c",
                                 evtGetValue(event, event->args[0]), 16, -1, NULL);
        evtEntry(irai_complete_reward, 0, 0);
        return EVT_RETURN_BLOCK;
    } else if (st->iraiItem != NULL) {
        return EVT_RETURN_BLOCK;
    }
    return EVT_RETURN_DONE;
}

static USER_FUNC(irai_complete_item_delete) {
    (void)isFirstCall;
    (void)event;
    ap_state()->iraiItem = NULL;
    return EVT_RETURN_DONE;
}

USER_FUNC(ap_evt_msg_numselect) {
    ApNumericInput* numericInput;

    if (isFirstCall) {
        const char* messageText = (const char*)evtGetValue(event, event->args[0]);
        msgWindow_Entry(messageText, 0, 0);
        return EVT_RETURN_BLOCK; // Continue - window is opening
    }

    // Check if the numeric input is still active
    numericInput = &ap_numericInput;
    if (numericInput->active) {
        return EVT_RETURN_BLOCK; // Continue waiting - user hasn't made a selection yet
    }

    // User has made a selection (A or B pressed)
    evtSetValue(event, event->args[1], numericInput->selectedValue);
    windowDeleteID(numericInput->window_id);

    // Clean up our global state
    memset(numericInput, 0, sizeof(ApNumericInput));
    return EVT_RETURN_DONE; // Event complete
}

s32 ap_applyExpMultiplier(s32 exp) {
    return (exp * ap_settings()->expMultiplier) / 100;
}

s32 ap_getBlockVisibility(s32 brickType) {
    if (ap_settings()->blockVisibility == 1) {
        switch (brickType) {
            case MOBJ_BRICK_HIDDEN_PLAIN:
                return MOBJ_BRICK_PLAIN;
            case MOBJ_BRICK_HIDDEN_ITEM:
                return MOBJ_BRICK_ITEM;
            case MOBJ_BRICK_HIDDEN_BADGE:
                return MOBJ_BRICK_BADGE;
            case MOBJ_BRICK_HIDDEN_TEN_COIN:
                return MOBJ_BRICK_TEN_COIN;
            default:
                return brickType;
        }
    }
    return brickType;
}
