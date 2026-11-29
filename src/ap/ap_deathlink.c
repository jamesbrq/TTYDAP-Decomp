// AP: death link (include/ap/deathlink.h; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP rel/source/OWR.cpp
// (deathlink_evt, deathLinkSafeToTrigger, OWR::Update's death-link block, seqSetSeqHook's game-over check).

#include "ap/deathlink.h"
#include "ap/state.h"
#include "ap/util.h"
#include "driver/npcdrv.h"
#include "evt/evt_cmd.h"
#include "evt/evt_fade.h"
#include "evt/evt_seq.h"
#include "manager/evtmgr.h"
#include "mario/mario.h"

s32 ap_seqGetState(void); // seqdrv.c (AP_MOD): seqWork.state

static EVT_BEGIN(deathlink_evt)
    CALL(evt_fade_set_mapchange_type, 1, -1, 600, -1, -1)
    CALL(evt_seq_set_seq, SEQ_GAME_OVER, 0, 0)
    RETURN
EVT_END()

/**
 * Forcing a game over over a pending battle or map change, or while a sequence is still loading, crashes: it only
 * starts once the current sequence runs with nothing pending, like the game's own field game over in seq_gameMain
 * (state 1, fade done, !seqCheckSeq()).
 */
static BOOL safeToTrigger(void) {
    s32 state;

    if (!ap_checkIfInGame() || seqCheckSeq()) {
        return FALSE;
    }
    state = ap_seqGetState();
    if (seqGetSeq() == SEQ_BATTLE) {
        return state == 5; // seq_battleMain: the battle is loaded, battleSeqEndCheck's loop
    }
    // Field: the map faded in, no encounter in flight (FBAT_MODE_BATTLE spans the encounter's start to the
    // post-battle cleanup) and Mario free, so no loading-zone exit, pickup or cutscene is mid-transition
    return state == 1 && fbatGetPointer()->mode != FBAT_MODE_BATTLE && marioChkKey() != 0 && !marioCtrlOffChk();
}

void ap_deathlink_Update(void) {
    APSettings* settings = ap_settings();
    SequenceType seq;

    if (!settings->deathLinkTriggered) {
        return;
    }
    // Deferred until safe instead of firing on arrival; dropped when no file runs (title, file select) or a game
    // over is already underway
    seq = seqGetSeq();
    if (seq == SEQ_LOGO || seq == SEQ_TITLE || seq == SEQ_LOAD || seq == SEQ_GAME_OVER) {
        settings->deathLinkTriggered = 0;
    } else if (safeToTrigger()) {
        settings->deathLinkTriggered = 0;
        evtEntryType(deathlink_evt, 30, 0, 26);
    }
}

void ap_deathlink_OnSetSeq(SequenceType seq) {
    ApState* st = ap_state();

    if (seq == SEQ_GAME_OVER && !st->firstDeath) {
        st->apSettings->deathLinkSent = 1;
        st->firstDeath = TRUE;
    }
    if (seq == SEQ_TITLE && st->firstDeath) {
        st->firstDeath = FALSE;
    }
}
