// gor (Rogueport): the AP code both Rogueport RELs link (gor.rel and gor2.rel, ap/rel_splits.json; was the gor
// subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md). C names (ap_gor_*) for the area's scripts and C:
// rels/gor/include/gor_ap.h; gor_01's cooking: gor_ap_01.c.

#include "gor_ap.h"
#include "ap/state.h"
#include "ap/tattle.h"
#include "driver/swdrv.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario_party.h"
#include "mario/mario_pouch.h"

// the mod's tattle table (src/ap/ap_tables.c): {sw, enemy, threshold} per entry. sw is a byte (GSW) below 0x1000,
// else a flag (GSWF); enemy the tattle's enemy id (remapped for the enemy/boss randomizers); threshold the sw value
// from which the tattle is offered
extern s32 monosiriSWArr[45][3];

#define TATTLE_FLAG_BASE 4474 // GSWF(4474 + enemy): tattle known

// Gus, Bonetail, Atomic Boo after the table: the tattle is known, or Goombella isn't there
static BOOL ExtraTattleSkip(s32 vanilla) {
    if (swGet(ap_tattle_RemapStatic(vanilla) + TATTLE_FLAG_BASE)) {
        return TRUE;
    }
    return partyChkJoin(1) != 1;
}

USER_FUNC(ap_gor_checkChapterClears) {
    s8 count = 0;
    s32 i;

    (void)isFirstCall;
    for (i = 114; i <= 120; i++) {
        if (pouchCheckItem(i) > 0) {
            count++;
        }
    }
    evtSetValue(event, event->args[0], count);
    return EVT_RETURN_DONE;
}

USER_FUNC(ap_gor_iraiSetStartFlag) {
    (void)isFirstCall;
    swByteSet(1730 + evtGetValue(event, event->args[0]), 1);
    return EVT_RETURN_DONE;
}

USER_FUNC(ap_gor_iraiGetStartFlag) {
    (void)isFirstCall;
    evtSetValue(event, event->args[1], swByteGet(1730 + evtGetValue(event, event->args[0])));
    return EVT_RETURN_DONE;
}

USER_FUNC(ap_gor_iraiClearStartFlag) {
    (void)isFirstCall;
    swByteSet(1730 + evtGetValue(event, event->args[0]), 0);
    return EVT_RETURN_DONE;
}

USER_FUNC(ap_gor_getMonosiriItem) {
    (void)isFirstCall;
    evtSetValue(event, event->args[1], ap_state()->tattleItems[evtGetValue(event, event->args[0]) - 1]);
    return EVT_RETURN_DONE;
}

// --- the tattle check (gor_02 monosiri_check; was the mod's bMonosiri* asm hooks) ---
// The next tattle Mario can learn: the mod's 45-entry table (an entry counts from its sw value on, only with
// Goombella in the party), then Gus, Bonetail and the Atomic Boo (remapped).
USER_FUNC(ap_gor_monosiri_check) {
    static const s32 extras[3][2] = {{1213, 7}, {5085, 171}, {2226, 76}}; // flag, vanilla enemy
    EvtWord* args = event->args;
    s32 i;

    (void)isFirstCall;
    for (i = 0; i < 45; i++) {
        s32* e = monosiriSWArr[i];
        s32 value;
        e[1] = ap_tattle_RemapWord1(i, e[1]);
        value = e[0] >= 0x1000 ? swGet(e[0]) : swByteGet(e[0]);
        if (partyChkJoin(1) != 1) {
            value = 0;
        }
        if (value < e[2]) {
            continue;
        }
        if (!swGet(e[1] + TATTLE_FLAG_BASE)) {
            evtSetValue(event, args[0], 1);
            evtSetValue(event, args[1], e[1]);
            return EVT_RETURN_DONE;
        }
    }
    for (i = 0; i < 3; i++) {
        if (swGet(extras[i][0]) && !ExtraTattleSkip(extras[i][1])) {
            evtSetValue(event, args[0], 1);
            evtSetValue(event, args[1], ap_tattle_RemapStatic(extras[i][1]));
            return EVT_RETURN_DONE;
        }
    }
    evtSetValue(event, args[0], 0);
    evtSetValue(event, args[1], 0);
    return EVT_RETURN_DONE;
}

// USER_FUNC(ap_gor_TrunksItem, out): the trunks job's item: 0x51 (its AP stand-in) with troublesanity, else the Battle
// Trunks (the subrel patched kuribo4_talk's item words when the area loaded)
USER_FUNC(ap_gor_TrunksItem) {
    (void)isFirstCall;
    evtSetValue(event, event->args[0], ap_settings()->troubles ? 0x51 : 107);
    return EVT_RETURN_DONE;
}
