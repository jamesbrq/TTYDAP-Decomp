// mri (Great Boggly Tree): the AP code both Boggly Tree RELs link (mri.rel and mri2.rel, ap/rel_splits.json; was the
// mri subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md). C names (ap_mri_*) for the area's scripts:
// rels/mri/include/mri_ap.h.

#include "mri_ap.h"
#include "mri_puni.h"
#include "evt/evt_party.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario.h"
#include "mario/mariost.h"
#include "party.h"
#include "party_member.h"

// Routing Slip (98). The select window lists table items without checking the pouch, and vanilla re-gives the slip
// even when the remove failed. Under troublesanity the Mayor's check may not be the slip, so that handed out a free
// slip. Only sign it if one was actually handed over.
s32 ap_mri_routing_slip_tbl[] = {98, -1};

// The X-Naut scene places the guide at the follower's position. Without Punio following (door opened on an earlier
// visit), evt_party_get_pos returns -5000 on every axis and the guide walks in for about a minute.
USER_FUNC(ap_mri_GuideStartPos) {
    PartyEntry* follower = partyGetPtr(PARTY_SLOT_FOLLOWER);
    MarioWork* mario;
    EvtWord* args;

    if (follower != NULL && follower->currentMemberId == PARTY_PUNIO) {
        return evt_party_get_pos(event, isFirstCall);
    }
    mario = marioGetPtr();
    args = event->args;
    evtSetFloat(event, args[1], mario->position.x - 30.0f);
    evtSetFloat(event, args[2], mario->position.y);
    evtSetFloat(event, args[3], mario->position.z);
    return EVT_RETURN_DONE;
}

// guide_sister_before: a save reload can finish Puni setup before the guide scene reaches its wait. Normal entrances
// still wait for state 2; reloads may also accept completed state 3.
USER_FUNC(ap_mri_waitForGuidePuniSetup) {
    s32 result = evt_puni_wait_systemmode(event, isFirstCall);
    EvtWord completedMode;
    EvtWord* arguments;
    s32 completed;

    if (result != EVT_RETURN_BLOCK || gp->beroEnterName[0] != '\0') {
        return result;
    }
    completedMode = 3;
    arguments = event->args;
    event->args = &completedMode;
    completed = evt_puni_wait_systemmode(event, isFirstCall);
    event->args = arguments;
    return completed;
}
