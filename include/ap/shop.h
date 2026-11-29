// AP: the shops' AP side (src/ap/ap_shop.c, ported from TTYDAP rel/source/AP/main.cpp; ap/archive/PLAN-mod-port.md
// phase 7): which shelves are sold out by the purchase-limit setting, the AP items' descriptions and the
// remote shop rewards. The checks are GSWF(6200 + shop * 6 + shelf), shop the index in ap_shop_goods.

#pragma once

#include <dolphin/types.h>
#include "evt/evt_cmd.h"

struct ShopWork;

#define AP_SHOP_FLAG_BASE 6200 // GSWF(base + shop * 6 + shelf): that shelf's check was bought

/** The maps with a shop, in check order (also OWR.cpp's live shop-flag update). */
extern const char* const ap_shop_goods[];
extern const s32 ap_shop_goodsCount;

/** evt_shop_setup, per stocked shelf: marks the shelf sold out once its check is bought (by the purchase limit). */
void ap_shop_CheckFlag(struct ShopWork* wp, u32 item, u32 index);
/** help_disp: the description of the shelf's item; for an AP item the seed's text for that shelf ("ap_<map>_<n>"). */
const char* ap_shop_ItemDescription(struct ShopWork* wp, const char* desc);

/** USER_FUNC(ap_shop_SetFlags, shop work): after a purchase, sets the shelf's check flag and, by the purchase
 *  limit, sells the shelf out. */
USER_FUNC(ap_shop_SetFlags);
/** USER_FUNC(ap_shop_GiveItem, item, out): the purchase's evt_pouch_add_item; with remote shop rewards a shelf whose
 *  check isn't bought yet gives nothing (the client sends the check's item). */
USER_FUNC(ap_shop_GiveItem);
