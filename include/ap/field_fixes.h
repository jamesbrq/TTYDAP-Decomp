// AP: small field fixes on the game's functions (src/ap/ap_field_fixes.c; ap/archive/PLAN-mod-port.md phase 8c). Ported
// from TTYDAP rel/source/OWR.cpp (partySetForceMoveHook, evtMarioSetPoseHook, evtPartyJumpPosHook).
//   * A script moving the partner or posing Mario while he rides Yoshi (story scenes reached in any order) first
//     gets him off: he stands.
//   * evt_party_jump_pos checks the partner only on its first call; one removed mid-jump ends the jump instead of
//     crashing the next call.

#pragma once

#include <dolphin/types.h>

struct EventEntry;
struct PartyEntry;

// Called by the game's code (party.c partySetForceMove, evt_mario.c evt_mario_set_pose, evt_party.c evt_party_jump_pos)
/** partySetForceMove and evt_mario_set_pose, first: Mario (not Peach or Bowser) riding Yoshi stands up. */
void ap_field_LeaveYoshi(void);
/** evt_party_jump_pos, first: TRUE when the partner the jump started with is gone (the jump is over). */
BOOL ap_field_PartyJumpGone(struct EventEntry* event, BOOL isFirstCall);
