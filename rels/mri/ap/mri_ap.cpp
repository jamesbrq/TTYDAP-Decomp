// mri (Great Boggly Tree): the AP mod's code for this area (was the mri subrel's).
// C names (ap_mri_*) for the area's scripts: rels/mri/include/mri_ap.h.

#include "ttyd/evt_party.h"
#include "ttyd/evtmgr_cmd.h"
#include "ttyd/mario.h"
#include "ttyd/mariost.h"
#include "ttyd/party.h"

#include <cstdint>

using namespace ttyd;

extern "C"
{
    int32_t evt_puni_wait_systemmode(evtmgr::EvtEntry *evt, bool firstCall); // mri_puni.c
    // the decomp's name for the mod's _globalWorkPtr (that one is only an absolute alias in main.dol,
    // which a REL can't be relocated against)
    extern GlobalWork *gp;

    // Routing Slip (98). The select window lists table items without checking the
    // pouch, and vanilla re-gives the slip even when the remove failed. Under
    // troublesanity the Mayor's check may not be the slip, so that handed out a
    // free slip. Only sign it if one was actually handed over.
    int32_t ap_mri_routing_slip_tbl[] = {98, -1};

    // The X-Naut scene places the guide at the follower's position. Without
    // Punio following (door opened on an earlier visit), evt_party_get_pos
    // returns -5000 on every axis and the guide walks in for about a minute.
    int32_t ap_mri_GuideStartPos(evtmgr::EvtEntry *evt, bool firstCall)
    {
        const auto *follower = party::partyGetPtr(party::PartySlotId::kFollower);
        if (follower && follower->currentMemberId == party::PartyMembers::kPunio)
            return evt_party::evt_party_get_pos(evt, firstCall);
        const auto &pos = mario::marioGetPtr()->playerPosition;
        const int32_t *args = evt->evtArguments;
        evtmgr_cmd::evtSetFloat(evt, args[1], pos.x - 30.0f);
        evtmgr_cmd::evtSetFloat(evt, args[2], pos.y);
        evtmgr_cmd::evtSetFloat(evt, args[3], pos.z);
        return 2;
    }

    // guide_sister_before: a save reload can finish Puni setup before the guide scene reaches its wait.
    // Normal entrances still wait for state 2; reloads may also accept completed state 3.
    int32_t ap_mri_waitForGuidePuniSetup(evtmgr::EvtEntry *evt, bool firstCall)
    {
        const int32_t result = evt_puni_wait_systemmode(evt, firstCall);
        if (result != 0 || gp->beroEnterName[0] != '\0')
            return result;
        int32_t completedMode = 3;
        int32_t *arguments = evt->evtArguments;
        evt->evtArguments = &completedMode;
        const int32_t completed = evt_puni_wait_systemmode(evt, firstCall);
        evt->evtArguments = arguments;
        return completed;
    }
}
