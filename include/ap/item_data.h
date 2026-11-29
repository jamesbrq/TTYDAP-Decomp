// AP: the item table at boot (src/ap/ap_item_data.c; ap/archive/PLAN-mod-port.md phase 8c, from TTYDAP init/OWR.cpp
// ApplyItemDataTablePatches): the partners', AP item's and the mod's key items' names, help texts and icons, the key
// renames, the price rescale and the seed's badge BP / badge FP / partner FP shuffles.

#pragma once

/** At boot (ap_main_Init, after the state): fills the item table and the badges' vanilla FP costs. */
void ap_item_data_Apply(void);
