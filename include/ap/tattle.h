// AP: tattlesanity (src/ap/ap_tattle.c, ported from TTYDAP rel/source/AP/main.cpp; ap/archive/PLAN-mod-port.md phase 7).
// A first tattle of an enemy type gives that tattle's item (the seed's tattle table at AP_TATTLE_ITEMS_ADDR) through
// the audience's present-item event; the trash can's tattle list (gor_02) follows the enemy and boss randomizers.

#pragma once

#include <dolphin/types.h>
#include "evt/evt_cmd.h"

#define AP_TATTLE_FLAG_BASE 0x117A // GSWF(base + unit type): the type has been tattled (GSWF_TATTLE_BASE)

/** Goombella's Tattle, after the tattle (unit_party_christine.c): the audience's recovery and the tattle report as
 *  vanilla, then the present-item event when the tattle came with an item. */
extern EvtWord ap_tattle_christine_evt[];

/** battleSetUnitMonosiriFlag, before the flags are set: a new tattle's item is staged for the present-item event. */
void ap_tattle_ItemCheck(s32 unitKind);

/** The trash can's tattle table (monosiriSWArr) entry idx's enemy: under the enemy randomizer the first untattled
 *  occupant of that one-time encounter, under the boss randomizer the boss's replacement (the gor REL). */
s32 ap_tattle_RemapWord1(s32 idx, s32 curWord1);
/** A fixed tattle's enemy (Gus, Bonetail, the Atomic Boo) under the boss randomizer (the gor REL). */
s32 ap_tattle_RemapStatic(s32 vanilla);
