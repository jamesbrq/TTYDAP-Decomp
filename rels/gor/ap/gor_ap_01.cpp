// gor (Rogueport): the AP mod's code only gor.rel links: gor_01's cooking (cooksanity) and the iri16 badge gate.
// (gor2.rel, gor_02 and gor_03, doesn't have gor_01's cooking natives these fall back to; ap/rel_splits.json)

#include "AP/rel_patch_definitions.h"
#include "OWR.h"
#include "boss_script.h"
#include "ttyd/common_types.h"
#include "ttyd/evt_msg.h"
#include "ttyd/evt_pouch.h"
#include "ttyd/evt_snd.h"
#include "ttyd/evtmgr_cmd.h"
#include "ttyd/mario_pouch.h"
#include "ttyd/swdrv.h"

#include <cstdint>

using namespace mod;
using namespace mod::ap_cooking;
using namespace ttyd;
using namespace ttyd::common;

extern "C"
{
// gor_01.c (vanilla cooking natives) and DOL natives the dispatchers fall back to
int32_t cook_chk(evtmgr::EvtEntry *evt, bool isFirstCall);
int32_t cook_chk2(evtmgr::EvtEntry *evt, bool isFirstCall);
int32_t make_item_tbl(evtmgr::EvtEntry *evt, bool isFirstCall);
int32_t cooking_flag(evtmgr::EvtEntry *evt, bool isFirstCall);
int32_t evt_win_item_select(evtmgr::EvtEntry *evt, bool isFirstCall);
int32_t evt_msg_print_add(evtmgr::EvtEntry *evt, bool isFirstCall);
int32_t evt_pouch_remove_item_index(evtmgr::EvtEntry *evt, bool isFirstCall);
}

namespace
{
bool Cooksanity()
{
    return mod::owr::gState->apSettings->cooksanity != 0;
}
} // namespace

extern "C"
{
extern "C" int32_t ap_gor_apCookIngredientTbl[kIngredientCount + 1];
int32_t ap_gor_apCookIngredientTbl[kIngredientCount + 1];

// Recipe index carried from apCookChk/apCookChk2 to apCookingFlag so the check flag
// is only set once the result item has actually been received.
int32_t sPendingRecipe = -1;

// Cooking mode, chosen by the player per cook via ap_cook_mode_evt:
// 0 = unlocked ingredient stock: nothing is consumed, each recipe yields its AP
//     item exactly once; repeats and reversion recipes always produce a Mistake.
// 1 = real inventory: pure vanilla cooking (real ingredients consumed, vanilla
//     outputs, no checks) — the only source of farmable dishes/reversions, so the
//     vanilla ingredient economy bounds any farming.
int32_t sCookMode = 0;

// Set when the unlock-mode menu came out empty ONLY because every regular item
// slot is taken; apCookEmptyMsg turns it into a dedicated message instead of
// letting the vanilla "no ingredients" line mislead the player.
bool sPouchFull = false;

// Decide what the cook actually hands out. outVar is the evt arg holding the result.
// Everything cooked is recorded in gCookGiveItem so pouchGetItemHook never treats
// cooked results as ingredient-unlocking pickups; the ONLY exception is a recipe's
// first unlock-mode cook, whose AP item is a real acquisition and must unlock
// normally even offline.
void applyRecipeReplacement(evtmgr::EvtEntry *evt, int32_t outVar)
{
    sPendingRecipe = -1;
    gCookGiveItem = -1;

    int32_t out = static_cast<int32_t>(evtmgr_cmd::evtGetValue(evt, outVar));
    if (out == 0)
        out = ItemId::MISTAKE; // cooking_evt itself turns 0 into Mistake after this

    if (sCookMode == 1)
    {
        // Inventory mode: vanilla cooking, but cooked results still never unlock.
        gCookGiveItem = out;
        return;
    }

    // Unlocked-ingredient mode: reversion recipes (non-dish outputs) belong to
    // inventory mode only, and every recipe pays out its AP item exactly once.
    if (out < kRecipeDishFirst || out > kRecipeDishLast)
    {
        evtmgr_cmd::evtSetValue(evt, outVar, ItemId::MISTAKE);
        gCookGiveItem = ItemId::MISTAKE;
        return;
    }
    const int32_t recipe = out - kRecipeDishFirst;
    if (swdrv::swGet(kRecipeFlagBase + recipe))
    {
        evtmgr_cmd::evtSetValue(evt, outVar, ItemId::MISTAKE);
        gCookGiveItem = ItemId::MISTAKE;
        return;
    }
    const uint16_t romId = *reinterpret_cast<uint16_t *>(kRecipeItemTableAddr + recipe * 2);
    if (romId == 0)
    {
        gCookGiveItem = out;
        return; // table not populated -> vanilla behavior (test builds only)
    }
    evtmgr_cmd::evtSetValue(evt, outVar, romId);
    sPendingRecipe = recipe;
}


int32_t ap_gor_apCookChk(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    const int32_t ret = cook_chk(evt, isFirstCall);
    // cooking_evt uses result 1 before the cookbook upgrade (GSWF 5392), result 2 after
    applyRecipeReplacement(evt, evt->evtArguments[swdrv::swGet(5392) ? 2 : 1]);
    return ret;
}

int32_t ap_gor_apCookChk2(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    const int32_t ret = cook_chk2(evt, isFirstCall);
    applyRecipeReplacement(evt, evt->evtArguments[2]);
    return ret;
}

int32_t ap_gor_apCookingFlag(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    (void)isFirstCall;
    gCookGiveItem = -1; // the cooked item has been received at this point

    if (sPendingRecipe >= 0)
    {
        swdrv::swSet(kRecipeFlagBase + sPendingRecipe);
        sPendingRecipe = -1;
        mod::owr::checkRecipeGoal(); // recipes goal: cooking the Nth recipe warps to the credits
        return 2;
    }

    // Vanilla journal behavior for repeat cooks and reversion outputs
    const int32_t item = static_cast<int32_t>(evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]));
    if (item >= ItemId::GOLD_BAR) // smallest possible vanilla output
        swdrv::swSet(item - 114);
    return 2;
}

int32_t ap_gor_apSetCookMode(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    (void)isFirstCall;
    sCookMode = evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]) == 1 ? 1 : 0;
    sPendingRecipe = -1;
    gCookGiveItem = -1;
    return 2;
}

int32_t ap_gor_apMakeIngredientTbl(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    (void)isFirstCall;
    sPendingRecipe = -1;
    gCookGiveItem = -1; // defensive reset at the start of every cooking interaction
    sPouchFull = false;

    // Second menu passes the first pick's table position to exclude (-1 on the first menu)
    const int32_t exclude = static_cast<int32_t>(evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]));
    int32_t count = 0;

    if (sCookMode == 1)
    {
        // Inventory mode: list the real pouch, vanilla-style (table index == pouch
        // slot index, so the evt's N_evt_pouch_remove_item_index args stay valid)
        const int32_t held = mario_pouch::pouchGetHaveItemCnt();
        for (int32_t i = 0; i < held; i++)
        {
            if (i == exclude)
                continue;
            const int32_t item = mario_pouch::pouchHaveItem(i);
            if (item != 0)
                ap_gor_apCookIngredientTbl[count++] = item;
        }
    }
    else
    {
        // Unlock mode: virtual ingredients, nothing gets consumed, so unlike vanilla
        // the result needs a free pouch slot: offer nothing while the pouch is full.
        const int32_t capacity = mario_pouch::pouchCheckItem(ItemId::STRANGE_SACK) > 0 ? 20 : 10;
        if (mario_pouch::pouchGetHaveItemCnt() < capacity)
        {
            int32_t pos = 0;
            for (int32_t k = 0; k < kIngredientCount; k++)
            {
                if (!swdrv::swGet(kIngredientFlagBase + k))
                    continue;
                if (pos++ == exclude)
                    continue;
                ap_gor_apCookIngredientTbl[count++] = kIngredientIds[k];
            }
        }
        else
        {
            sPouchFull = true;
        }
    }
    ap_gor_apCookIngredientTbl[count] = -1;
    evtmgr_cmd::evtSetValue(evt, evt->evtArguments[1], count);
    return 2;
}

int32_t ap_gor_apCookEmptyMsg(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    evt->evtArguments[1] = static_cast<int32_t>(
        reinterpret_cast<intptr_t>(sPouchFull ? "ap_cook_full" : "gor_01_cook_005"));
    return ttyd::evt_msg::evt_msg_print_add(evt, isFirstCall);
}

int32_t ap_gor_apCookRemove(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    // Inventory mode consumes the real ingredients exactly like vanilla; unlock
    // mode cooks from the virtual stock and removes nothing.
    if (sCookMode == 1)
        return evt_pouch_remove_item_index(evt, isFirstCall);
    (void)evt;
    (void)isFirstCall;
    return 2;
}

int32_t ap_gor_iri16BadgeGateBgm(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    evtmgr_cmd::evtSetValue(
        evt, LW(14), mario_pouch::pouchCheckItem(ItemId::ATTACK_FX_B_KEY_ITEM) > 0 ? 1 : 0);
    return evt_snd::evt_snd_bgmon(evt, isFirstCall);
}

// --- cooksanity: the subrel swapped these natives in cooking_evt when the area loaded ---
int32_t ap_gor_CookMakeTbl(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    return Cooksanity() ? ap_gor_apMakeIngredientTbl(evt, isFirstCall) : make_item_tbl(evt, isFirstCall);
}
int32_t ap_gor_CookEmptyMsg(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    return Cooksanity() ? ap_gor_apCookEmptyMsg(evt, isFirstCall) : evt_msg_print_add(evt, isFirstCall);
}
int32_t ap_gor_CookChk(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    return Cooksanity() ? ap_gor_apCookChk(evt, isFirstCall) : cook_chk(evt, isFirstCall);
}
int32_t ap_gor_CookChk2(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    return Cooksanity() ? ap_gor_apCookChk2(evt, isFirstCall) : cook_chk2(evt, isFirstCall);
}
int32_t ap_gor_CookRemove(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    return Cooksanity() ? ap_gor_apCookRemove(evt, isFirstCall) : evt_pouch_remove_item_index(evt, isFirstCall);
}
int32_t ap_gor_CookingFlag(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    return Cooksanity() ? ap_gor_apCookingFlag(evt, isFirstCall) : cooking_flag(evt, isFirstCall);
}
// evt_win_item_select over the cooking menu: with cooksanity, the AP ingredient table (args[1])
// instead of gor's 20-slot item_tbl
int32_t ap_gor_CookItemSelect(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    if (!Cooksanity())
        return evt_win_item_select(evt, isFirstCall);
    int32_t *original = evt->evtArguments;
    int32_t args[4] = {original[0], reinterpret_cast<int32_t>(ap_gor_apCookIngredientTbl), original[2], original[3]};
    evt->evtArguments = args;
    const int32_t result = evt_win_item_select(evt, isFirstCall);
    evt->evtArguments = original;
    return result;
}

}
