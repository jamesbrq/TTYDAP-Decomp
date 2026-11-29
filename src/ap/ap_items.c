// AP: the item side of the mod (include/ap/items.h; ap/archive/PLAN-mod-port.md phase 8a). Ported from TTYDAP
// rel/source/OWR.cpp: RecieveItems, the ingredient toast and the received-item feed, DrainReceivedFlags
// (DeleteFieldItemForFlag, HandleMobjForFlag), swSetHook (applyShopFlagLive), the key-item helpers,
// checkCrystalStarGoal, checkRecipeGoal, pouchGetItemHook(Impl), pouchCheckItemHook, pouchRemoveItemHook and
// pouchRemoveDiscardedItem. The hooks are direct calls from mario_pouch.c, swdrv.c and itemdrv.c now.

#include "ap/items.h"
#include "ap/lowmem.h"
#include "ap/shop.h"
#include "ap/state.h"
#include "ap/tracker.h"
#include "ap/util.h"
#include "data/item_data.h"
#include "driver/animdrv.h"
#include "driver/dispdrv.h"
#include "driver/itemdrv.h"
#include "driver/mobjdrv.h"
#include "driver/msgdrv.h"
#include "driver/seqdrv.h"
#include "driver/swdrv.h"
#include "driver/windowdrv.h"
#include "evt/evt_shop.h"
#include "manager/fontmgr.h"
#include "mario/mario_party.h"
#include "mario/mario_pouch.h"
#include "mario/mariost.h"
#include "party_member.h"
#include "pmario_sound.h"
#include "seq/seq_mapchange.h"
#include "libc_decls.h"
#include <dolphin/gx.h>
#include <string.h>

// mario_pouch.c / swdrv.c: the game's functions
// mario_pouch.c: the game's
BOOL pouchGetItem_vanilla(ItemType type);
s32 pouchCheckItem_vanilla(u32 itemId);
BOOL pouchRemoveItem_vanilla(ItemType type);
// itemdrv.c / mobjdrv.c (AP_MOD): the field's works
ItemWork* ap_itemGetFieldWork(void);
MapObjectWork* ap_mobjGetFieldWork(void);

// The mod's item ids (TTYDAP ItemId names)
#define AP_ITEM_RETURN_PIPE ITEM_GOLDBOB_GUIDE_3_UNUSED // INVALID_ITEM_PAPER_0054, a key item
#define AP_ITEM_TEN_COINS ITEM_GOLDBOB_GUIDE_2_UNUSED   // INVALID_ITEM_PAPER_0053
#define AP_ITEM_SAVE_BLOCK ITEM_TRIPLE_DIP              // the Save Block key item (badge-range id)
#define AP_ITEM_BRIEFCASE ITEM_UNUSED_DEFEND_BADGE_P    // SQUARE_DIAMOND_BADGE_P: the relocated Briefcase
#define AP_ITEM_BOBBERY ITEM_FREE_SLOT_1_UNUSED         // INVALID_ITEM_006F
#define AP_ITEM_MS_MOWZ ITEM_FREE_SLOT_2_UNUSED         // INVALID_ITEM_0070
#define AP_ITEM_NOTHING ITEM_FREE_SLOT_3_UNUSED         // INVALID_ITEM_0071

#define RECIPE_FLAG_BASE 6400     // GSWF(6400 + k): recipe k's check sent (rel_patch_definitions.h ap_cooking)
#define RECIPE_COUNT 57
#define INGREDIENT_FLAG_BASE 6460 // GSWF(6460 + k): ingredient k unlocked
#define ITEM_DATA_COUNT BADGE_MAX // the mod's itemDataTable[0x153]

// The run-integrity dirty flag GSW(1696) (the mod's RTA code, OWR.cpp kRunDirtyFlagAddr) and its reasons
#define RUN_DIRTY_FLAG (gp->gSW[1696])
#define DIRTY_EXTERNAL_FLAGS 0x08 // flags written from outside the game
#define DIRTY_EXTERNAL_ITEMS 0x10 // items delivered from outside the game
// GSW(1792-1795): the number of received items given so far (the client reads it)
#define RECEIVED_INDEX (*(u32*)&gp->gSW[1792])

AP_STATIC_ASSERT(item_entry_size, sizeof(ItemEntry) == 0x98);
AP_STATIC_ASSERT(mobj_entry_size, sizeof(MapObjectEntry) == 0x23C);

s32 ap_cookGiveItem = -1;

static GXColor rgba(u32 color) {
    GXColor c;

    c.r = (u8)(color >> 24);
    c.g = (u8)(color >> 16);
    c.b = (u8)(color >> 8);
    c.a = (u8)color;
    return c;
}

/** Disables fog so the window and text draw in clean colours (the number prompt's pattern). */
static void fogOff(void) {
    GXColor fogColor;

    fogColor.r = 0x66;
    fogColor.g = 0x06;
    fogColor.b = 0x42;
    fogColor.a = 0x80;
    GXSetFog(GX_FOG_NONE, 0.0f, 0.0f, 0.0f, 0.0f, fogColor);
}

/** An item's name (msgSearch of its name tag), "???" for none. */
static const char* itemName(s32 item) {
    const char* name = "???";
    const char* nameKey;
    const char* searched;

    if (item >= 0 && item < ITEM_DATA_COUNT) {
        nameKey = itemDataTable[item].name;
        if (nameKey != NULL) {
            searched = msgSearch(nameKey);
            if (searched != NULL) {
                name = searched;
            }
        }
    }
    return name;
}

// --- the ingredient unlock toast: a window announcing a newly unlocked cooking ingredient (queued from
// pouchGetItem, shown one at a time) ---

#define TOAST_QUEUE_SIZE 16
#define TOAST_HOLD_FRAMES 210 // ~3.5 s
#define TOAST_ALPHA_STEP 15
#define TOAST_TEXT_SCALE 0.8f
#define TOAST_LINE_HEIGHT (32.0f * TOAST_TEXT_SCALE)
#define TOAST_TOP_Y 200.0f

static s16 toastQueue[TOAST_QUEUE_SIZE];
static s32 toastHead;
static s32 toastCount;
static char toastText[80];
static s32 toastState; // 0 idle, 1 fade in, 2 hold, 3 fade out
static s32 toastAlpha;
static s32 toastTimer;
static f32 toastTextWidth;

static void queueIngredientToast(s32 item) {
    if (toastCount >= TOAST_QUEUE_SIZE) {
        return; // dropped rather than overflowing; the unlock flag itself is set already
    }
    toastQueue[(toastHead + toastCount) % TOAST_QUEUE_SIZE] = (s16)item;
    toastCount++;
}

static void ingredientToastDisp(CameraId cameraId, void* user) {
    u8 alpha = (u8)toastAlpha;
    f32 width = toastTextWidth + 40.0f;
    f32 height = (2.0f * TOAST_LINE_HEIGHT) + 28.0f;
    f32 x = -(width / 2.0f);

    (void)cameraId;
    (void)user;
    fogOff();
    // a translucent black plate
    windowDispGX_Waku_col(x, TOAST_TOP_Y, width, height, 30.0f, 0, rgba(((u32)alpha * 3) / 5));
    ap_DrawString(toastText, x + 20.0f, TOAST_TOP_Y - 22.0f, 0xFFFFFF00 | alpha, TOAST_TEXT_SCALE);
}

void ap_items_UpdateIngredientToast(void) {
    s32 item;
    const char* name;
    const char* header;
    u16 headerWidth;
    u16 nameWidth;

    if (toastState == 0) {
        if (toastCount == 0) {
            return;
        }
        item = toastQueue[toastHead];
        toastHead = (toastHead + 1) % TOAST_QUEUE_SIZE;
        toastCount--;

        name = itemName(item);
        header = "New ingredient unlocked!";
        ap_util_snprintf(toastText, sizeof(toastText), "%s\n%s", header, name);
        headerWidth = FontGetMessageWidth(header);
        nameWidth = FontGetMessageWidth(name);
        toastTextWidth = (f32)(headerWidth > nameWidth ? headerWidth : nameWidth) * TOAST_TEXT_SCALE;

        toastState = 1;
        toastAlpha = 0;
        toastTimer = 0;
        psndSFXOn((const char*)0x20012);
    }

    switch (toastState) {
        case 1: // fade in
            toastAlpha += TOAST_ALPHA_STEP;
            if (toastAlpha >= 255) {
                toastAlpha = 255;
                toastState = 2;
            }
            break;
        case 2: // hold
            if (++toastTimer >= TOAST_HOLD_FRAMES) {
                toastState = 3;
            }
            break;
        case 3: // fade out
            toastAlpha -= TOAST_ALPHA_STEP;
            if (toastAlpha <= 0) {
                toastAlpha = 0;
                toastState = 0;
            }
            break;
    }

    if (toastState != 0 && ap_checkIfInGame()) {
        // below 150 so it sorts deterministically above the checklist (see the feed)
        dispEntry(CAMERA_DEBUG_3D, 140.0f, DISP_MODE_ALPHA_TEST, ingredientToastDisp, NULL);
    }
}

// --- the received-item feed: "Received <item> from <player>" rows, top left ---

#define RECV_FEED_SIZE 6 // visible rows
#define RECV_FEED_FADE_IN_FRAMES 12
#define RECV_FEED_HOLD_FRAMES 300 // ~5 s
#define RECV_FEED_FADE_OUT_FRAMES 30
#define RECV_FEED_LIFE_FRAMES (RECV_FEED_FADE_IN_FRAMES + RECV_FEED_HOLD_FRAMES + RECV_FEED_FADE_OUT_FRAMES)
#define RECV_FEED_X -260.0f
#define RECV_FEED_TOP_Y 96.0f // below the top-left HUD
#define RECV_FEED_TEXT_SCALE 0.65f
#define RECV_FEED_ROW_HEIGHT 26.0f
#define RECV_FEED_SENDER_LEN 16
#define RECV_FEED_PENDING_SIZE 32

// AP classification colours (RGB): filler, useful, progression, trap
static const u32 recvFeedColors[4] = {0x00EEEE00, 0x6D8BE800, 0xAF99EF00, 0xFA807200};

typedef struct RecvFeedEntry {
    s16 item;
    u8 cls;
    s32 age;
    char sender[RECV_FEED_SENDER_LEN + 1];
} RecvFeedEntry;

static RecvFeedEntry recvFeed[RECV_FEED_SIZE];
static s32 recvFeedCount;
static RecvFeedEntry recvPending[RECV_FEED_PENDING_SIZE];
static s32 recvPendingCount;

static BOOL recvFeedHasRoom(s32 announcements) {
    return recvPendingCount + announcements <= RECV_FEED_PENDING_SIZE;
}

static void queueReceivedItemPopup(s16 item, u8 cls, u8 senderSlot) {
    RecvFeedEntry* entry;
    const char* ringName;
    u32 n;
    char c;

    if (recvPendingCount >= RECV_FEED_PENDING_SIZE) {
        return; // unreachable: ReceiveItems reserves room for the whole batch
    }
    entry = &recvPending[recvPendingCount];
    entry->item = item;
    entry->cls = cls & 3;
    entry->age = 0;
    if (senderSlot == 15) {
        entry->sender[0] = '\0';
        recvPendingCount++;
        return;
    }
    // copy the sender's name now: the client reuses ring slots on later batches
    ringName = (const char*)(AP_SENDER_RING_ADDR + (senderSlot & 0xF) * RECV_FEED_SENDER_LEN);
    for (n = 0; n < RECV_FEED_SENDER_LEN; n++) {
        c = ringName[n];
        if (c == '\0') {
            break;
        }
        // sender names are plain text, never message commands: older clients can leave a cut '<...>' tag in the
        // ring, and FontGetMessageWidth then dereferences msgGetCommand's NULL
        entry->sender[n] = c == '<' ? '(' : c == '>' ? ')' : (c >= 0x20 && c < 0x7F) ? c : '?';
    }
    entry->sender[n] = '\0';
    recvPendingCount++;
}

static void receivedItemFeedDisp(CameraId cameraId, void* user) {
    s32 i;
    const RecvFeedEntry* entry;
    s32 alpha;
    const char* name;
    u32 nameRgb;
    f32 y;
    const char* prefixText;
    f32 prefixWidth;
    f32 nameWidth;
    char senderText[RECV_FEED_SENDER_LEN + 8];
    f32 senderWidth;
    u32 textAlpha;

    (void)cameraId;
    (void)user;
    fogOff();
    for (i = 0; i < recvFeedCount; i++) {
        entry = &recvFeed[i];
        alpha = 255;
        if (entry->age < RECV_FEED_FADE_IN_FRAMES) {
            alpha = (entry->age * 255) / RECV_FEED_FADE_IN_FRAMES;
        } else if (entry->age > RECV_FEED_FADE_IN_FRAMES + RECV_FEED_HOLD_FRAMES) {
            alpha = ((RECV_FEED_LIFE_FRAMES - entry->age) * 255) / RECV_FEED_FADE_OUT_FRAMES;
        }
        if (alpha < 0) {
            alpha = 0;
        } else if (alpha > 255) {
            alpha = 255;
        }
        nameRgb = recvFeedColors[entry->cls];
        name = itemName(entry->item);
        y = RECV_FEED_TOP_Y - (f32)i * RECV_FEED_ROW_HEIGHT;

        // "Received <item> from <player>", the item in its classification's colour
        prefixText = "Received ";
        prefixWidth = (f32)FontGetMessageWidth(prefixText) * RECV_FEED_TEXT_SCALE;
        nameWidth = (f32)FontGetMessageWidth(name) * RECV_FEED_TEXT_SCALE;
        senderWidth = 0.0f;
        if (entry->sender[0] != '\0') {
            ap_util_snprintf(senderText, sizeof(senderText), " from %s", entry->sender);
            senderWidth = (f32)FontGetMessageWidth(senderText) * RECV_FEED_TEXT_SCALE;
        }
        // a translucent black plate
        windowDispGX_Waku_col(RECV_FEED_X - 8.0f, y + 4.0f, prefixWidth + nameWidth + senderWidth + 16.0f,
                              RECV_FEED_ROW_HEIGHT, 8.0f, 0, rgba(((u32)alpha * 2) / 5));
        textAlpha = (u32)alpha;
        ap_DrawString(prefixText, RECV_FEED_X, y, 0xC8C8C800 | textAlpha, RECV_FEED_TEXT_SCALE);
        ap_DrawString(name, RECV_FEED_X + prefixWidth, y, nameRgb | textAlpha, RECV_FEED_TEXT_SCALE);
        if (senderWidth != 0.0f) {
            ap_DrawString(senderText, RECV_FEED_X + prefixWidth + nameWidth, y, 0xC8C8C800 | textAlpha,
                          RECV_FEED_TEXT_SCALE);
        }
    }
}

void ap_items_UpdateReceivedItemFeed(void) {
    s32 ageStep;
    s32 i;

    if (recvFeedCount == 0 && recvPendingCount == 0) {
        return;
    }
    ageStep = recvPendingCount > 0 ? 4 : 1;
    for (i = 0; i < recvFeedCount; i++) {
        recvFeed[i].age += ageStep;
    }
    // entries are pushed in order, so the front is always the oldest
    while (recvFeedCount > 0 && recvFeed[0].age >= RECV_FEED_LIFE_FRAMES) {
        for (i = 1; i < recvFeedCount; i++) {
            recvFeed[i - 1] = recvFeed[i];
        }
        recvFeedCount--;
    }
    // queued announcements into the freed rows
    while (recvFeedCount < RECV_FEED_SIZE && recvPendingCount > 0) {
        recvFeed[recvFeedCount++] = recvPending[0];
        for (i = 1; i < recvPendingCount; i++) {
            recvPending[i - 1] = recvPending[i];
        }
        recvPendingCount--;
    }
    if (recvFeedCount != 0 && ap_checkIfInGame()) {
        // The checklist screen and hint draw at order 150 on this camera too, and dispSort is a quicksort, so
        // equal orders swapped the draw order frame to frame (the blinking). On this layer a lower order draws
        // later, on top.
        dispEntry(CAMERA_DEBUG_3D, 140.0f, DISP_MODE_ALPHA_TEST, receivedItemFeedDisp, NULL);
    }
}

// --- items and flags from the client ---

void ap_items_ReceiveItems(void) {
    u32* lengthPtr = (u32*)AP_RECEIVED_LENGTH_ADDR;
    u16* items = (u16*)AP_RECEIVED_ITEMS_ADDR;
    u32 length;
    u32 announced;
    u32 i;
    u16 packed;
    s16 item;

    if (!ap_checkIfInGame()) {
        return;
    }
    length = *lengthPtr;
    if (length == 0) {
        return;
    }
    if (length > 255) { // a clobbered length
        *lengthPtr = 0;
        return;
    }
    announced = 0;
    for (i = 0; i < length; i++) {
        if (items[i] & 0x2000) {
            announced++;
        }
    }
    if (!recvFeedHasRoom((s32)announced)) {
        return; // next frame, once the feed has drained a little
    }
    for (i = 0; i < length; i++) {
        packed = items[i];
        item = (s16)(packed & 0x1FF);
        if (!pouchGetItem(item)) {
            pouchAddKeepItem(item); // no room: to storage
        }
        if (packed & 0x2000) {
            queueReceivedItemPopup(item, (u8)((packed >> 14) & 3), (u8)((packed >> 9) & 0xF));
        }
        // (the crystal-star goal is pouchGetItem's: it sees stars from any source)
        items[i] = 0;
    }
    RECEIVED_INDEX += length;
    *lengthPtr = 0; // released last: the client waits for it
    RUN_DIRTY_FLAG |= DIRTY_EXTERNAL_ITEMS; // came from outside the game
}

/** A received flag's item on the field: deleted (unless Mario is picking it up). */
static void deleteFieldItemForFlag(s32 flag) {
    ItemWork* work;
    ItemEntry* entry;
    s32 i;

    if (flag <= 0) {
        return;
    }
    work = ap_itemGetFieldWork();
    entry = work->entries;
    if (entry == NULL) {
        return;
    }
    for (i = 0; i < work->count; i++, entry++) {
        if ((entry->flags & ITEM_FLAG_ACTIVE) == 0) {
            continue;
        }
        if (entry->collectFlag != flag) {
            continue;
        }
        if (entry->mode == ITEM_MODE_GET) {
            return; // the local player is picking it up: leave it
        }
        itemDelete(entry->name);
        return;
    }
}

/** A received flag's map object: a Shine Sprite box deleted, a block or chest shown as used. */
static void handleMobjForFlag(s32 flag) {
    MapObjectWork* work;
    MapObjectEntry* entry;
    s32 encoded;
    s32 i;
    const char* model;
    BOOL isBlock;
    s32 blockState;
    s32 poseId;
    AnimTableEntry* anim;
    char* cur;
    s32 len;
    char emptyAnim[16];

    if (flag <= 0) {
        return;
    }
    work = ap_mobjGetFieldWork();
    entry = work->entries;
    if (entry == NULL) {
        return;
    }
    encoded = -130000000 + flag; // GSWF(flag) as an evt word
    for (i = 0; i < work->count; i++, entry++) {
        if (((u32)entry->flags & MOBJ_FLAG_ACTIVE) == 0) {
            continue;
        }
        if (entry->flagVar != encoded) {
            continue;
        }
        model = entry->animName;
        if (strncmp(model, "MOBJ_Kururin", 12) == 0) {
            return;
        }
        // a Shine Sprite box: deleted by name
        if (strcmp(model, "MOBJ_PowerUpBlock") == 0) {
            mobjDelete(entry->name);
            return;
        }
        isBlock = strstr(model, "Block") != NULL;
        blockState = isBlock ? 0x5A : 0x63;
        if (entry->state != blockState) {
            entry->state = blockState;
        }
        if (isBlock) {
            poseId = entry->poseId;
            anim = animPoseGetCurrentAnim(poseId);
            cur = anim != NULL ? anim->name : NULL;
            if (cur != NULL) {
                len = strlen(cur);
                if (len >= 2 && cur[len - 2] == '_' && cur[len - 1] == '1') {
                    strcpy(emptyAnim, cur);
                    emptyAnim[len - 1] = '2';
                    animPoseSetAnim(poseId, emptyAnim, 1);
                }
            }
        }
        return;
    }
}

void ap_items_DrainReceivedFlags(void) {
    volatile u16* head = (volatile u16*)(AP_RECV_RING_ADDR + 0x0);
    volatile u16* tail = (volatile u16*)(AP_RECV_RING_ADDR + 0x2);
    volatile u16* ring = (volatile u16*)(AP_RECV_RING_ADDR + 0x4);
    const s32 capacity = 64;
    u16 h = *head;
    u16 flag;

    while (*tail != h) {
        flag = ring[*tail % capacity];
        *tail = (u16)(*tail + 1);
        if (flag == 0) {
            continue; // not a location flag
        }
        swSet(flag);
        deleteFieldItemForFlag(flag);
        handleMobjForFlag(flag);
        RUN_DIRTY_FLAG |= DIRTY_EXTERNAL_FLAGS; // came from outside the game
    }
}

// --- swSet: a shop item bought remotely ---

/** GSWF(6200 + shop * 6 + shelf) set: the open shop's shelf is sold, by the seed's shop purchase limit. */
static void applyShopFlagLive(s32 flag) {
    ShopWork* shop = evtShopGetWork();
    s32 gswfBase;
    s32 i;
    s32 index;
    u32 itemId;

    if (shop == NULL) {
        return;
    }
    gswfBase = 6200;
    for (i = 0; i < ap_shop_goodsCount; i++) {
        if (strncmp(_next_map, ap_shop_goods[i], 6) != 0) {
            if (i == ap_shop_goodsCount - 1) {
                return;
            }
            gswfBase += 6;
            continue;
        }
        break;
    }
    index = flag - gswfBase;
    if (index < 0 || index >= 6) {
        return;
    }
    itemId = (u32)shop->items[index].id;
    switch (ap_state()->apSettings->shopPurchaseLimit) {
        case 0: // infinite
            if (itemId > 125) {
                return;
            }
            break;
        case 1: // consumables only
            if (itemId > 125 && itemId < 236) {
                return;
            }
            break;
        case 2: // badges only
            if (itemId > 239) {
                return;
            }
            break;
        case 3: // limited
            break;
        default:
            break;
    }
    shop->itemFlags[index] |= 1;
}

void ap_items_SwSet(s32 index) {
    if (index >= 6200 && index <= 6300) {
        applyShopFlagLive(index);
    }
}

// --- the pouch ---

BOOL ap_items_ContainsKeyItem(s16 itemId) {
    const s16* keyItems = pouchGetPtr()->keyItems;
    u32 i;

    // a full scan: correct even with a hole in the list
    for (i = 0; i < MAX_KEY_ITEMS; i++) {
        if (keyItems[i] == itemId) {
            return TRUE;
        }
    }
    return FALSE;
}

/** Puts itemId first in the key items (as vanilla pouchGetItem inserts them); 0 if they are full. */
static s32 addItemToKeyItems(s16 itemId) {
    s16* keyItems = pouchGetPtr()->keyItems;

    if (keyItems[MAX_KEY_ITEMS - 1] != ITEM_NULL) {
        return 0;
    }
    memmove(&keyItems[1], &keyItems[0], (MAX_KEY_ITEMS - 1) * sizeof(s16));
    keyItems[0] = itemId;
    return 1;
}

static BOOL removeItemFromKeyItems(s16 itemId) {
    s16* keyItems = pouchGetPtr()->keyItems;
    u32 i;

    for (i = 0; i < MAX_KEY_ITEMS; i++) {
        if (keyItems[i] != itemId) {
            continue;
        }
        // move the rest up one slot and clear the last (the list may have been full)
        memmove(&keyItems[i], &keyItems[i + 1], (MAX_KEY_ITEMS - i - 1) * sizeof(s16));
        keyItems[MAX_KEY_ITEMS - 1] = ITEM_NULL;
        return TRUE;
    }
    return FALSE;
}

/** Keeps the Save Block and the Return Pipe on top of the key items (re-added if they are there). */
static void pouchReAddReturnPipe(void) {
    if (removeItemFromKeyItems(AP_ITEM_SAVE_BLOCK)) {
        addItemToKeyItems(AP_ITEM_SAVE_BLOCK);
    }
    // only if it was there: it isn't when a new file starts
    if (pouchRemoveItem(AP_ITEM_RETURN_PIPE)) {
        pouchGetItem(AP_ITEM_RETURN_PIPE);
    }
}

static void checkCrystalStarGoal(void) {
    APSettings* settings = ap_state()->apSettings;
    u8 count;
    s32 i;

    if (settings->goal != 2 || swGet(6120) != 0) {
        return;
    }
    count = 0;
    for (i = ITEM_DIAMOND_STAR; i <= ITEM_CRYSTAL_STAR; i++) {
        if (pouchCheckItem(i) > 0) {
            count++;
        }
    }
    if (count < settings->goalStars) {
        return;
    }
    // pouchGetItem runs inside the pickup event, before its animation and the chest's cleanup end: only request
    // the goal here; the mod's update waits for the item event to release Mario before changing rooms
    swSet(6121);
}

void ap_items_CheckRecipeGoal(void) {
    APSettings* settings = ap_state()->apSettings;
    u8 count;
    s32 i;

    if (settings->goal != 4 || swGet(6120) != 0) {
        return;
    }
    count = 0;
    for (i = 0; i < RECIPE_COUNT; i++) {
        if (swGet(RECIPE_FLAG_BASE + i)) {
            count++;
        }
    }
    if (count < settings->goalRecipes) {
        return;
    }
    if (ap_checkIfInGameNotBattle()) {
        swSet(6120);
        seqSetSeq(SEQ_MAP_CHANGE, "end_00", NULL);
    } else {
        swSet(6121);
    }
}

/** A trouble's item: its first copy goes to the key items while the trouble is open (open: the GSW below). */
static BOOL giveTroubleItem(s16 item, BOOL troubleDone) {
    if (troubleDone) {
        return pouchGetItem_vanilla(item);
    }
    if (!ap_items_ContainsKeyItem(item)) {
        if (addItemToKeyItems(item)) {
            pouchReAddReturnPipe();
            return 1; // given (evt_pouch_add_item, the shops' buy script, takes anything but 1 as a full bag)
        }
        return 0; // the key items are full: not given
    }
    return pouchGetItem_vanilla(item);
}

static BOOL pouchGetItemImpl(s32 item) {
    APSettings* settings = ap_state()->apSettings;
    s32 ingredient = ap_tracker_IngredientIndex(item);
    BOOL ret;

    if (settings->cooksanity && ingredient >= 0 && item != ap_cookGiveItem &&
        !swGet(INGREDIENT_FLAG_BASE + ingredient)) {
        swSet(INGREDIENT_FLAG_BASE + ingredient);
        queueIngredientToast(item);
    }

    switch (item) {
        case ITEM_SUPER_LUIGI1:
            partyJoin(PARTY_GOOMBELLA);
            return 1;
        case ITEM_SUPER_LUIGI2:
            partyJoin(PARTY_KOOPS);
            return 1;
        case ITEM_SUPER_LUIGI3:
            partyJoin(PARTY_FLURRIE);
            return 1;
        case ITEM_SUPER_LUIGI4:
            partyJoin(PARTY_YOSHI);
            return 1;
        case ITEM_SUPER_LUIGI5:
            partyJoin(PARTY_VIVIAN);
            return 1;
        case AP_ITEM_BOBBERY:
            partyJoin(PARTY_BOBBERY);
            return 1;
        case AP_ITEM_MS_MOWZ:
            partyJoin(PARTY_MS_MOWZ);
            return 1;
        case AP_ITEM_NOTHING:
            return 1;
        case AP_ITEM_RETURN_PIPE:
            return pouchGetItem_vanilla(item); // without pouchReAddReturnPipe
        case AP_ITEM_TEN_COINS:
            pouchAddCoin(10);
            return 1;
        case ITEM_BOOTS: // progressive
            switch (pouchGetJumpLv()) {
                case 0:
                    ret = pouchGetItem_vanilla(ITEM_BOOTS);
                    break;
                case 1:
                    ret = pouchGetItem_vanilla(ITEM_SUPER_BOOTS);
                    break;
                default:
                    ret = pouchGetItem_vanilla(ITEM_ULTRA_BOOTS);
                    break;
            }
            if (ret) {
                pouchReAddReturnPipe(); // keeps the Return Pipe on top
            }
            return ret;
        case ITEM_HAMMER: // progressive
            switch (pouchGetHammerLv()) {
                case 0:
                    ret = pouchGetItem_vanilla(ITEM_HAMMER);
                    break;
                case 1:
                    ret = pouchGetItem_vanilla(ITEM_SUPER_HAMMER);
                    break;
                default:
                    ret = pouchGetItem_vanilla(ITEM_ULTRA_HAMMER);
                    break;
            }
            if (ret) {
                pouchReAddReturnPipe();
            }
            return ret;
        case AP_ITEM_BRIEFCASE:  // badge-range ids held as key items
        case AP_ITEM_SAVE_BLOCK:
            if (ap_items_ContainsKeyItem(item)) {
                return 1;
            }
            if (!addItemToKeyItems(item)) {
                return 0; // the key items are full
            }
            pouchReAddReturnPipe();
            return 1; // given (evt_pouch_add_item, the shops' buy script, takes anything but 1 as a full bag)
        case ITEM_COCONUT:
            return giveTroubleItem(item, swByteGet(1719) >= 4);
        case ITEM_LIFE_SHROOM:
            return giveTroubleItem(item, swByteGet(1740) >= 2);
        case ITEM_KEEL_MANGO:
            return giveTroubleItem(item, swByteGet(1752) >= 2 && swByteGet(1759) >= 2);
        case ITEM_MYSTIC_EGG:
            return giveTroubleItem(item, swByteGet(1752) >= 2);
        case ITEM_GOLDEN_LEAF:
            return giveTroubleItem(item, swByteGet(1752) >= 2);
        case ITEM_HONEY_CANDY:
            return giveTroubleItem(item, swByteGet(1756) >= 2);
        case ITEM_FRIGHT_MASK:
            return giveTroubleItem(item, swByteGet(1759) >= 2);
        case ITEM_UP_ARROW:
            // with cutscene skip it goes to Merlon right away
            if (settings->cutsceneSkip) {
                swSet(1186);
                return 1;
            }
            return pouchGetItem_vanilla(item);
        default:
            if (ITEM_DIAMOND_STAR <= item && item <= ITEM_CRYSTAL_STAR) {
                pouchGetStarStone(item - 113);
            }
            ret = pouchGetItem_vanilla(item);
            // an important item: the Return Pipe back on top
            if (ret && item <= ITEM_CRYSTAL_STAR) {
                pouchReAddReturnPipe();
            }
            // a crystal star can come from any source (an AP item, a chest, a shop, a tattle reward through
            // _get_present_item): the goal is checked here
            if (ITEM_DIAMOND_STAR <= item && item <= ITEM_CRYSTAL_STAR) {
                checkCrystalStarGoal();
            }
            return ret;
    }
}

BOOL ap_items_PouchGetItem(ItemType type) {
    BOOL ret;

    if (ap_state() == NULL) {
        return pouchGetItem_vanilla(type); // before boot's ap_state_Init (the mod's hook was not set yet)
    }
    ret = pouchGetItemImpl(type);
    if (ret != 0) {
        ap_tracker_RecordItemObtained(type);
    }
    return ret;
}

/** The trouble items (and the Briefcase) pouchGetItem keeps a key-item copy of. */
static BOOL isKeyCopyItem(s32 item) {
    switch (item) {
        case ITEM_COCONUT:
        case ITEM_LIFE_SHROOM:
        case ITEM_KEEL_MANGO:
        case ITEM_MYSTIC_EGG:
        case ITEM_GOLDEN_LEAF:
        case ITEM_HONEY_CANDY:
        case ITEM_FRIGHT_MASK:
        case AP_ITEM_BRIEFCASE:
            return TRUE;
    }
    return FALSE;
}

s32 ap_items_PouchCheckItem(u32 itemId) {
    s32 count;

    if (isKeyCopyItem((s32)itemId)) {
        // pouchGetItem parks the first copy of these in the key items while their trouble is open, but
        // pouchCheckItem is range-based and never scans the key items for consumable ids, so possession checks
        // (the troubles' talk scripts, item-select windows) missed it. Counted on the field only: battle keeps
        // the vanilla count so in-battle effects (Life Shroom's auto-revive) can't use up the trouble's item.
        count = pouchCheckItem_vanilla(itemId);
        if (ap_checkIfInGameNotBattle() && ap_items_ContainsKeyItem((s16)itemId)) {
            return count + 1;
        }
        return count;
    }
    return pouchCheckItem_vanilla(itemId);
}

BOOL ap_items_PouchRemoveDiscardedItem(ItemType type) {
    // the full-pouch selection lists only the normal inventory (and the incoming pickup): never the trouble's
    // key-item copy, even if the selected incoming item isn't in the pouch
    return pouchRemoveItem_vanilla(type);
}

BOOL ap_items_PouchRemoveItem(ItemType type) {
    if (isKeyCopyItem(type)) {
        // these sit in the key items (pouchGetItem's copy): removed from there first
        if (removeItemFromKeyItems((s16)type)) {
            return 1;
        }
    }
    return pouchRemoveItem_vanilla(type);
}
