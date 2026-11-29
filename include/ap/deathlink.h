// AP: death link (src/ap/ap_deathlink.c; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP rel/source/OWR.cpp
// (deathlink_evt, deathLinkSafeToTrigger, OWR::Update's death-link block, seqSetSeqHook's game-over check).
//   * Out: Mario's first game over since the title sets APSettings.deathLinkSent (the client sends it and clears it).
//   * In: the client sets APSettings.deathLinkTriggered; the AP update starts a game over once the current
//     sequence runs with nothing pending (as the game's own field game over), and drops the request on the logo,
//     title and file select or when a game over is already underway.

#pragma once

#include <dolphin/types.h>
#include "driver/seqdrv.h"

/** Per frame (the AP update). */
void ap_deathlink_Update(void);
/** seqSetSeq: a sequence is requested. */
void ap_deathlink_OnSetSeq(SequenceType seq);
