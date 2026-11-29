// tou (Glitzville): the AP code both Glitzville RELs link (tou.rel and tou3.rel, ap/rel_splits.json; was the tou
// subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md). C names (ap_tou_*) for the area's scripts:
// rels/tou/include/tou_ap.h.

#include "tou_ap.h"
#include "tou_ranking.h"
#include "driver/swdrv.h"
#include "evt/evt_item.h"
#include "manager/evtmgr_cmd.h"

#define IRI_13_FLAG_BASE 6333
// the Glitzville trunks' item ids: the low-memory block Rom.py fills (fixed address, .init)
#define iri_13_item_ids ((u16*)0x80003D00)

extern RankWork* rank_wp;                 // tou.c (AP: global)
void rankingControll(void);               // tou.c (AP: global)
extern const s32* const ap_tou_iri_13_pos; // tou_06.c: the trunks' 25 {x, y, z} spots

// The area REL loaded: once the chapter is done (GSW(1703) >= 28), the arena's fighter flags are reset a single time
// (GSWF(2496)), so the postgame ladder starts over (the subrel's main())
void ap_tou_prolog(void) {
    s32 i;

    if (swByteGet(1703) >= 28 && !swGet(2496)) {
        swSet(2496);
        for (i = 0; i < 20; i++) {
            swClear(2465 + i); // per-fighter beaten flags (0x9A1+)
        }
        swClear(2383);
        swClear(2392);
        swClear(2399);
        swClear(2400);
        swClear(2403);
        swClear(2529); // fight-record valid flag (0x9E1)
        swClear(2532);
    }
}

// USER_FUNC(ap_tou_setRanking, rank): moves Mario to the rank (Grubba's / Jolene's bribes)
USER_FUNC(ap_tou_setRanking) {
    s32 target_rank = evtGetValue(event, event->args[0]);
    RankWork* ranking_data = rank_wp;
    RankEntry* entries = ranking_data->entries;
    s32 player_index = -1;
    s32 i;

    (void)isFirstCall;
    for (i = 0; i < ranking_data->count; i++) {
        if (entries[i].id == 0x14) {
            player_index = i;
            break;
        }
    }
    if (player_index == -1) {
        return EVT_RETURN_DONE; // Player not found
    }
    if (target_rank < player_index) {
        for (i = player_index - 1; i >= 0; i--) {
            if (i < target_rank) {
                break;
            }
            entries[i].flags |= RANK_FLAG_BEATEN; // the mod's TOU_FLAG_WIN
        }
    } else {
        for (i = player_index + 1; i < ranking_data->count; i++) {
            if (i > target_rank) {
                break;
            }
            entries[i].flags &= ~RANK_FLAG_BEATEN;
        }
    }
    swSet(2443);   // Set win condition flag so we fight the next rank
    swClear(2532); // Clear this flag so rank up fights dont follow us.
    rankingControll();
    return EVT_RETURN_DONE;
}

// USER_FUNC(ap_tou_checkShorts, out): how many of the 20 trunk checks are collected
USER_FUNC(ap_tou_checkShorts) {
    s32 shortsChecked = 0;
    s32 i;

    (void)isFirstCall;
    for (i = 0; i < 20; i++) {
        if (swGet(IRI_13_FLAG_BASE + i) > 0) {
            shortsChecked += 1;
        }
    }
    evtSetValue(event, event->args[0], shortsChecked);
    return EVT_RETURN_DONE;
}

// USER_FUNC(ap_tou_iri_13_get_item, i, item, flag): trunk i's item and collected flag
USER_FUNC(ap_tou_iri_13_get_item) {
    s32 i = evtGetValue(event, event->args[0]);

    (void)isFirstCall;
    evtSetValue(event, event->args[1], iri_13_item_ids[i]);
    evtSetValue(event, event->args[2], IRI_13_FLAG_BASE + i);
    return EVT_RETURN_DONE;
}

// USER_FUNC(ap_tou_iri_13_item_entry, i, name): spawns trunk i at its fixed vanilla spot. evt_item_entry takes its
// collected-flag argument UNEVALUATED (the raw evt word), so the flag can't go through an LW: call it with a temporary
// argument list holding a GSWF immediate.
USER_FUNC(ap_tou_iri_13_item_entry) {
    s32 i = evtGetValue(event, event->args[0]);
    EvtWord args[8];
    EvtWord* saved;
    s32 ret;

    args[0] = event->args[1];               // name (LW(6); the wrapper evaluates it)
    args[1] = iri_13_item_ids[i];           // item id immediate
    args[2] = ap_tou_iri_13_pos[i * 3 + 0]; // x (fixed vanilla spot for trunk i)
    args[3] = ap_tou_iri_13_pos[i * 3 + 1]; // y
    args[4] = ap_tou_iri_13_pos[i * 3 + 2]; // z
    args[5] = 16;                           // mode (vanilla trunk mode)
    args[6] = GSWF(IRI_13_FLAG_BASE + i);   // collected flag, read raw by the wrapper
    args[7] = 0;                            // no pickup script
    saved = event->args;
    event->args = args;
    ret = evt_item_entry(event, isFirstCall);
    event->args = saved;
    return ret;
}
