// AP: bringing out a partner or follower (src/ap/ap_party.c, ported from TTYDAP rel/source/util.cpp and
// source/gamePatches.cpp).

#pragma once

#include <dolphin/types.h>
#include "party.h"

/** Brings out partner or follower id (a PartyMember), even a partner not in the party menu; its party slot, or
 *  -1. A Flurrie or Vivian follower becomes Flavio (the ch.6 softlock). */
s32 ap_spawnPartnerOrFollower(s32 id);

/** Brings out the previous partner (isPartner) or follower; with none, the first partner Mario has, or a random
 *  follower. Its party slot, or -1. */
s32 ap_spawnFailsafePartnerOrFollower(BOOL isPartner);

/** party, or if it's NULL a partner/follower brought out for it (evt_map_blend_set_flag's "party"/"extparty"
 *  crash with none out). */
PartyEntry* ap_partyOrFailsafe(PartyEntry* party, BOOL isPartner);
