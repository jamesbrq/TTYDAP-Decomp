// tou (Glitzville): the AP mod's code for this area (was the tou subrel's).
// C names (ap_tou_*) for the area's scripts: rels/tou/include/tou_ap.h.

#include "evt_cmd.h"
#include "ttyd/evt_item.h"
#include "ttyd/evtmgr_cmd.h"
#include "ttyd/swdrv.h"
#include "ttyd/tou.h"

#include <cstdint>

using namespace ttyd;
using ttyd::tou::RankingData;
using ttyd::tou::RankingEntry;

namespace
{
    constexpr int32_t kIri13FlagBase = 6333;
    // the Glitzville trunks' item ids: the low-memory block Rom.py fills (fixed address, .init)
    uint16_t *const iri_13_item_ids = reinterpret_cast<uint16_t *>(0x80003D00);
}

extern "C"
{
    extern RankingData *rank_wp;           // tou.c
    void rankingControll(void);            // tou.c
    extern const int32_t *const ap_tou_iri_13_pos; // tou_06.c: the trunks' 25 {x, y, z} spots

    // The area REL loaded: once the chapter is done (GSW(1703) >= 28), the arena's fighter flags are
    // reset a single time (GSWF(2496)), so the postgame ladder starts over (the subrel's main())
    void ap_tou_prolog(void)
    {
        if (swdrv::swByteGet(1703) >= 28 && !swdrv::swGet(2496))
        {
            swdrv::swSet(2496);
            for (int i = 0; i < 20; i++)
                swdrv::swClear(2465 + i); // per-fighter beaten flags (0x9A1+)
            swdrv::swClear(2383);
            swdrv::swClear(2392);
            swdrv::swClear(2399);
            swdrv::swClear(2400);
            swdrv::swClear(2403);
            swdrv::swClear(2529); // fight-record valid flag (0x9E1)
            swdrv::swClear(2532);
        }
    }

    // USER_FUNC(ap_tou_setRanking, rank): moves Mario to the rank (Grubba's / Jolene's bribes)
    int32_t ap_tou_setRanking(evtmgr::EvtEntry *evt, bool)
    {
        int target_rank = evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]);
        RankingData *ranking_data = rank_wp;
        RankingEntry *entries = ranking_data->entries;
        int player_index = -1;
        for (int i = 0; i < ranking_data->count; i++)
        {
            if (entries[i].player_id == 0x14)
            {
                player_index = i;
                break;
            }
        }
        if (player_index == -1)
            return 2; // Player not found
        if (target_rank < player_index)
        {
            for (int i = player_index - 1; i >= 0; i--)
            {
                if (i < target_rank)
                    break;
                entries[i].flags |= TOU_FLAG_WIN;
            }
        }
        else
        {
            for (int i = player_index + 1; i < ranking_data->count; i++)
            {
                if (i > target_rank)
                    break;
                entries[i].flags &= ~TOU_FLAG_WIN;
            }
        }
        swdrv::swSet(2443);   // Set win condition flag so we fight the next rank
        swdrv::swClear(2532); // Clear this flag so rank up fights dont follow us.
        rankingControll();
        return 2;
    }

    // USER_FUNC(ap_tou_checkShorts, out): how many of the 20 trunk checks are collected
    int32_t ap_tou_checkShorts(evtmgr::EvtEntry *evt, bool)
    {
        int shortsChecked = 0;
        for (int i = 0; i < 20; i++)
        {
            if (swdrv::swGet(kIri13FlagBase + i) > 0)
                shortsChecked += 1;
        }
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], shortsChecked);
        return 2;
    }

    // USER_FUNC(ap_tou_iri_13_get_item, i, item, flag): trunk i's item and collected flag
    int32_t ap_tou_iri_13_get_item(evtmgr::EvtEntry *evt, bool)
    {
        int32_t i = evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]);
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[1], iri_13_item_ids[i]);
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[2], kIri13FlagBase + i);
        return 2;
    }

    // USER_FUNC(ap_tou_iri_13_item_entry, i, name): spawns trunk i at its fixed vanilla spot.
    // evt_item_entry takes its collected-flag argument UNEVALUATED (the raw evt word), so the flag
    // can't go through an LW: call it with a temporary argument list holding a GSWF immediate.
    int32_t ap_tou_iri_13_item_entry(evtmgr::EvtEntry *evt, bool isFirstCall)
    {
        int32_t i = evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]);
        int32_t args[8] = {
            evt->evtArguments[1],       // name (LW(6); the wrapper evaluates it)
            iri_13_item_ids[i],         // item id immediate
            ap_tou_iri_13_pos[i * 3 + 0], // x (fixed vanilla spot for trunk i)
            ap_tou_iri_13_pos[i * 3 + 1], // y
            ap_tou_iri_13_pos[i * 3 + 2], // z
            16,                         // mode (vanilla trunk mode)
            GSWF(kIri13FlagBase + i),   // collected flag, read raw by the wrapper
            0,                          // no pickup script
        };
        int32_t *saved = evt->evtArguments;
        evt->evtArguments = args;
        int32_t ret = evt_item::evt_item_entry(evt, isFirstCall);
        evt->evtArguments = saved;
        return ret;
    }
}
