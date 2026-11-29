// AP: tattlesanity (include/ap/tattle.h; ap/archive/PLAN-mod-port.md phase 7). Ported from TTYDAP
// rel/source/AP/main.cpp (main_partyChristineAttack_Monosiri_evt, checkTattleItem, monosiriItemCheck,
// monosiriRemapWord1, monosiriRemapStatic).

#include "ap/tattle.h"
#include "ap/state.h"
#include "battle/battle.h"
#include "battle/battle_audience.h"
#include "battle/battle_event_cmd.h"
#include "battle/battle_unit.h"
#include "driver/swdrv.h"
#include "evt/evt_audience.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario_pouch.h"

extern EvtWord btlataudevtPresentItem_Get[]; // battle_attack_audience.c (AP: global)

/** USER_FUNC(checkTattleItem, out): 1 once if the tattle just made came with an item. */
static USER_FUNC(checkTattleItem) {
    ApState* st = ap_state();

    (void)isFirstCall;
    evtSetValue(event, event->args[0], (u8)st->newTattle);
    st->newTattle = FALSE;
    return EVT_RETURN_DONE;
}

EVT_BEGIN(ap_tattle_christine_evt)
    CALL(evt_audience_ap_recovery)
    CALL(btlevtcmd_InviteApInfoReport)
    CALL(checkTattleItem, LW(0))
    IF_INT_EQUAL(LW(0), 1)
        CALL_CHILD(btlataudevtPresentItem_Get)
    END_IF
    RETURN
EVT_END()

void ap_tattle_ItemCheck(s32 unit_id) {
    ApState* st = ap_state();
    s32 itemId;

    if (swGet(unit_id + AP_TATTLE_FLAG_BASE) || ap_settings()->tattlesanity == 0) {
        return;
    }
    itemId = st->tattleItems[unit_id - 1];
    if (itemId == 0) {
        st->newTattle = FALSE;
        return; // No reward: finish the tattle without the present-item event.
    }

    st->newTattle = TRUE;
    BattleAudience_SetPresentTargetUnitId(BtlUnit_GetUnitId(BattleGetPartyPtr(_battleWorkPointer))); // Goombella
    BattleAudience_SetPresentItemNo(itemId);
    BattleAudience_SetPresentItemType(0); // Non-damaging items
    if (itemId >= 114 && itemId <= 120) {
        u8 count = 0;
        s32 i;
        for (i = 114; i <= 120; i++) {
            if (pouchCheckItem(i) > 0) {
                count++;
            }
        }
        if (ap_settings()->goal == 2 && (count + 1) >= ap_settings()->goalStars && swGet(6120) == 0) {
            swSet(6121);
        }
    }
}

static u8 s_monoVanilla[64];
static u8 s_monoHave[64];

typedef struct MonoSpan {
    u8 start;
    u8 count;
} MonoSpan;

// Packed (group << 3) | slot references into the state's enemyLoadouts for every slot of every ONE-TIME encounter,
// partitioned per recovery entry. Coverage must be complete per group (all slots 0..enemyCount-1 across entries),
// because the enemy randomizer can put any species into any slot.
static const u16 kMonoSlots[92] = {
    // [0..1]   E1/E4: hei_03 Bald Clefts
    0x0378, 0x0379,
    // [2..5]   E3: gon_03 Red Bones ambush adds (Dull Bones slots 1-4)
    0x0201, 0x0202, 0x0203, 0x0204,
    // [6..7]   E5: hei_05 Bristles
    0x03A0, 0x03A1,
    // [8]      E6/E7: gon_03 Red Bones (slot 0)
    0x0200,
    // [9..16]  E9/E10: Yux one-times (aji_08 + mri_18/20)
    0x0059, 0x0C7A, 0x0C80, 0x0C81, 0x0C82, 0x0CA1, 0x0CA8, 0x0CA9,
    // [17..18] E13: tou_rank_18 KP Koopas
    0x0E70, 0x0E71,
    // [19]     E14: tou_rank_18 KP Paratroopa
    0x0E72,
    // [20..21] E15: tou_rank_11 Bandits
    0x0EA8, 0x0EA9,
    // [22..23] E16: tou_rank_11 Big Bandits
    0x0EAA, 0x0EAB,
    // [24..26] E22/E23: X-Yux one-times (aji_04 + aji_10)
    0x0048, 0x0049, 0x0068,
    // [27..42] E24: aji X-Naut one-times (incl. the former Z-Yux slots aji_01_05[0], aji_01_07[1,2], aji_08[2] so
    //          shuffled uniques there stay recoverable)
    0x0010, 0x0011, 0x0019, 0x001A, 0x001B, 0x0038, 0x0040, 0x0041, 0x0060, 0x0061,
    0x0062, 0x0063, 0x0028, 0x0039, 0x003A, 0x005A,
    // [43..53] E25: mri X-Naut one-times
    0x0C30, 0x0C31, 0x0C38, 0x0C40, 0x0C41, 0x0C68, 0x0C69, 0x0C78, 0x0C79, 0x0CA0,
    0x0CAA,
    // [54..66] E26: aji Elite X-Naut one-times
    0x0000, 0x0001, 0x0008, 0x0009, 0x0012, 0x0018, 0x0021, 0x0030, 0x0031, 0x0032,
    0x0033, 0x0043, 0x0080,
    // [67..77] E27: aji X-Naut PhD one-times
    0x0020, 0x0029, 0x0042, 0x0050, 0x0051, 0x0058, 0x0064, 0x0070, 0x0071, 0x0072,
    0x0073,
    // [78..83] E29: las_05 Dark Bones ambush (all five slots) + las_17_04
    0x09D2, 0x09F0, 0x09D0, 0x09D1, 0x09D3, 0x09D4,
    // [84..87] E40: Glitz Pit add_1 team (group 479, 4 slots) - first-climb roster only
    0x0EF8, 0x0EF9, 0x0EFA, 0x0EFB,
    // [88..91] E41: Glitz Pit add_2 team (group 480, 4 slots) - first-climb roster only
    0x0F00, 0x0F01, 0x0F02, 0x0F03,
};

// E43/E44 (Beldam, Marilyn) are handled in ap_tattle_RemapWord1 directly.
// E35-E39 are the mod-added boss arena entries (prologue Crump, Doopliss rematch, Glitzville Bowser, Shadow Queen
// x2): boss-remap only, no encounter spans.
// E40/E41 are the Glitz Pit bottom-seed teams (tou add_1/add_2), gone from the roster once rankingInit switches to
// fighterDt_re - triggered at GSW(1703) >= 28 ("after leaving Glitz Pit", vanilla seq 172).
static const MonoSpan kMonoSpan[43] = {
    {0, 0},  {0, 2},  {2, 0},  {2, 4},  {0, 2},  {6, 2},  {8, 1},  {8, 1},
    {9, 0},  {9, 8},  {9, 8},  {17, 0}, {17, 0}, {17, 2}, {19, 1}, {20, 2},
    {22, 2}, {24, 0}, {24, 0}, {24, 0}, {24, 0}, {24, 0}, {24, 3}, {24, 3},
    {27, 16}, {43, 11}, {54, 13}, {67, 11}, {78, 0}, {78, 6}, {84, 0}, {84, 0},
    {84, 0}, {84, 0}, {84, 0}, {84, 0}, {84, 0}, {84, 0}, {84, 0}, {84, 0},
    {84, 4}, {88, 4}, {92, 0},
};

static s32 monosiriRemapBoss(s32 vanilla) {
    s32 idx;
    s32 cur;

    if (!ap_settings()->bossRandomizer) {
        return vanilla;
    }
    switch (vanilla) {
        case 0x06: idx = 2;  break;
        case 0x07: idx = 3;  break;
        case 0x08: idx = 19; break;
        case 0x14: idx = 4;  break;
        case 0x17: idx = 1;  break;
        case 0x21: idx = 23; break;
        case 0x22: idx = 15; break;
        case 0x3F: idx = 22; break;
        case 0x40: idx = 21; break;
        case 0x41: idx = 20; break;
        case 0x4C: idx = 5;  break;
        case 0x4D: idx = 7;  break;
        case 0x4F: idx = 6;  break;
        case 0x5D: idx = 17; break;
        case 0x63: idx = 16; break;
        case 0x6B: idx = 18; break;
        case 0x79: idx = 0;  break;
        case 0x84: idx = 10; break;
        case 0x87: idx = 9;  break;
        case 0x90: idx = 11; break;
        case 0x92: idx = 12; break;
        case 0x94: idx = 13; break;
        case 0x95: idx = 14; break;
        case 0xAB: idx = 8;  break;
        default: return vanilla;
    }
    cur = ap_state()->bossLoadouts[idx].enemyIds[0];
    return cur ? cur : vanilla;
}

s32 ap_tattle_RemapWord1(s32 idx, s32 curWord1) {
    // E43/E44: Beldam and Marilyn. Their tattle locations also accept the other Siren unit types, and each one
    // carries the location's item, so skip the entry once any of them is tattled (returning a set flag).
    static const u8 kSirenUnits[2][4] = {{0x1F, 0xBD, 0xC0, 0x85}, {0x20, 0xBE, 0xC1, 0x86}};
    // Yux-type occupants spawn their minis mid-battle; the minis' tattles are just as missable as the parent's, so
    // offer them for recovery too.
    static const u8 kYuxMinis[3][2] = {{0x1D, 0x1E}, {0x73, 0x74}, {0x75, 0x76}}; // parent, mini
    s32 i;
    s32 j;

    if (idx < 0 || idx >= 64) {
        return curWord1;
    }

    if (idx == 43 || idx == 44) {
        for (i = 0; i < 4; i++) {
            u8 id = kSirenUnits[idx - 43][i];
            if (swGet(id + AP_TATTLE_FLAG_BASE)) {
                return id;
            }
        }
        return kSirenUnits[idx - 43][0];
    }

    if (idx < 43 && ap_settings()->enemyRandomizer && kMonoSpan[idx].count) {
        MonoSpan span = kMonoSpan[idx];
        s32 firstId = 0;
        for (i = 0; i < span.count; i++) {
            u16 packed = kMonoSlots[span.start + i];
            s32 group = packed >> 3;
            s32 slot = packed & 7;
            s32 id;
            if (group >= AP_NUM_BATTLE_GROUPS) {
                continue;
            }
            id = ap_state()->enemyLoadouts[group].enemyIds[slot];
            if (id <= 0) {
                continue;
            }
            if (firstId == 0) {
                firstId = id;
            }
            if (swGet(id + AP_TATTLE_FLAG_BASE) == 0) {
                return id;
            }
            for (j = 0; j < 3; j++) {
                if (id == kYuxMinis[j][0] && swGet(kYuxMinis[j][1] + AP_TATTLE_FLAG_BASE) == 0) {
                    return kYuxMinis[j][1];
                }
            }
        }
        if (firstId) {
            return firstId;
        }
        return curWord1;
    }

    if (!s_monoHave[idx]) {
        s_monoVanilla[idx] = (u8)curWord1;
        s_monoHave[idx] = TRUE;
    }
    return monosiriRemapBoss(s_monoVanilla[idx]);
}

s32 ap_tattle_RemapStatic(s32 vanilla) {
    if (vanilla <= 0 || vanilla > 0xFF) {
        return vanilla;
    }
    return monosiriRemapBoss(vanilla);
}
