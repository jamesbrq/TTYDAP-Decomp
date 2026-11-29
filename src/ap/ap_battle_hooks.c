// AP: the boss and enemy randomizers' battle rules (include/ap/battle_hooks.h; ap/archive/PLAN-mod-port.md phase 8b). Ported
// from TTYDAP rel/source/OWR.cpp (InterruptStopHook, BattleCheckConcludedHook, btlseqFirstAct_Hook,
// IsFirstStrikeUnsafe; npcSetupBattleInfoHook is in npcdrv.c).

#include "ap/battle_hooks.h"
#include "ap/client_teleport.h"
#include "ap/state.h"
#include "ap/util.h"
#include "battle/battle.h"
#include "battle/battle_unit.h"
#include "driver/npcdrv.h"
#include "evt/evt_cmd.h"
#include "manager/evtmgr.h"
#include "manager/evtmgr_cmd.h"
#include <string.h>

// the game's functions (battle_event_cmd.c, battle_seq.c)
BOOL BattleCheckConcluded_vanilla(BattleWork* wp); // battle_seq.c: the game's BattleCheckConcluded

#define UNIT_SLOTS 0x40

/** The Shadow Queen's room: her battle continues past a scripted end. */
static BOOL inShadowQueenRoom(void) {
    const char* currentMap = ap_GetCurrentMap();

    return currentMap && strcmp(currentMap, "las_29") == 0;
}

BOOL ap_battle_InterruptStop(EventEntry* event, BOOL isFirstCall) {
    BattleWork* bw;
    BattleUnit* u;
    s32 i;

    if (isFirstCall && (ap_state()->apSettings->bossRandomizer != 0) && evtGetValue(event, event->args[0]) == 1) {
        if (!inShadowQueenRoom()) {
            bw = _battleWorkPointer;
            for (i = 0; i < UNIT_SLOTS; i++) {
                u = BattleGetUnitPtr(bw, i);
                if (!u || u->currentKind > UNIT_BONETAIL) {
                    continue;
                }
                u->currentHp = 0;
                u->attributeFlags |= kInactive;
            }
            bw->flags |= BATTLE_FLAG_ESCAPED;
            return TRUE;
        }
    }
    return FALSE;
}

BOOL ap_battle_CheckConcluded(BattleWork* wp) {
    BOOL concluded;
    BOOL enemyAlive;
    BattleUnit* u;
    s32 i;

    // The client's memory test ends a battle at its first turn check: BATTLE_FLAG_INTERRUPT_STOP, as
    // btlevtcmd_InterruptStop type 1; the battle then ends normally (result 5) and the field returns
    if (ap_client_teleport_TakeForcedBattleEnd()) {
        wp->flags |= BATTLE_FLAG_INTERRUPT_STOP;
        return TRUE;
    }
    concluded = BattleCheckConcluded_vanilla(wp);
    if (concluded && (ap_state()->apSettings->bossRandomizer != 0)) {
        if (inShadowQueenRoom()) {
            enemyAlive = FALSE;
            for (i = 0; i < UNIT_SLOTS; i++) {
                u = BattleGetUnitPtr(wp, i);
                if (!u || u->currentKind > UNIT_BONETAIL) {
                    continue;
                }
                if ((u->attributeFlags & kInactive) == 0 && u->currentHp > 0) {
                    enemyAlive = TRUE;
                    break;
                }
            }
            if (!enemyAlive) {
                wp->flags |= BATTLE_FLAG_INTERRUPT_STOP;
            }
        }
    }
    return concluded;
}

static BOOL isFirstStrikeUnsafe(s32 unitType) {
    return unitType == 0x54    // Ember
           || unitType == 0x55 // Lava Bubble
           || unitType == 0x7C; // Phantom Ember
}

void ap_battle_FirstAct(BattleWork* wp) {
    FieldBattleInfo* info;
    s32* firstAttackType;
    BattleUnit* u;
    s32 i;

    if ((ap_state()->apSettings->enemyRandomizer != 0)) {
        info = wp->fbatInfo;
        firstAttackType = info ? (s32*)&info->firstAttack : NULL;
        if (firstAttackType && *firstAttackType >= 9) {
            for (i = 0; i < UNIT_SLOTS; i++) {
                u = BattleGetUnitPtr(wp, i);
                if (!u || u->alliance != 1) { // first enemy-alliance unit only
                    continue;
                }
                if (isFirstStrikeUnsafe(u->currentKind)) {
                    *firstAttackType = 0;
                }
                break;
            }
        }
    }
}
