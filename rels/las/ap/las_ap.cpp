// las (Palace of Shadow): the AP mod's code for this area (was the las subrel's).
// C names (ap_las_*) for the area's scripts: rels/las/include/las_ap.h.

#include "BossPreview.h"
#include "OWR.h"
#include "gc/mtx.h"
#include "ttyd/evt_map.h"
#include "ttyd/evt_npc.h"
#include "ttyd/evtmgr_cmd.h"
#include "ttyd/npcdrv.h"

#include <cstdint>

using namespace ttyd;
using mod::owr::gState;
namespace boss_preview = mod::boss_preview;

extern "C" int32_t evt_snd_sfxon_3d_ex(evtmgr::EvtEntry *evt, bool firstCall);

namespace
{
    // Gloomtail's replacement needs its own camera unless it is Gloomtail, Hooktail or Bonetail
    // (what the subrel decided when the area loaded; the loadouts don't change during play).
    bool GloomtailReplaced()
    {
        const uint8_t replacement = gState->bossLoadouts[10].enemyIds[0];
        return gState->apSettings->bossRandomizer && replacement != 0x17 && replacement != 0x84 &&
               replacement != 0xab;
    }

    int32_t GloomtailPreviewCamera(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (firstCall)
        {
            // Vanilla restores the entrance wall for the partner close-up. The
            // replacement's angled shot crosses it again, so hide the wall and
            // foreground arch whenever returning to a replacement boss shot.
            auto *original = evt->evtArguments;
            int32_t wallArgs[] = {1, 1, PTR("S_kesu"), 1};
            evt->evtArguments = wallArgs;
            evt_map::evt_mapobj_flag_onoff(evt, true);
            int32_t archArgs[] = {1, 1, PTR("S_archi1"), 1};
            evt->evtArguments = archArgs;
            evt_map::evt_mapobj_flag_onoff(evt, true);
            evt->evtArguments = original;
        }
        return boss_preview::SceneCamera(evt, firstCall);
    }

    int32_t RestoreGloomtailPreviewGeometry(evtmgr::EvtEntry *evt, bool firstCall)
    {
        // The native call restores the arch after battle; also restore the wall
        // hidden for the replacement's pre-battle camera.
        if (firstCall)
        {
            auto *original = evt->evtArguments;
            int32_t args[] = {1, 0, PTR("S_kesu"), 1};
            evt->evtArguments = args;
            evt_map::evt_mapobj_flag_onoff(evt, true);
            evt->evtArguments = original;
        }
        return evt_map::evt_mapobj_flag_onoff(evt, firstCall);
    }

    // Native time=0 walks end only when one frame's step lands within 20 ms
    // of travel of the mark. Steps scale with real frame time, so a heavy
    // replacement preview (Smorg) can make every step overshoot that window
    // and the walk never ends. Walk for the vanilla travel time instead (a
    // timed move keeps its speed and has no arrival check), then finish on
    // the mark.
    int32_t ReplacementApproach(evtmgr::EvtEntry *evt, bool firstCall, int encounter, uint8_t vanillaEnemy)
    {
        if (!gState || !gState->apSettings || !gState->apSettings->bossRandomizer ||
            gState->bossLoadouts[encounter].enemyIds[0] == vanillaEnemy)
            return evt_npc::evt_npc_move_position(evt, firstCall);

        auto *original = evt->evtArguments;
        const char *name = reinterpret_cast<const char *>(evtmgr_cmd::evtGetValue(evt, original[0]));
        auto *npc = ::npcNameToPtr_NoAssert(name);
        const float x = evtmgr_cmd::evtGetFloat(evt, original[1]);
        const float z = evtmgr_cmd::evtGetFloat(evt, original[2]);
        int32_t result;
        if (firstCall && npc)
        {
            // The duration is only read on the first call.
            int32_t args[6];
            for (int i = 0; i < 6; ++i) args[i] = original[i];
            const float speed = evtmgr_cmd::evtGetFloat(evt, original[4]);
            gc::vec3 delta = {x - npc->position.x, 0.0f, z - npc->position.z};
            if (args[3] == 0 && speed > 0.1f)
                args[3] = static_cast<int32_t>(gc::mtx::PSVECMag(&delta) / speed * 1000.0f) + 1;
            evt->evtArguments = args;
            result = evt_npc::evt_npc_move_position(evt, true);
            evt->evtArguments = original;
        }
        else
            result = evt_npc::evt_npc_move_position(evt, firstCall);

        if (result == 2 && npc)
        {
            const float dx = npc->position.x - x, dz = npc->position.z - z;
            if (dx * dx + dz * dz > 1.0f)
            {
                // Lag or a collision can end the timer off the mark. Finish
                // at the scripted X/Z, retaining floor Y.
                int32_t positionArgs[] = {original[0], original[1], FLOAT(npc->position.y), original[2]};
                evt->evtArguments = positionArgs;
                evt_npc::evt_npc_set_position(evt, true);
                evt->evtArguments = original;
            }
        }
        return result;
    }
} // namespace

extern "C"
{
    // bonbaba_evt (Gloomtail): the roar before the fight; skipped for a replacement boss
    int32_t ap_las_GloomtailRoar(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (GloomtailReplaced())
            return 2;
        return evt_snd_sfxon_3d_ex(evt, firstCall);
    }

    // bonbaba_evt: the boss camera, with the wall and arch hidden for a replacement boss
    int32_t ap_las_GloomtailCamera(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (GloomtailReplaced())
            return GloomtailPreviewCamera(evt, firstCall);
        return boss_preview::SceneCamera(evt, firstCall);
    }

    // bonbaba_evt: after the battle, the arch (and for a replacement boss also the wall) comes back
    int32_t ap_las_GloomtailArch(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (GloomtailReplaced())
            return RestoreGloomtailPreviewGeometry(evt, firstCall);
        return evt_map::evt_mapobj_flag_onoff(evt, firstCall);
    }

    // last_evt_3: the Shadow Queen's first phase counts as won (result 1 -> 5)
    int32_t ap_las_sqPhase1BattleResult(evtmgr::EvtEntry *evt, bool isFirstCall)
    {
        const int32_t ret = evt_npc::evt_npc_get_battle_result(evt, isFirstCall);
        if (evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]) == 1)
            evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], 5);
        return ret;
    }

    int32_t ap_las_GrodusDialogue(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (firstCall) boss_preview::SetPalaceEncounter(12);
        return boss_preview::SceneDialogue(evt, firstCall);
    }

    int32_t ap_las_BowserReveal(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (firstCall) boss_preview::SetPalaceEncounter(11);
        return evt_npc::evt_npc_set_position(evt, firstCall);
    }

    int32_t ap_las_BowserApproach(evtmgr::EvtEntry *evt, bool firstCall)
    {
        return ReplacementApproach(evt, firstCall, 11, 0x90);
    }

    int32_t ap_las_SirensApproach(evtmgr::EvtEntry *evt, bool firstCall)
    {
        return ReplacementApproach(evt, firstCall, 9, 0x87);
    }

    int32_t ap_las_Queen1Reveal(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (firstCall) boss_preview::SetPalaceEncounter(13);
        return evt_npc::evt_npc_set_position(evt, firstCall);
    }

    int32_t ap_las_Queen2Reveal(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (firstCall) boss_preview::SetPalaceEncounter(14);
        return evt_npc::evt_npc_set_position(evt, firstCall);
    }

    int32_t ap_las_QueenDefeated(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (firstCall) boss_preview::SetPalaceEncounter(-1);
        return evt_npc::evt_npc_set_position(evt, firstCall);
    }
}
