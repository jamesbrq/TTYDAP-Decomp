// jon (Pit of 100 Trials): the AP mod's code for this area (was the jon subrel's).
// C names (ap_jon_*) for the area's scripts: rels/jon/include/jon_ap.h.

#include "FieldEnemy.h"
#include "OWR.h"
#include "ttyd/evt_npc.h"
#include "ttyd/evtmgr_cmd.h"
#include "ttyd/npcdrv.h"

#include <cstdint>

using namespace ttyd;
using mod::owr::gState;

extern "C"
{
    int32_t enemy_info(evtmgr::EvtEntry *evt, bool firstCall); // jon.c
    int32_t evt_snd_sfxon_3d_ex(evtmgr::EvtEntry *evt, bool firstCall);
    // jon.c: the floor enemy's 26 setup tables (Goomba .. Bonetail), each an entry + terminator
    extern evt_npc::NpcSetupInfo *const ap_jon_floor_setups[26];

    // enemy_info returns the floor's battle setup in LW(2), but evt_npc_setup
    // applies each table's fixed battleInfoId (1) and the script only sets the
    // real one afterwards. Field enemy replacement is decided during setup, so
    // every floor took battle setup 1's species (AI, height) under its own model.
    int32_t ap_jon_FloorEnemyInfo(evtmgr::EvtEntry *evt, bool first)
    {
        const int32_t result = enemy_info(evt, first);
        const int32_t battleSetup = evtmgr_cmd::evtGetValue(evt, evt->evtArguments[3]);
        for (auto *setup : ap_jon_floor_setups)
            setup->battleInfoId = battleSetup;
        return result;
    }

    // Replaces the script's evt_npc_set_battle_info. Setup already rolled the
    // floor's formation; rolling again could pick a different one than the
    // replacement was built from. Keep the native copy to the enemy's parts.
    int32_t ap_jon_FloorEnemyBattleInfo(evtmgr::EvtEntry *evt, bool)
    {
        auto *name = reinterpret_cast<const char *>(evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]));
        auto *npc = evt_npc::evtNpcNameToPtr_NoAssert(evt, name);
        if (!npc)
            return 2;
        for (int i = 0; i < 4; i++)
            if (auto *part = npc->slaves[i])
                part->battleInfo = npc->battleInfo;
        mod::field_enemy::PlaceScriptedSpawn(npc);
        return 2;
    }

    // zonbaba_first_event: Bonetail's roar is only for dragon replacements (the subrel cleared the
    // command for others when the area loaded)
    int32_t ap_jon_BonetailRoar(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (gState->apSettings->bossRandomizer)
        {
            const uint8_t enemy = gState->bossLoadouts[8].enemyIds[0];
            if (enemy != 0x17 && enemy != 0x84 && enemy != 0xab)
                return 2;
        }
        return evt_snd_sfxon_3d_ex(evt, firstCall);
    }
}
