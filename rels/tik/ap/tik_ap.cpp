// tik (Rogueport Underground): the AP mod's code for this area (was the tik subrel's).
// C names (ap_tik_*) for the area's scripts: rels/tik/include/tik_ap.h.

#include "OWR.h"
#include "ttyd/evtmgr_cmd.h"
#include "ttyd/mapdrv.h"
#include "ttyd/mario_pouch.h"
#include "ttyd/swdrv.h"

#include <cinttypes>
#include <cstdint>
#include <cstdio>

using namespace ttyd;
using mod::owr::gState;

namespace
{
    const int maniacPrices[] = {1, 2, 3, 4, 4, 4, 5, 6, 6, 7, 8, 10, 10, 15, 15};
}

extern "C"
{
    // USER_FUNC(ap_tik_checkChapterRequirements, out): 1 if Mario has the crystal stars the seed's
    // palace needs
    int32_t ap_tik_checkChapterRequirements(evtmgr::EvtEntry *evt, bool)
    {
        int8_t count = 0;
        for (int i = 114; i <= 120; i++)
        {
            if (mario_pouch::pouchCheckItem(i) > 0)
                count++;
        }
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], count >= gState->apSettings->palaceStars ? 1 : 0);
        return 2;
    }

    // tik_05: lights the Thousand-Year Door's star pedestals for the seed's required stars
    int32_t ap_tik_doorStarsCheck(evtmgr::EvtEntry *, bool)
    {
        static char animNameBuffer[16];
        char *animName = animNameBuffer;
        for (uint8_t i = 0; i < (sizeof(gState->apSettings->requiredStars) / sizeof(uint8_t)); i++)
        {
            sprintf(animName, "anm_hosi_%" PRIu32, static_cast<uint32_t>(gState->apSettings->requiredStars[i]));
            mapdrv::mapPlayAnimationLv(animName, 2, 0);
        }
        return 2;
    }

    // USER_FUNC(ap_tik_pitCheckpointBuffer, out): the Pit checkpoint's number prompt, from the deepest
    // floor reached (rounded down to ten; also kept in GSW(1724))
    int32_t ap_tik_pitCheckpointBuffer(evtmgr::EvtEntry *evt, bool)
    {
        static char selectBuffer[32];
        char *selectPrompt = selectBuffer;
        int value = swdrv::swByteGet(33) - (swdrv::swByteGet(33) % 10);
        swdrv::swByteSet(1724, value);
        sprintf(selectPrompt, "<numselect 10 %d 10 10>\n100", value);
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], reinterpret_cast<uint32_t>(selectPrompt));
        return 2;
    }

    // USER_FUNC(ap_tik_getManiacItem, n, out): the Star Maniac's n-th item (1-based)
    int32_t ap_tik_getManiacItem(evtmgr::EvtEntry *evt, bool)
    {
        int itemNum = evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]);
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[1], static_cast<uint32_t>(gState->maniacItems[itemNum - 1]));
        return 2;
    }

    // USER_FUNC(ap_tik_getManiacPrice, n, out): the Star Maniac's n-th price in star pieces (1-based)
    int32_t ap_tik_getManiacPrice(evtmgr::EvtEntry *evt, bool)
    {
        int itemNum = evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]);
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[1], maniacPrices[itemNum - 1]);
        return 2;
    }

    // USER_FUNC(ap_tik_Ch5Threshold, out): the chapter-5 progress (GSW(1717)) the underground's init
    // scripts compare with: 99 (never) with the enemy randomizer, else 18 (what the subrel chose when
    // the area loaded)
    int32_t ap_tik_Ch5Threshold(evtmgr::EvtEntry *evt, bool)
    {
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], gState->apSettings->enemyRandomizer != 0 ? 99 : 18);
        return 2;
    }
}
