// AP: the area RELs' entry points into main.dol for the randomizers, and the pointers areas hold while loaded.
// Ported from TTYDAP rel/source/area_api.cpp (ap/PLAN-mod-port.md phase 1). The enemy and boss randomizers
// themselves are still the mod's C++ (OWR.cpp) until phase 8; they're called through include/ap/mod.h.

#include "ap/area_api.h"
#include "ap/mod.h"
#include "ap/state.h"
#include "manager/evtmgr_cmd.h"

BattleGroupSetup* ap_las17_groups[4] = {NULL, NULL, NULL, NULL};
void (*ap_tou_ranking_reset)(void) = NULL;

void ap_apply_area_groups(const ApAreaGroups* g) {
    ApGroupRange range;

    ap_owr_ReserveAreaTables(g->groups ? g->groupEnd - g->groupStart + 1 : 0,
                             g->bosses ? g->bossEnd - g->bossStart + 1 : 0);
    if (g->groups) {
        range.start = g->groupStart;
        range.end = g->groupEnd;
        ap_owr_ApplyEnemyGroups(g->groups - g->groupStart, &range);
    }
    if (g->bosses) {
        range.start = g->bossStart;
        range.end = g->bossEnd;
        ap_owr_ApplyBossGroups(g->bosses - g->bossStart, g->bossSetups - g->bossStart, &range);
    }
}

USER_FUNC(ap_evt_get_setting) {
    EvtWord* args = event->args;
    s32 offset = evtGetValue(event, args[0]);
    const u8* settings = (const u8*)ap_settings();

    evtSetValue(event, args[1], settings[offset]);
    return EVT_RETURN_DONE;
}
