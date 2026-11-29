// rsh (Excess Express): the AP code of this area (was the rsh subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md).
// C names (ap_rsh_*) for the area's scripts: rels/rsh/include/rsh_ap.h.

#include "rsh_ap.h"
#include "ap/boss_preview.h"
#include "ap/state.h"
#include "evt/evt_npc.h"
#include "evt/evt_snd.h"
#include "manager/evtmgr_cmd.h"
#include "party/party_motion.h"

USER_FUNC(ap_rsh_06_evt_moamoa_fusion); // rsh_06.c
void ap_rsh_06_ext_moamoa_dispent(void); // rsh_06.c

static BOOL ReplacedSmorg(void) {
    ApState* st = ap_state();
    return st != NULL && st->apSettings != NULL && st->apSettings->bossRandomizer &&
           st->bossLoadouts[18].enemyIds[0] != 0x6b;
}

// USER_FUNC(ap_rsh_SmorgReplaced, out): 1 if the boss randomizer replaced Smorg; evt_great_moamoa then skips the
// swarm's sounds and the staged transformation (the subrel's SmorgIntro cleared those words at run time)
USER_FUNC(ap_rsh_SmorgReplaced) {
    (void)isFirstCall;
    evtSetValue(event, event->args[0], ReplacedSmorg() ? 1 : 0);
    return EVT_RETURN_DONE;
}

USER_FUNC(ap_rsh_SmorgTransformSound) {
    if (!ReplacedSmorg()) {
        return evt_snd_sfxon(event, isFirstCall);
    }
    evtSetValue(event, event->args[1], 0);
    return EVT_RETURN_DONE;
}

void ap_rsh_SmorgSwarmDisplay(void) {
    // The fused swarm has its own renderer, independent of the base NPC. Keep it for the buildup and passenger
    // release, hide it for replacements.
    if (!ap_boss_preview_HasSmorgReplacement()) {
        ap_rsh_06_ext_moamoa_dispent();
    }
}

USER_FUNC(ap_rsh_SmorgFusion) {
    s32 result;

    if (isFirstCall) {
        ap_boss_preview_SetSmorgFormed(FALSE);
    }
    result = ap_rsh_06_evt_moamoa_fusion(event, isFirstCall);
    if (result == EVT_RETURN_DONE) {
        ap_boss_preview_SetSmorgFormed(TRUE);
    }
    return result;
}

USER_FUNC(ap_rsh_SmorgDefeated) {
    ap_boss_preview_SetSmorgFormed(FALSE);
    return evt_npc_set_anim(event, isFirstCall);
}
