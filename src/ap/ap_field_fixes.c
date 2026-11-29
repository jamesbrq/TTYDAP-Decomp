// AP: small field fixes on the game's functions (include/ap/field_fixes.h; ap/archive/PLAN-mod-port.md phase 8c). Ported
// from TTYDAP rel/source/OWR.cpp (partySetForceMoveHook, evtMarioSetPoseHook, evtPartyJumpPosHook).

#include "ap/field_fixes.h"
#include "evt/evt_cmd.h"
#include "manager/evtmgr.h"
#include "mario/mario.h"
#include "mario/mario_motion.h"
#include "party.h"

// The game's bodies (party.c, evt_mario.c, evt_party.c)

void ap_field_LeaveYoshi(void) {
    MarioWork* mario = marioGetPtr();

    if (mario->characterId == CHARACTER_MARIO && mario->currMotionId == MARIO_MOTION_YOSHI) {
        marioChgMot(MARIO_MOTION_STAY);
    }
}

BOOL ap_field_PartyJumpGone(EventEntry* event, BOOL isFirstCall) {
    // userdata[0]: the party slot the first call picked
    return !isFirstCall && partyGetPtr(event->userdata[0]) == NULL;
}
