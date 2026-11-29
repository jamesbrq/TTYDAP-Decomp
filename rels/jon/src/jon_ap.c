// jon (Pit of 100 Trials): the AP code of this area (was the jon subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md).
// C names (ap_jon_*) for the area's scripts: rels/jon/include/jon_ap.h.

#include "jon_ap.h"
#include "ap/field_enemy.h"
#include "ap/state.h"
#include "driver/npcdrv.h"
#include "evt/evt_npc.h"
#include "evt/evt_snd.h"
#include "manager/evtmgr_cmd.h"

USER_FUNC(enemy_info); // jon.c (AP: global)
// jon.c: the floor enemy's 26 setup tables (Goomba .. Bonetail), each an entry + terminator
extern NpcSetupInfo* const ap_jon_floor_setups[26];

// enemy_info returns the floor's battle setup in LW(2), but evt_npc_setup applies each table's fixed battleInfoId (1)
// and the script only sets the real one afterwards. Field enemy replacement is decided during setup, so every floor
// took battle setup 1's species (AI, height) under its own model.
USER_FUNC(ap_jon_FloorEnemyInfo) {
    s32 result = enemy_info(event, isFirstCall);
    s32 battleSetup = evtGetValue(event, event->args[3]);
    s32 i;

    for (i = 0; i < 26; i++) {
        ap_jon_floor_setups[i]->battleInfoId = battleSetup;
    }
    return result;
}

// Replaces the script's evt_npc_set_battle_info. Setup already rolled the floor's formation; rolling again could pick
// a different one than the replacement was built from. Keep the native copy to the enemy's parts.
USER_FUNC(ap_jon_FloorEnemyBattleInfo) {
    const char* name = (const char*)evtGetValue(event, event->args[0]);
    NpcEntry* npc = evtNpcNameToPtr_NoAssert(event, name);
    s32 i;

    (void)isFirstCall;
    if (npc == NULL) {
        return EVT_RETURN_DONE;
    }
    for (i = 0; i < 4; i++) {
        NpcEntry* part = npc->slaves[i];
        if (part != NULL) {
            part->battleInfo = npc->battleInfo;
        }
    }
    ap_field_enemy_PlaceScriptedSpawn(npc);
    return EVT_RETURN_DONE;
}

// zonbaba_first_event: Bonetail's roar is only for dragon replacements (the subrel cleared the command for others
// when the area loaded)
USER_FUNC(ap_jon_BonetailRoar) {
    if (ap_settings()->bossRandomizer) {
        u8 enemy = ap_state()->bossLoadouts[8].enemyIds[0];
        if (enemy != 0x17 && enemy != 0x84 && enemy != 0xab) {
            return EVT_RETURN_DONE;
        }
    }
    return evt_snd_sfxon_3d_ex(event, isFirstCall);
}
