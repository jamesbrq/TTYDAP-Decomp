// AP: the client's requests in low memory (src/ap/ap_client_teleport.c, ported from TTYDAP
// rel/source/ClientTeleport.cpp; ap/archive/PLAN-mod-port.md phase 4). The client writes a request and sets its status to
// 1; the field's update (ap_client_teleport_Update) carries it out and answers in the status word. The mailbox
// layouts are client protocol (include/ap/lowmem.h, TTYDClient.py).
//   AP_TELEPORT_BOX_ADDR    "TTWP": warp to a room (and entrance), as fast travel
//   AP_BOSS_BOX_ADDR        "TTBT": fight a boss as another boss encounter (boss randomizer)
//   AP_TEST_BATTLE_BOX_ADDR "TTBF": the memory test's battles (start one, end the next, keep battles off)

#pragma once

#include <dolphin/types.h>

/** At boot: clears the mailboxes and sets their magics (the client only writes to a build that has them). */
void ap_client_teleport_Init(void);
/** Per frame in the game sequence (the mod's update): one pending request. */
void ap_client_teleport_Update(void);
/** The test asked for battles to stay off (the battle sequence won't start). */
BOOL ap_client_teleport_BattlesSuppressed(void);
/** The test asked to end the next battle: TRUE once, at that battle's first turn check. */
BOOL ap_client_teleport_TakeForcedBattleEnd(void);
