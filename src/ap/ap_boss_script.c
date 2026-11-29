// AP: the boss randomizer's script patches (ap/archive/PLAN-mod-port.md phase 2), ported from TTYDAP
// rel/source/boss_script.cpp. A boss whose HP the randomizer scaled gets its HP thresholds (the points where it
// changes phase or comments) scaled the same way; the words patched are in the scripts of the unit pack loaded for
// the battle. A patch is skipped if its pack somehow isn't loaded.

#include "ap/boss_script.h"
#include "ap/unit_packs.h"
#include "battle/battle_event_cmd.h"
#include "battle/battle_unit.h"
#include "evt/evt_cmd.h"

#define AP_EXTRA(e) ((EvtWord*)ap_unit_packs_GetExtra(e))

void GoldChorobonPatches(int scaledHp) {
    EvtWord* damage = AP_EXTRA(AP_EXTRA_GOLD_CHOROBON_DAMAGE_EVENT);

    if (damage == NULL) {
        return;
    }
    damage[99] = (scaledHp * 70) / 100;
}

/**
 * The Fuzzy Horde's damage reaction counts the Fuzzies left with a native call; this counts them by remaining HP
 * instead (50 Fuzzies per group, rounded up), so a scaled horde splits at the same points. Word 5 (the native call's
 * function) is copied from the unit's own damage event when patched.
 */
static EVT_BEGIN(hordeScaledDamageEvent)
    CALL(btlevtcmd_GetHp, -2, LW(13))
    EVT_CMD(2, OPCODE_USER_FUNC), 0, LW(15), // the native living-Fuzzy count (function set in FuzzyHordePatches)
    CALL(btlevtcmd_GetMaxHp, -2, LW(14))
    IF_INT_GREATER(LW(14), 0)
        IF_INT_LESS(LW(13), 0)
            SET_VALUE(LW(13), 0)
        END_IF
        // remaining HP rounded up to whole groups of 50 Fuzzies
        MULTIPLY(LW(13), 20)
        ADD(LW(13), LW(14))
        SUBTRACT(LW(13), 1)
        DIVIDE(LW(13), LW(14))
        MULTIPLY(LW(13), 50)
        SUBTRACT(LW(15), LW(13))
        IF_INT_GREATER(LW(15), 0)
            ADD(LW(15), 49)
            DIVIDE(LW(15), 50)
        ELSE
            SET_VALUE(LW(15), 0)
        END_IF
    ELSE
        SET_VALUE(LW(15), 0)
    END_IF
    RETURN
EVT_END()

void FuzzyHordePatches(int scaledHp) {
    EvtWord* damage = AP_EXTRA(AP_EXTRA_CHOROBON_GUNDAN_DAMAGE_EVENT);
    BattleUnitKind* horde = ap_unit_packs_GetKind(0x15);

    if (damage == NULL) {
        return;
    }
    hordeScaledDamageEvent[5] = damage[15];
    // replace the four-word GetDamage call without moving the rest of the event
    damage[0] = EVT_CMD(1, OPCODE_RUN_CHILD_EVT);
    damage[1] = (EvtWord)hordeScaledDamageEvent;
    damage[2] = EVT_CMD(1, OPCODE_WAIT_MSEC);
    damage[3] = 0;
    if (horde != NULL) {
        horde->maxHp = scaledHp;
    }
}

void HooktailPatches(int scaledHp) {
    EvtWord* negotiation = AP_EXTRA(AP_EXTRA_GONBABA_NEGOTIATION_EVENT);

    if (negotiation == NULL) {
        return;
    }
    negotiation[927] = (scaledHp * 50) / 100;
    negotiation[951] = (scaledHp * 50) / 100;
}

void MagnumBattenderPatches(int scaledHp) {
    EvtWord* damage = AP_EXTRA(AP_EXTRA_MAGNUM_BATTENDER_DAMAGE_EVENT);

    if (damage == NULL) {
        return;
    }
    damage[41] = (scaledHp * 23) / 100;
}

void FakerMarioPatches(int scaledHp) {
    EvtWord* phase = AP_EXTRA(AP_EXTRA_FAKER_MARIO_PHASE_EVENT);

    (void)scaledHp;
    if (phase == NULL) {
        return;
    }
    // boss scaling can repatch the shared rematch event after area setup: keep Vivian's comeback IF false
    // (0 == 1) at every turn
    phase[11] = 0;
    phase[12] = 1;
}

void Kanbu3Patches(int scaledHp) {
    EvtWord* damage = AP_EXTRA(AP_EXTRA_KANBU3_DAMAGE_EVENT);
    EvtWord* dead = AP_EXTRA(AP_EXTRA_KANBU3_DEAD_EVENT);

    if (damage == NULL || dead == NULL) {
        return;
    }
    damage[100] = (scaledHp * 50) / 100;
    dead[166] = (scaledHp * 20) / 100;
    dead[184] = (scaledHp * 20) / 100;
    dead[202] = (scaledHp * 20) / 100;
    dead[220] = (scaledHp * 20) / 100;
    dead[238] = (scaledHp * 20) / 100;
}

void MagnumBattenderMKIIPatches(int scaledHp) {
    EvtWord* damage = AP_EXTRA(AP_EXTRA_MAGNUM_BATTENDER_MKII_DAMAGE_EVENT);

    if (damage == NULL) {
        return;
    }
    damage[41] = (scaledHp * 20) / 100;
}

static EVT_BEGIN(crumpNoTutorialPhase)
    RETURN
EVT_END()

/** Stands in for the tutorial NPC's calls in Crump's init (keeps their size). */
static USER_FUNC(skipCrumpTutorialCall) {
    (void)event;
    (void)isFirstCall;
    return EVT_RETURN_DONE;
}

void TutorialCrumpPatches(BattleUnitKind* kind) {
    static const s32 npcCalls[] = {25, 30, 35, 41};
    EvtWord* init;
    BattleDataEntry* entry;
    s32 i;

    if (kind == NULL || kind->unitType != 0x06 || kind->initEventCode == NULL) {
        return;
    }
    init = kind->initEventCode;
    // keep the command sizes: skip the tutorial-only NPC's spawn, its stored id, placement and home position;
    // Crump's own attack and wait setup stays
    init[19] = (EvtWord)crumpNoTutorialPhase;
    for (i = 0; i < 4; i++) {
        init[npcCalls[i]] = (EvtWord)skipCrumpTutorialCall;
    }
    if (kind->dataTable == NULL) {
        return;
    }
    for (entry = kind->dataTable; entry->tag != 0; entry++) {
        EvtWord* dead;
        if (entry->tag != 0x31 || entry->data == NULL) {
            continue;
        }
        dead = (EvtWord*)entry->data;
        // after the death effects, coins/EXP and WaitAttackEnd, Crump dies directly: no Goombella conversation
        // and no turning Mario toward her
        for (i = 0; i < 4; i++) {
            dead[173 + i] = dead[270 + i];
        }
        dead[177] = EVT_CMD(0, OPCODE_END_EVT); // RETURN
        dead[178] = EVT_CMD(0, OPCODE_END_SCRIPT);
        break;
    }
}
