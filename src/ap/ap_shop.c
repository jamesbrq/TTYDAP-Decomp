// AP: the shops' AP side (include/ap/shop.h; ap/archive/PLAN-mod-port.md phase 7). Ported from TTYDAP
// rel/source/AP/main.cpp (giveShopItem, setShopFlags, checkShopFlag, shopItemDescription, goods).

#include "ap/shop.h"
#include "ap/state.h"
#include "driver/swdrv.h"
#include "evt/evt_pouch.h"
#include "evt/evt_shop.h"
#include "manager/evtmgr_cmd.h"
#include "seq/seq_mapchange.h"
#include "libc_decls.h"
#include <string.h>

const char* const ap_shop_goods[] = {
    "gor_01", "gor_03", "tik_00", "nok_00", "mri_07", "tou_01", "usu_01", "muj_01", "rsh_03", "bom_02",
};
const s32 ap_shop_goodsCount = sizeof(ap_shop_goods) / sizeof(ap_shop_goods[0]);

static char result[100];

/** The purchase limit keeps the shelf in stock for this item (shopPurchaseLimit: 0 infinite, 1 consumables only,
 *  2 badges only, 3 limited). */
static BOOL keepsStock(u32 item) {
    switch (ap_settings()->shopPurchaseLimit) {
        case 0: // Infinite
            if (item > 125) {
                return TRUE;
            }
            break;
        case 1: // Consumables Only
            if (item > 125 && item < 236) {
                return TRUE;
            }
            break;
        case 2: // Badges Only
            if (item > 239) {
                return TRUE;
            }
            break;
        case 3: // Limited
            break;
        default:
            break;
    }
    return FALSE;
}

/** The current map's first check flag, or -1 when the map has no shop in the table. */
static s32 shopFlagBase(void) {
    s32 gswfBase = AP_SHOP_FLAG_BASE;
    s32 i;

    for (i = 0; i < ap_shop_goodsCount; i++) {
        if (strncmp(_next_map, ap_shop_goods[i], 6) != 0) {
            if (i == ap_shop_goodsCount - 1) {
                return -1;
            }
            gswfBase += 6;
            continue;
        }
        break;
    }
    return gswfBase;
}

// Only the purchased-item call uses this wrapper; shop-point rewards still use vanilla evt_pouch_add_item. Keep the
// real stock ID for repeat purchases.
USER_FUNC(ap_shop_GiveItem) {
    if (ap_settings()->remoteShopRewards) {
        ShopWork* shopWork = evtShopGetWork();
        if (shopWork != NULL) {
            u32 selectedIndex = (u32)shopWork->cur;
            ShopItem* items = shopWork->items;
            s32 itemId = evtGetValue(event, event->args[0]);
            if (selectedIndex < 6 && items != NULL && (u32)items[selectedIndex].id == (u32)itemId) {
                s32 shop;
                for (shop = 0; shop < ap_shop_goodsCount; ++shop) {
                    if (strncmp(_next_map, ap_shop_goods[shop], 6) != 0) {
                        continue;
                    }
                    if (!swGet(AP_SHOP_FLAG_BASE + shop * 6 + selectedIndex)) {
                        // Complete the purchase normally. ap_shop_SetFlags reports the check afterward; the
                        // receive queue grants the item.
                        evtSetValue(event, event->args[1], 0);
                        return EVT_RETURN_DONE;
                    }
                    break;
                }
            }
        }
    }
    return evt_pouch_add_item(event, isFirstCall);
}

USER_FUNC(ap_shop_SetFlags) {
    s32 gswfBase = shopFlagBase();
    ShopWork* shopWork;
    u32 selectedIndex;

    (void)isFirstCall;
    if (gswfBase < 0) {
        return EVT_RETURN_DONE;
    }
    shopWork = (ShopWork*)evtGetValue(event, event->args[0]);
    selectedIndex = (u32)shopWork->cur;

    swSet(gswfBase + selectedIndex);
    if (keepsStock((u32)shopWork->items[selectedIndex].id)) {
        return EVT_RETURN_DONE;
    }
    shopWork->itemFlags[selectedIndex] |= SHOP_ITEM_FLAG_SOLD_OUT;
    return EVT_RETURN_DONE;
}

void ap_shop_CheckFlag(ShopWork* wp, u32 item, u32 index) {
    s32 gswfBase;

    if (keepsStock(item)) {
        return;
    }
    gswfBase = shopFlagBase();
    if (gswfBase < 0) {
        return;
    }
    if (swGet(gswfBase + index)) {
        wp->itemFlags[index] |= SHOP_ITEM_FLAG_SOLD_OUT;
    }
}

const char* ap_shop_ItemDescription(ShopWork* wp, const char* desc) {
    u32 selectedIndex = (u32)wp->cur;
    s32 i;

    if (wp->items[selectedIndex].id != 0x71) { // AP Item
        return desc;
    }
    for (i = 0; i < ap_shop_goodsCount; i++) {
        if (strncmp(_next_map, ap_shop_goods[i], 6) != 0) {
            continue;
        }
        sprintf(result, "ap_%s_%d", ap_shop_goods[i], selectedIndex); // the mod's snprintf: at most 15 chars
        return result;
    }
    return desc;
}
