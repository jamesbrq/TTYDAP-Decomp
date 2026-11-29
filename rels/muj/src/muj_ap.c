// muj (Keelhaul Key): the AP code and data of this area (was the muj subrel's; C since phase 7 of
// ap/archive/PLAN-mod-port.md). C names (ap_muj_*) for the area's scripts: rels/muj/include/muj_ap.h.

#include "muj_ap.h"
#include "driver/swdrv.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario_pouch.h"
#include <string.h>

// The Whacka's eight item checks (koburon_dead_evt): Rom.py writes the seed's items here (json/locations.json
// "Whacka Bump 1..8", found by this symbol: ap/item_anchors.json). The subrel kept them in dead words of the hooked
// koburon_dead script instead.
s32 ap_muj_whacka_items[8] = {ITEM_WHACKA_BUMP, ITEM_WHACKA_BUMP, ITEM_WHACKA_BUMP, ITEM_WHACKA_BUMP,
                              ITEM_WHACKA_BUMP, ITEM_WHACKA_BUMP, ITEM_WHACKA_BUMP, ITEM_WHACKA_BUMP};

// marco_talk_01: takes the Coconut out of the important items (vanilla removed it from the held items)
USER_FUNC(ap_muj_coconut_remove) {
    // Loop through all of the important items until either the coconut or an empty slot is found
    s16* keyItemsPtr = &pouchGetPtr()->keyItems[0];
    u32 i;

    (void)event;
    (void)isFirstCall;
    for (i = 0; i < MAX_KEY_ITEMS; i++) {
        s32 currentItem = keyItemsPtr[i];
        if (currentItem == ITEM_NULL) {
            break; // the coconut is not in the important items
        }
        if (currentItem != ITEM_COCONUT) {
            continue;
        }
        // Found where the coconut is, so move the rest of the items up one slot
        memmove(&keyItemsPtr[i], &keyItemsPtr[i + 1], (MAX_KEY_ITEMS - i - 1) * sizeof(s16));
        // Make sure the last slot is empty, in the event that the important items inventory was full prior to
        // removing the coconut
        keyItemsPtr[MAX_KEY_ITEMS - 1] = ITEM_NULL;
        break;
    }
    return EVT_RETURN_DONE;
}

// USER_FUNC(ap_muj_WhackaPrepare, out): counts the Whacka checks collected (GSWF 6082..6089) into GSW(721) and returns
// the next one's item (a plain Whacka Bump once all eight are collected)
USER_FUNC(ap_muj_WhackaPrepare) {
    s32 count = 0;
    s32 flag;
    s32 item;

    (void)isFirstCall;
    for (flag = 6082; flag <= 6089; flag++) {
        if (swGet(flag)) {
            count++;
        }
    }
    swByteSet(721, count);
    item = count < 8 ? ap_muj_whacka_items[count] : ITEM_WHACKA_BUMP;
    evtSetValue(event, event->args[0], item);
    return EVT_RETURN_DONE;
}
