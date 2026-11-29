// gor (Rogueport): the AP code only gor.rel links (ap/rel_splits.json "kept"): gor_01's cooking (cooksanity) and the
// iri16 badge gate. gor2.rel (gor_02, gor_03) doesn't have gor_01's cooking natives these fall back to. Was the gor
// subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md.

#include "gor_ap.h"
#include "ap/items.h"
#include "ap/state.h"
#include "driver/swdrv.h"
#include "evt/evt_msg.h"
#include "evt/evt_pouch.h"
#include "evt/evt_snd.h"
#include "evt/evt_window.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario_pouch.h"

// gor_01.c's vanilla cooking natives the dispatchers fall back to (AP: global)
USER_FUNC(cook_chk);
USER_FUNC(cook_chk2);
USER_FUNC(make_item_tbl);
USER_FUNC(cooking_flag);

// AP cooking (Zess T. recipe checks + ingredient unlocks; TTYDAP rel_patch_definitions.h mod::ap_cooking). The
// apworld mirrors these values (Data.py flag mappings, Rom.py table writes, the client's unlock backfill).
#define RECIPE_DISH_FIRST 179  // the 57 journal recipes are item ids 179 (Shroom Fry) .. 235 (Fresh Juice)
#define RECIPE_DISH_LAST 235
#define RECIPE_FLAG_BASE 6400  // GSWF(6400 + k): recipe k's check sent
#define RECIPE_ITEM_TABLE_ADDR 0x80003500 // Rom.py: recipe k's AP item as a u16 rom id at +2k
#define INGREDIENT_FLAG_BASE 6460 // GSWF(6460 + k): ingredient k unlocked (the first time it is obtained)

// The ingredients, in unlock-flag order (mod::ap_cooking::kIngredientIds)
static const s16 ingredientIds[] = {
    // 27 base ingredient items, ascending by id
    ITEM_SHOOTING_STAR, ITEM_ICE_STORM, ITEM_FIRE_FLOWER, ITEM_VOLT_SHROOM, ITEM_RUIN_POWDER, ITEM_COURAGE_SHELL,
    ITEM_MUSHROOM, ITEM_SUPER_SHROOM, ITEM_ULTRA_SHROOM, ITEM_LIFE_SHROOM, ITEM_TASTY_TONIC, ITEM_HONEY_SYRUP,
    ITEM_MAPLE_SYRUP, ITEM_JAMMIN_JELLY, ITEM_SLOW_SHROOM, ITEM_POINT_SWAP, ITEM_WHACKA_BUMP, ITEM_COCONUT,
    ITEM_DRIED_BOUQUET, ITEM_MYSTIC_EGG, ITEM_GOLDEN_LEAF, ITEM_KEEL_MANGO, ITEM_FRESH_PASTA, ITEM_CAKE_MIX,
    ITEM_HOT_SAUCE, ITEM_TURTLEY_LEAF, ITEM_PEACHY_PEACH,
    // 10 dish-type ingredients, ascending by id (obtainable via repeat cooks after their recipe check, or as pool
    // items)
    ITEM_SHROOM_FRY, ITEM_SPICY_SOUP, ITEM_ZESS_DINNER, ITEM_SNOW_BUNNY, ITEM_COCONUT_BOMB, ITEM_EGG_BOMB,
    ITEM_POISON_SHROOM, ITEM_MANGO_DELIGHT, ITEM_COUPLES_CAKE, ITEM_INKY_SAUCE,
};
#define INGREDIENT_COUNT ((s32)(sizeof(ingredientIds) / sizeof(ingredientIds[0])))
AP_STATIC_ASSERT(gor_ingredient_count, sizeof(ingredientIds) / sizeof(ingredientIds[0]) == 37);

s32 ap_gor_apCookIngredientTbl[37 + 1];

// Recipe index carried from apCookChk/apCookChk2 to apCookingFlag so the check flag is only set once the result item
// has actually been received.
static s32 sPendingRecipe = -1;

// Cooking mode, chosen by the player per cook via ap_cook_mode_evt:
// 0 = unlocked ingredient stock: nothing is consumed, each recipe yields its AP item exactly once; repeats and
//     reversion recipes always produce a Mistake.
// 1 = real inventory: pure vanilla cooking (real ingredients consumed, vanilla outputs, no checks) - the only source
//     of farmable dishes/reversions, so the vanilla ingredient economy bounds any farming.
static s32 sCookMode = 0;

// Set when the unlock-mode menu came out empty ONLY because every regular item slot is taken; apCookEmptyMsg turns it
// into a dedicated message instead of letting the vanilla "no ingredients" line mislead the player.
static BOOL sPouchFull = FALSE;

static BOOL Cooksanity(void) {
    return ap_settings()->cooksanity != 0;
}

// Decide what the cook actually hands out. outVar is the evt arg holding the result. Everything cooked is recorded
// in the mod's gCookGiveItem so its pouch hook never treats cooked results as ingredient-unlocking pickups; the ONLY
// exception is a recipe's first unlock-mode cook, whose AP item is a real acquisition and must unlock normally even
// offline.
static void applyRecipeReplacement(EventEntry* event, EvtWord outVar) {
    s32 out;
    s32 recipe;
    u16 romId;

    sPendingRecipe = -1;
    ap_cookGiveItem = -1;

    out = evtGetValue(event, outVar);
    if (out == 0) {
        out = ITEM_MISTAKE; // cooking_evt itself turns 0 into Mistake after this
    }

    if (sCookMode == 1) {
        // Inventory mode: vanilla cooking, but cooked results still never unlock.
        ap_cookGiveItem = out;
        return;
    }

    // Unlocked-ingredient mode: reversion recipes (non-dish outputs) belong to inventory mode only, and every recipe
    // pays out its AP item exactly once.
    if (out < RECIPE_DISH_FIRST || out > RECIPE_DISH_LAST) {
        evtSetValue(event, outVar, ITEM_MISTAKE);
        ap_cookGiveItem = ITEM_MISTAKE;
        return;
    }
    recipe = out - RECIPE_DISH_FIRST;
    if (swGet(RECIPE_FLAG_BASE + recipe)) {
        evtSetValue(event, outVar, ITEM_MISTAKE);
        ap_cookGiveItem = ITEM_MISTAKE;
        return;
    }
    romId = *(u16*)(RECIPE_ITEM_TABLE_ADDR + recipe * 2);
    if (romId == 0) {
        ap_cookGiveItem = out;
        return; // table not populated -> vanilla behavior (test builds only)
    }
    evtSetValue(event, outVar, romId);
    sPendingRecipe = recipe;
}

USER_FUNC(ap_gor_apCookChk) {
    s32 ret = cook_chk(event, isFirstCall);
    // cooking_evt uses result 1 before the cookbook upgrade (GSWF 5392), result 2 after
    applyRecipeReplacement(event, event->args[swGet(5392) ? 2 : 1]);
    return ret;
}

USER_FUNC(ap_gor_apCookChk2) {
    s32 ret = cook_chk2(event, isFirstCall);
    applyRecipeReplacement(event, event->args[2]);
    return ret;
}

USER_FUNC(ap_gor_apCookingFlag) {
    s32 item;

    (void)isFirstCall;
    ap_cookGiveItem = -1; // the cooked item has been received at this point

    if (sPendingRecipe >= 0) {
        swSet(RECIPE_FLAG_BASE + sPendingRecipe);
        sPendingRecipe = -1;
        ap_items_CheckRecipeGoal(); // recipes goal: cooking the Nth recipe warps to the credits
        return EVT_RETURN_DONE;
    }

    // Vanilla journal behavior for repeat cooks and reversion outputs
    item = evtGetValue(event, event->args[0]);
    if (item >= ITEM_GOLD_BAR) { // smallest possible vanilla output
        swSet(item - 114);
    }
    return EVT_RETURN_DONE;
}

USER_FUNC(ap_gor_apSetCookMode) {
    (void)isFirstCall;
    sCookMode = evtGetValue(event, event->args[0]) == 1 ? 1 : 0;
    sPendingRecipe = -1;
    ap_cookGiveItem = -1;
    return EVT_RETURN_DONE;
}

USER_FUNC(ap_gor_apMakeIngredientTbl) {
    s32 exclude;
    s32 count = 0;
    s32 i;

    (void)isFirstCall;
    sPendingRecipe = -1;
    ap_cookGiveItem = -1; // defensive reset at the start of every cooking interaction
    sPouchFull = FALSE;

    // Second menu passes the first pick's table position to exclude (-1 on the first menu)
    exclude = evtGetValue(event, event->args[0]);

    if (sCookMode == 1) {
        // Inventory mode: list the real pouch, vanilla-style (table index == pouch slot index, so the evt's
        // N_evt_pouch_remove_item_index args stay valid)
        s32 held = pouchGetHaveItemCnt();
        for (i = 0; i < held; i++) {
            s32 item;
            if (i == exclude) {
                continue;
            }
            item = pouchHaveItem(i);
            if (item != 0) {
                ap_gor_apCookIngredientTbl[count++] = item;
            }
        }
    } else {
        // Unlock mode: virtual ingredients, nothing gets consumed, so unlike vanilla the result needs a free pouch
        // slot: offer nothing while the pouch is full.
        s32 capacity = pouchCheckItem(ITEM_STRANGE_SACK) > 0 ? 20 : 10;
        if (pouchGetHaveItemCnt() < capacity) {
            s32 pos = 0;
            for (i = 0; i < INGREDIENT_COUNT; i++) {
                if (!swGet(INGREDIENT_FLAG_BASE + i)) {
                    continue;
                }
                if (pos++ == exclude) {
                    continue;
                }
                ap_gor_apCookIngredientTbl[count++] = ingredientIds[i];
            }
        } else {
            sPouchFull = TRUE;
        }
    }
    ap_gor_apCookIngredientTbl[count] = -1;
    evtSetValue(event, event->args[1], count);
    return EVT_RETURN_DONE;
}

USER_FUNC(ap_gor_apCookEmptyMsg) {
    event->args[1] = (EvtWord)(sPouchFull ? "ap_cook_full" : "gor_01_cook_005");
    return evt_msg_print_add(event, isFirstCall);
}

USER_FUNC(ap_gor_apCookRemove) {
    // Inventory mode consumes the real ingredients exactly like vanilla; unlock mode cooks from the virtual stock and
    // removes nothing.
    if (sCookMode == 1) {
        return evt_pouch_remove_item_index(event, isFirstCall);
    }
    return EVT_RETURN_DONE;
}

USER_FUNC(ap_gor_iri16BadgeGateBgm) {
    evtSetValue(event, LW(14), pouchCheckItem(ITEM_ATTACK_FX_B_KEY_ITEM) > 0 ? 1 : 0);
    return evt_snd_bgmon(event, isFirstCall);
}

// --- cooksanity: the subrel swapped these natives in cooking_evt when the area loaded ---
USER_FUNC(ap_gor_CookMakeTbl) {
    return Cooksanity() ? ap_gor_apMakeIngredientTbl(event, isFirstCall) : make_item_tbl(event, isFirstCall);
}

USER_FUNC(ap_gor_CookEmptyMsg) {
    return Cooksanity() ? ap_gor_apCookEmptyMsg(event, isFirstCall) : evt_msg_print_add(event, isFirstCall);
}

USER_FUNC(ap_gor_CookChk) {
    return Cooksanity() ? ap_gor_apCookChk(event, isFirstCall) : cook_chk(event, isFirstCall);
}

USER_FUNC(ap_gor_CookChk2) {
    return Cooksanity() ? ap_gor_apCookChk2(event, isFirstCall) : cook_chk2(event, isFirstCall);
}

USER_FUNC(ap_gor_CookRemove) {
    return Cooksanity() ? ap_gor_apCookRemove(event, isFirstCall) : evt_pouch_remove_item_index(event, isFirstCall);
}

USER_FUNC(ap_gor_CookingFlag) {
    return Cooksanity() ? ap_gor_apCookingFlag(event, isFirstCall) : cooking_flag(event, isFirstCall);
}

// evt_win_item_select over the cooking menu: with cooksanity, the AP ingredient table (args[1]) instead of gor's
// 20-slot item_tbl
USER_FUNC(ap_gor_CookItemSelect) {
    EvtWord* original;
    EvtWord args[4];
    s32 result;

    if (!Cooksanity()) {
        return evt_win_item_select(event, isFirstCall);
    }
    original = event->args;
    args[0] = original[0];
    args[1] = (EvtWord)ap_gor_apCookIngredientTbl;
    args[2] = original[2];
    args[3] = original[3];
    event->args = args;
    result = evt_win_item_select(event, isFirstCall);
    event->args = original;
    return result;
}
