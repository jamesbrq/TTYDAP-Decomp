// AP: the item side of the mod (src/ap/ap_items.c; ap/archive/PLAN-mod-port.md phase 8a): items and flags received from
// the client, the item feed and the ingredient toast, the pouch's AP items, the goals. Ported from TTYDAP
// rel/source/OWR.cpp.

#pragma once

#include <dolphin/types.h>
#include "mario/mario_pouch.h"

/** The item a cook is handing out, or -1 (mod::ap_cooking::gCookGiveItem): rels/gor gor_ap_01.c sets it, and the
 *  pouch skips its ingredient unlock. */
extern s32 ap_cookGiveItem;

// Every frame (the mod's OWR::Update)
/** The client's received items (AP_RECEIVED_ITEMS_ADDR) into the pouch, announced in the feed. */
void ap_items_ReceiveItems(void);
/** The client's flag ring (AP_RECV_RING_ADDR): each flag set, its field item or block cleared. */
void ap_items_DrainReceivedFlags(void);
/** The ingredient-unlock toast and the received-item feed. */
void ap_items_UpdateIngredientToast(void);
void ap_items_UpdateReceivedItemFeed(void);

/** Mario's key items hold item (a full scan). */
BOOL ap_items_ContainsKeyItem(s16 item);
/** The recipes goal: with enough recipes cooked, the credits (now, or once Mario is free). */
void ap_items_CheckRecipeGoal(void);

// The game's code calls these (mario_pouch.c, swdrv.c, itemdrv.c)
/** pouchGetItem: the AP items (partners, progressive boots and hammers, key-item copies of the trouble items...). */
BOOL ap_items_PouchGetItem(ItemType type);
/** pouchCheckItem: on the field, a trouble item's key-item copy counts. */
s32 ap_items_PouchCheckItem(u32 itemId);
/** pouchRemoveItem: a trouble item's key-item copy goes first. */
BOOL ap_items_PouchRemoveItem(ItemType type);
/** itemseq_GetItem's full-pouch discard: the game's pouchRemoveItem (never the key-item copy). */
BOOL ap_items_PouchRemoveDiscardedItem(ItemType type);
/** swSet, after the flag is set: a shop's bought-item flag also marks the open shop's item sold. */
void ap_items_SwSet(s32 index);
