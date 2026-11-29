// AP: the item table at boot (include/ap/item_data.h; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP
// rel/source/init/OWR.cpp (ApplyItemDataTablePatches): the partners, the AP item and the mod's key items get their
// names, help texts and icons; the key items are renamed by what they open; prices are rescaled; and the seed's
// badge BP, badge FP and partner-move FP options shuffle or reroll those costs with the game's generator seeded
// from the seed (APSettings.musicSeed, as the music shuffle), the game's own sequence put back afterwards.

#include "ap/item_data.h"
#include "ap/icons.h"
#include "ap/item_names.h"
#include "ap/messages.h"
#include "ap/state.h"
#include "battle/battle_database_common.h"
#include "data/item_data.h"
#include "icon_ids.h"
#include "mario/mario_pouch.h"
#include "system.h"
#include "win/win_party.h"

#define ITEM_DATA_BADGES 89      // POWER_JUMP and the 88 badges after it
#define PARTNER_COUNT_WIN 7 // winPartyDt
#define PARTNER_MOVES 3     // each partner's moves after the first (waza[1..3])

// MSL rand.c
void srand(unsigned long seed);
unsigned long ap_randGetSeed(void); // AP_MOD

/** A cost from 0 to 6 with the weights 1, 2, 4, 4, 4, 3, 2 (5, 10, 20, 20, 20, 15, 10 %). */
static s8 randBellCost(void) {
    static const s32 cum[7] = {1, 3, 7, 11, 15, 18, 20};
    s32 r = irand(20);
    s32 i;

    for (i = 0; i < 7; i++) {
        if (r < cum[i]) {
            return (s8)i;
        }
    }
    return 6; // unreachable, defensive
}

static void renames(void) {
    APSettings* settings = ap_settings();

    itemDataTable[ITEM_SUPER_LUIGI1].name = ap_goombellaName;
    itemDataTable[ITEM_SUPER_LUIGI1].description = ap_goombellaDescription;
    itemDataTable[ITEM_SUPER_LUIGI1].icon_id = ICON_PARTY_GOOMBELLA;
    itemDataTable[ITEM_SUPER_LUIGI2].name = ap_koopsName;
    itemDataTable[ITEM_SUPER_LUIGI2].description = ap_koopsDescription;
    itemDataTable[ITEM_SUPER_LUIGI2].icon_id = ICON_PARTY_KOOPS;
    itemDataTable[ITEM_SUPER_LUIGI3].name = ap_flurrieName;
    itemDataTable[ITEM_SUPER_LUIGI3].description = ap_flurrieDescription;
    itemDataTable[ITEM_SUPER_LUIGI3].icon_id = ICON_PARTY_FLURRIE;
    itemDataTable[ITEM_SUPER_LUIGI4].name = ap_yoshiName;
    itemDataTable[ITEM_SUPER_LUIGI4].description = ap_yoshiDescription;
    itemDataTable[ITEM_SUPER_LUIGI4].icon_id = ICON_PARTY_YOSHI + settings->yoshiColor;
    itemDataTable[ITEM_SUPER_LUIGI5].name = ap_vivianName;
    itemDataTable[ITEM_SUPER_LUIGI5].description = ap_vivianDescription;
    itemDataTable[ITEM_SUPER_LUIGI5].icon_id = ICON_PARTY_VIVIAN;
    itemDataTable[ITEM_FREE_SLOT_1_UNUSED].name = ap_bobberyName;
    itemDataTable[ITEM_FREE_SLOT_1_UNUSED].description = ap_bobberyDescription;
    itemDataTable[ITEM_FREE_SLOT_1_UNUSED].icon_id = ICON_PARTY_BOBBERY;
    itemDataTable[ITEM_FREE_SLOT_2_UNUSED].name = ap_mowzName;
    itemDataTable[ITEM_FREE_SLOT_2_UNUSED].description = ap_mowzDescription;
    itemDataTable[ITEM_FREE_SLOT_2_UNUSED].icon_id = ICON_PARTY_MS_MOWZ;
    itemDataTable[ITEM_FREE_SLOT_3_UNUSED].name = ap_apItemName;
    itemDataTable[ITEM_FREE_SLOT_3_UNUSED].description = ap_apItemDescription;
    itemDataTable[ITEM_FREE_SLOT_3_UNUSED].icon_id = AP_ICON_AP_ITEM;
    itemDataTable[ITEM_GOLDBOB_GUIDE_2_UNUSED].name = ap_tenCoinsName;
    itemDataTable[ITEM_GOLDBOB_GUIDE_2_UNUSED].description = ap_tenCoinsDescription;
    itemDataTable[ITEM_GOLDBOB_GUIDE_2_UNUSED].icon_id = ICON_ITEM_COIN;
    itemDataTable[ITEM_GOLDBOB_GUIDE_3_UNUSED].name = ap_returnPipeName; // the Return Pipe
    itemDataTable[ITEM_GOLDBOB_GUIDE_3_UNUSED].description = ap_returnPipeDescription;
    itemDataTable[ITEM_GOLDBOB_GUIDE_3_UNUSED].icon_id = AP_ICON_RETURN_PIPE;
    itemDataTable[ITEM_GOLDBOB_GUIDE_3_UNUSED].type_sort_order = 1;
    itemDataTable[ITEM_TRIPLE_DIP].name = ap_saveBlockName; // the Save Block key item
    itemDataTable[ITEM_TRIPLE_DIP].description = ap_saveBlockDescription;
    itemDataTable[ITEM_TRIPLE_DIP].icon_id = AP_ICON_SAVE_BLOCK;
    itemDataTable[ITEM_TRIPLE_DIP].type_sort_order = 2;
    // The battle menu's Triple Dip entry keeps the vanilla text and icon (battle_seq_command.c
    // _btlcmd_MakeMultiItemTable)
    itemDataTable[ITEM_AP_WALRUS_WHISKERS].name = ap_walrusWhiskersName;
    itemDataTable[ITEM_AP_WALRUS_WHISKERS].description = ap_walrusWhiskersDescription;
    itemDataTable[ITEM_AP_WALRUS_WHISKERS].icon_id = AP_ICON_WALRUS_WHISKERS;
    itemDataTable[ITEM_PLANE_CURSE].name = ap_planeModeName;
    itemDataTable[ITEM_PLANE_CURSE].description = ap_planeModeDescription;
    itemDataTable[ITEM_PAPER_CURSE].name = ap_paperModeName;
    itemDataTable[ITEM_PAPER_CURSE].description = ap_paperModeDescription;
    itemDataTable[ITEM_TUBE_CURSE].name = ap_tubeModeName;
    itemDataTable[ITEM_TUBE_CURSE].description = ap_tubeModeDescription;
    itemDataTable[ITEM_BOAT_CURSE].name = ap_boatModeName;
    itemDataTable[ITEM_BOAT_CURSE].description = ap_boatModeDescription;
    itemDataTable[ITEM_WHACKA_BUMP].sell_price = 30;

    itemDataTable[ITEM_UNUSED_DEFEND_BADGE].icon_id = ICON_SHADOW_SIRENS_MARIO_POSTER;
    // The real Briefcase lives here now (its old slot hosts the Battle Trunks Pack): the vanilla entry is copied
    // before that slot is overwritten, so name, description, icon, sort order and key-item data carry over
    itemDataTable[ITEM_UNUSED_DEFEND_BADGE_P] = itemDataTable[ITEM_BRIEFCASE];
    itemDataTable[ITEM_MARIO_POSTER].icon_id = AP_ICON_COURAGE_SHELL_PACKAGE;
    itemDataTable[ITEM_MARIO_POSTER].name = ap_shellPackName;
    itemDataTable[ITEM_MARIO_POSTER].description = ap_shellPackDescription;
    itemDataTable[ITEM_BRIEFCASE].icon_id = AP_ICON_BATTLE_TRUNK_PACK;
    itemDataTable[ITEM_BRIEFCASE].name = ap_trunkPackName;
    itemDataTable[ITEM_BRIEFCASE].description = ap_trunkPackDescription;
}

static void prices(void) {
    s32 i;
    s32 divisor;

    for (i = ITEM_POWER_JUMP; i < ITEM_TYPE_MAX; i++) {
        if (itemDataTable[i].sell_price >= 250) {
            divisor = 6;
        } else if (itemDataTable[i].sell_price >= 100) {
            divisor = 4;
        } else {
            divisor = 2;
        }
        itemDataTable[i].sell_price = ((itemDataTable[i].sell_price / divisor + 2) / 5) * 5;
        itemDataTable[i].buy_price = itemDataTable[i].discount_price = itemDataTable[i].sell_price * 2;
    }
}

static void keyRenames(void) {
    itemDataTable[ITEM_ELEVATOR_KEY_0x1A].name = ap_elevatorKeyStationName;
    itemDataTable[ITEM_CARD_KEY_0x1D].name = ap_cardKey1Name;
    itemDataTable[ITEM_CARD_KEY_0x1E].name = ap_cardKey2Name;
    itemDataTable[ITEM_CARD_KEY_0x1F].name = ap_cardKey3Name;
    itemDataTable[ITEM_CARD_KEY_0x20].name = ap_cardKey4Name;
    itemDataTable[ITEM_PALACE_KEY_0x26].name = ap_palaceKeyTowerName;
    itemDataTable[ITEM_ELEVATOR_KEY_0x1B].name = ap_elevatorKey1Name;
    itemDataTable[ITEM_ELEVATOR_KEY_0x1C].name = ap_elevatorKey2Name;
    itemDataTable[ITEM_STATION_KEY_0x18].name = ap_stationKey1Name;
    itemDataTable[ITEM_STATION_KEY_0x19].name = ap_stationKey2Name;
    itemDataTable[ITEM_STORAGE_KEY_0x12].name = ap_storageKey1Name;
    itemDataTable[ITEM_STORAGE_KEY_0x13].name = ap_storageKey2Name;
    itemDataTable[ITEM_BLACK_KEY_0x21].name = ap_blackKeyPlaneName;
    itemDataTable[ITEM_BLACK_KEY_0x22].name = ap_blackKeyPaperName;
    itemDataTable[ITEM_BLACK_KEY_0x23].name = ap_blackKeyTubeName;
    itemDataTable[ITEM_BLACK_KEY_0x24].name = ap_blackKeyBoatName;

    // Progressive items
    itemDataTable[ITEM_BOOTS].name = ap_progressiveBootsName;
    itemDataTable[ITEM_HAMMER].name = ap_progressiveHammerName;
}

static void badgeBpCosts(u8 mode) {
    s8 costs[ITEM_DATA_BADGES];
    s32 slots[ITEM_DATA_BADGES];
    s32 validCount;
    s32 i, j;
    s8 c;

    switch (mode) {
        case 1: // shuffle the non-zero costs among their badges
            validCount = 0;
            for (i = 0; i < ITEM_DATA_BADGES; i++) {
                c = itemDataTable[ITEM_POWER_JUMP + i].bp_cost;
                if (c != 0) {
                    costs[validCount] = c;
                    slots[validCount] = i;
                    validCount++;
                }
            }
            for (i = validCount - 1; i > 0; i--) {
                j = irand(i + 1);
                c = costs[i];
                costs[i] = costs[j];
                costs[j] = c;
            }
            for (i = 0; i < validCount; i++) {
                itemDataTable[ITEM_POWER_JUMP + slots[i]].bp_cost = costs[i];
            }
            break;
        case 2: // a random cost for each badge that has one
            for (i = 0; i < ITEM_DATA_BADGES; i++) {
                if (itemDataTable[ITEM_POWER_JUMP + i].bp_cost != 0) {
                    itemDataTable[ITEM_POWER_JUMP + i].bp_cost = randBellCost();
                }
            }
            break;
        default:
            break;
    }
}

static void badgeFpCosts(u8 mode) {
    s8 fpCosts[ITEM_DATA_BADGES];
    s32 slots[ITEM_DATA_BADGES];
    s32 validCount;
    s32 i, j;
    s8 c;
    BattleWeapon* wp;

    // The badges' vanilla FP costs, for their menu descriptions (ap_messages_Search rewrites the cost they state)
    for (i = 0; i < ITEM_DATA_BADGES && i < AP_BADGE_FP_COUNT; i++) {
        wp = itemDataTable[ITEM_POWER_JUMP + i].battle_params;
        ap_badgeVanillaFp[i] = wp ? (s8)wp->baseFpCost : 0;
    }
    switch (mode) {
        case 1:
            validCount = 0;
            for (i = 0; i < ITEM_DATA_BADGES; i++) {
                wp = itemDataTable[ITEM_POWER_JUMP + i].battle_params;
                if (wp && wp->baseFpCost != 0) {
                    fpCosts[validCount] = (s8)wp->baseFpCost;
                    slots[validCount] = i;
                    validCount++;
                }
            }
            for (i = validCount - 1; i > 0; i--) {
                j = irand(i + 1);
                c = fpCosts[i];
                fpCosts[i] = fpCosts[j];
                fpCosts[j] = c;
            }
            for (i = 0; i < validCount; i++) {
                wp = itemDataTable[ITEM_POWER_JUMP + slots[i]].battle_params;
                wp->baseFpCost = (u8)fpCosts[i];
            }
            break;
        case 2:
            for (i = 0; i < ITEM_DATA_BADGES; i++) {
                wp = itemDataTable[ITEM_POWER_JUMP + i].battle_params;
                if (wp && wp->baseFpCost != 0) {
                    wp->baseFpCost = (u8)randBellCost();
                }
            }
            break;
        default:
            break;
    }
}

/** The partners' moves after their first (the mod's partnerBattleWeaponArr[i * 4 + j], j = 1..3: the waza tables
 *  in winPartyDt order). */
static void partnerFpCosts(u8 mode) {
    s8 fpCosts[PARTNER_COUNT_WIN * PARTNER_MOVES];
    s32 slotP[PARTNER_COUNT_WIN * PARTNER_MOVES];
    s32 slotW[PARTNER_COUNT_WIN * PARTNER_MOVES];
    s32 validCount;
    s32 i, j;
    s8 c;
    BattleWeapon* wp;

    switch (mode) {
        case 1:
            validCount = 0;
            for (i = 0; i < PARTNER_COUNT_WIN; i++) {
                for (j = 1; j <= PARTNER_MOVES; j++) {
                    c = (s8)winPartyDt[i].waza[j]->baseFpCost;
                    if (c != 0) {
                        fpCosts[validCount] = c;
                        slotP[validCount] = i;
                        slotW[validCount] = j;
                        validCount++;
                    }
                }
            }
            for (i = validCount - 1; i > 0; i--) {
                j = irand(i + 1);
                c = fpCosts[i];
                fpCosts[i] = fpCosts[j];
                fpCosts[j] = c;
            }
            for (i = 0; i < validCount; i++) {
                winPartyDt[slotP[i]].waza[slotW[i]]->baseFpCost = (u8)fpCosts[i];
            }
            break;
        case 2:
            for (i = 0; i < PARTNER_COUNT_WIN; i++) {
                for (j = 1; j <= PARTNER_MOVES; j++) {
                    wp = winPartyDt[i].waza[j];
                    if (wp->baseFpCost != 0) {
                        wp->baseFpCost = (u8)randBellCost();
                    }
                }
            }
            break;
        default:
            break;
    }
}

void ap_item_data_Apply(void) {
    APSettings* settings = ap_settings();
    unsigned long old;

    renames();
    prices();
    if (settings->firstAttack) {
        itemDataTable[ITEM_FIRST_ATTACK].bp_cost = 0;
    }
    keyRenames();

    old = ap_randGetSeed();
    srand(settings->musicSeed);
    badgeBpCosts(settings->badgeBP);
    badgeFpCosts(settings->badgeFP);
    partnerFpCosts(settings->partnerFP);
    srand(old);
}
