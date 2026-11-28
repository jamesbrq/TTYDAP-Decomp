// AP: bringing out a partner or follower when the game expects one (ap/PLAN-mod-port.md phase 1).
// Ported from TTYDAP rel/source/util.cpp (spawnPartnerOrFollower, spawnFailsafePartnerOrFollower,
// getFirstPartner) and source/gamePatches.cpp (cFixEvtMapSetFlagCrash). The mod's C++ keeps its own copy of
// spawnPartnerOrFollower for OWR.cpp until phase 8.

#include "ap/partner.h"
#include "party_member.h"
#include "mario/mario.h"
#include "mario/mario_party.h"
#include "system.h"

/** The first partner Mario has (Goombella if none). */
static s32 ap_firstPartner(void) {
    s32 i;

    for (i = PARTY_GOOMBELLA; i <= PARTY_MS_MOWZ; i++) {
        if (partyChkJoin(i)) {
            return i;
        }
    }
    return PARTY_GOOMBELLA;
}

s32 ap_spawnPartnerOrFollower(s32 id) {
    s32 slot;

    if (id <= PARTY_NONE || id > PARTY_MS_MOWZ_FOLLOWER) {
        return -1;
    }
    if (id >= PARTY_GOOMBELLA && id <= PARTY_MS_MOWZ) {
        // marioPartyEntry only brings out a partner that is in the party menu: add it for the call if needed
        BOOL joined = partyChkJoin(id);

        partyJoin(id);
        slot = marioPartyEntry(id);
        if (!joined) {
            partyLeft(id);
        }
    } else {
        if (id == PARTY_FLURRIE_FOLLOWER || id == PARTY_VIVIAN_FOLLOWER) {
            id = PARTY_FLAVIO; // these followers softlock ch.6
        }
        slot = marioPartyEntry(id);
    }
    if (slot < 0) {
        return slot;
    }
    partyRun(partyGetPtr(slot)); // start it moving
    return slot;
}

s32 ap_spawnFailsafePartnerOrFollower(BOOL isPartner) {
    MarioWork* mario = marioGetPtr();
    s32 previous = mario->prevPartyMemberId[isPartner ? 0 : 1];

    if (previous != PARTY_NONE) {
        return ap_spawnPartnerOrFollower(previous);
    }
    if (isPartner) {
        return ap_spawnPartnerOrFollower(ap_firstPartner());
    }
    return ap_spawnPartnerOrFollower(PARTY_EGG + irand(PARTY_MS_MOWZ_FOLLOWER - PARTY_EGG + 1));
}

PartyEntry* ap_partyOrFailsafe(PartyEntry* party, BOOL isPartner) {
    if (party != NULL) {
        return party;
    }
    return partyGetPtr(ap_spawnFailsafePartnerOrFollower(isPartner));
}
