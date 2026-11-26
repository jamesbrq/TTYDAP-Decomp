// rsh (Excess Express): the AP mod's code for this area (was the rsh subrel's).
// C names (ap_rsh_*) for the area's scripts: rels/rsh/include/rsh_ap.h.

#include "BossPreview.h"
#include "OWR.h"
#include "ttyd/evt_npc.h"
#include "ttyd/evt_snd.h"
#include "ttyd/evtmgr_cmd.h"

#include <cstdint>

using namespace ttyd;
using mod::owr::gState;

extern "C"
{
    int32_t ap_rsh_06_evt_moamoa_fusion(evtmgr::EvtEntry *evt, bool firstCall); // rsh_06.c
    void ap_rsh_06_ext_moamoa_dispent();                                         // rsh_06.c
}

namespace
{
    bool ReplacedSmorg()
    {
        return gState && gState->apSettings && gState->apSettings->bossRandomizer &&
               gState->bossLoadouts[18].enemyIds[0] != 0x6b;
    }
} // namespace

extern "C"
{
    // USER_FUNC(ap_rsh_SmorgReplaced, out): 1 if the boss randomizer replaced Smorg; evt_great_moamoa
    // then skips the swarm's sounds and the staged transformation (the subrel's SmorgIntro cleared
    // those words at run time)
    int32_t ap_rsh_SmorgReplaced(evtmgr::EvtEntry *evt, bool)
    {
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], ReplacedSmorg() ? 1 : 0);
        return 2;
    }

    int32_t ap_rsh_SmorgTransformSound(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (!ReplacedSmorg()) return evt_snd::evt_snd_sfxon(evt, firstCall);
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[1], 0);
        return 2;
    }

    void ap_rsh_SmorgSwarmDisplay()
    {
        // The fused swarm has its own renderer, independent of the base NPC.
        // Keep it for the buildup and passenger release, hide it for replacements.
        if (!mod::boss_preview::HasSmorgReplacement()) ap_rsh_06_ext_moamoa_dispent();
    }

    int32_t ap_rsh_SmorgFusion(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (firstCall) mod::boss_preview::SetSmorgFormed(false);
        const int32_t result = ap_rsh_06_evt_moamoa_fusion(evt, firstCall);
        if (result == 2) mod::boss_preview::SetSmorgFormed(true);
        return result;
    }

    int32_t ap_rsh_SmorgDefeated(evtmgr::EvtEntry *evt, bool firstCall)
    {
        mod::boss_preview::SetSmorgFormed(false);
        return evt_npc::evt_npc_set_anim(evt, firstCall);
    }
}
