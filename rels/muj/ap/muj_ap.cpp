// muj (Keelhaul Key): the AP mod's code and data for this area (was the muj subrel's).
// C names (ap_muj_*) for the area's scripts: rels/muj/include/muj_ap.h.

#include "ttyd/common_types.h"
#include "ttyd/evtmgr_cmd.h"
#include "ttyd/mario_pouch.h"
#include "ttyd/swdrv.h"

#include <cstdint>
#include <cstring>

using namespace ttyd;
namespace ItemId = ttyd::common::ItemId;

extern "C"
{
    // The Whacka's eight item checks (koburon_dead_evt): Rom.py writes the seed's items here
    // (json/locations.json "Whacka Bump 1..8"). The subrel kept them in dead words of the hooked
    // koburon_dead script instead.
    int32_t ap_muj_whacka_items[8] = {ItemId::WHACKA_BUMP, ItemId::WHACKA_BUMP, ItemId::WHACKA_BUMP,
                                      ItemId::WHACKA_BUMP, ItemId::WHACKA_BUMP, ItemId::WHACKA_BUMP,
                                      ItemId::WHACKA_BUMP, ItemId::WHACKA_BUMP};

    // marco_talk_01: takes the Coconut out of the important items (vanilla removed it from the held items)
    int32_t ap_muj_coconut_remove(evtmgr::EvtEntry *, bool)
    {
        // Loop through all of the important items until either the coconut or an empty slot is found
        constexpr uint32_t loopCount = sizeof(mario_pouch::PouchData::key_items) / sizeof(int16_t);
        int16_t *keyItemsPtr = &mario_pouch::pouchGetPtr()->key_items[0];
        for (uint32_t i = 0; i < loopCount; i++)
        {
            const int32_t currentItem = keyItemsPtr[i];
            if (currentItem == ItemId::INVALID_NONE)
                break; // the coconut is not in the important items
            if (currentItem != ItemId::COCONUT)
                continue;
            // Found where the coconut is, so move the rest of the items up one slot
            const uint32_t remainingSize = (loopCount - i - 1) * sizeof(int16_t);
            memmove(&keyItemsPtr[i], &keyItemsPtr[i + 1], remainingSize);
            // Make sure the last slot is empty, in the event that the important items inventory was
            // full prior to removing the coconut
            keyItemsPtr[loopCount - 1] = ItemId::INVALID_NONE;
            break;
        }
        return 2;
    }

    // USER_FUNC(ap_muj_WhackaPrepare, out): counts the Whacka checks collected (GSWF 6082..6089) into
    // GSW(721) and returns the next one's item (a plain Whacka Bump once all eight are collected)
    int32_t ap_muj_WhackaPrepare(evtmgr::EvtEntry *evt, bool)
    {
        int32_t count = 0;
        for (int32_t flag = 6082; flag <= 6089; flag++)
        {
            if (swdrv::swGet(flag))
                count++;
        }
        swdrv::swByteSet(721, count);
        const int32_t item = count < 8 ? ap_muj_whacka_items[count] : ItemId::WHACKA_BUMP;
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], item);
        return 2;
    }
}
