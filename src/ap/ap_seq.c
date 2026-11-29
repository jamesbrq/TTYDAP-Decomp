// AP: the sequence and map-change rules (include/ap/seq.h; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP
// rel/source/OWR.cpp (seqSetSeqHook, seq_gameInitHook, _load_Hook, logoSkip, OSLinkHook, OWR::SequenceInit,
// OWR::OnModuleLoaded, GSWF_ARR).

#include "ap/seq.h"
#include "ap/boss_script.h"
#include "ap/client_teleport.h"
#include "ap/deathlink.h"
#include "ap/entrance.h"
#include "ap/field_enemy.h"
#include "ap/mirror.h"
#include "ap/partner.h"
#include "ap/randomizer.h"
#include "ap/save_block.h"
#include "ap/state.h"
#include "ap/tracker.h"
#include "ap/unit_packs.h"
#include "ap/util.h"
#include "driver/msgdrv.h"
#include "driver/npcdrv.h"
#include "driver/swdrv.h"
#include "evt/evt_pouch.h"
#include "mario/mario.h"
#include "mario/mario_party.h"
#include "mario/mario_pouch.h"
#include "mario/mariost.h"
#include "party.h"
#include "party_member.h"
#include "seq/seq_mapchange.h"
#include "version.h"
#include <dolphin/os/OSModule.h>
#include <string.h>

// The game's bodies (seqdrv.c, seq_game.c, seq_mapchange.c, seq_logo.c)

// The flags a new file starts with (tutorials, explanations and scenes the AP start skips)
static const u16 startFlags[] = {
    0,    // Shop tutorial
    37,   // Email explanations
    38,
    233,  // Save block, heart block and item tutorials
    234,
    235,
    1187, // Zess T. blocking gate enable
    1189, // Contact Lens ordered and in the shop
    1191,
    1197, // Skip Zess T.'s explanation
    1203, // Merlon up arrow
    1214, // Podley's speech
    1230, // Pianta shop back door
    1341, // Attempt to enter the chapter 4 pipe early
    1805, // Goombella telling you about tattling
    1925, // Chapter 4: talked to the shopkeeper once
    // 2413, Sir Swoop cutscene
    2445, // Chapter 3: Jolene's hallway cutscene
    2451, // Chapter 3: poison cake
    2496, // Post chapter 3 guard
    2884, // Returned from chapter 2
    3874, // Goldbob's approval
    3880, // Spawn General White
    6300, // Visited Rogueport
};

// The cutscene-skip flags a new file starts with
static const u16 cutsceneSkipFlags[] = {
    1193, // Rogueport Pre-Old Letter Check Part 1
    1194, // Rogueport Pre-Old Letter Check Part 2
    1204, // Rogueport Talking to Merlon Outside
    1212, // Rogueport Gus Introduction
    1236, // Rogueport Don Pianta Pre-Blimp Ticket
    1237, // Rogueport Lucky Lottery Tutorial
    1325, // Rogueport Sewers Dazzle Introduction
    1342, // Rogueport Sewers Rip Cheato Introduction 1
    1353, // Rogueport Sewers Black Chest Cutscene
    1371, // Rogueport Sewers Rip Cheato Introduction 2
    1492, // Hooktail's Castle Black Chest Cutscene
    1781, // Petal Meadows Pre-Koops
    1782, // Petal Meadows Post Koops
    1932, // Twilight Town Black Chest Cutscene
    2392, // Glitz Pit Minor League Crew Introductions
    2395, // Glitz Pit Goomba Bros. Intro
    2397, // Glitz Pit Armored Harriers Intro
    2398, // Glitz Pit Armored Harriers 1st Win
    2399, // Glitz Pit Rawk Hawk Intro
    2401, // Glitz Pit Entered Promoter's Office from Air Vent
    2413, // Glitz Pit Sir Swoop Registers
    2513, // Glitz Pit Rawk Hawk Banter
    2514, // Glitz Pit Rawk Hawk Half HP
    2515, // Glitz Pit Rawk Hawk Desperation Phase
    2516, // Glitz Pit Rawk Hawk Hanging from Ceiling
    2847, // The Great Tree 10 Jabbi Introduction
    2855, // The Great Tree 100 Jabbi Introduction
    2982, // Pirate's Grotto Saw Toads on Boat
    3129, // Keelhaul Key Talked to Flavio about Bobbery
    3131, // Post Keelhaul Key Bridge Cutscene
    3136, // Pre-Keelhaul Key Embers at Pirate's Grotto Entrance
    3429, // Toodles Asks for Help
    3430, // Agreed to Help Toodles
    3431, // Excess Express Waitress Asks for Help
    3432, // Agreed to Help the Excess Express Waitress
    3438, // Excess Express Talked to Conductor on First Night
    3574, // Riverside Station Stationmaster Toad Cutscene
    3884, // Path to Fahr Outpost Intro
    4330, // Riddle Tower 3rd Floor 1st Entry
    6016, // Hooktail's Castle Meeting Ms. Mowz
    6023, // The Great Tree Zig-Zag Room Jabbi Running Away
    6035, // Storage Room Ms. Mowz Cutscene
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

void ap_seq_NewFileSetup(void) {
    const OSModuleInfo* rel;
    APSettings* settings = ap_settings();
    BOOL apEnabled;
    PouchData* pouch;
    u32 i;

    if (seqGetNextSeq() != SEQ_MAP_CHANGE) {
        return;
    }
    rel = (const OSModuleInfo*)gp->relocationBase;
    if (!rel) {
        return;
    }
    if (rel->id == AP_REL_ID_DMO) {
        return;
    }
    TutorialCrumpPatches(ap_unit_packs_GetKind(0x06));

    if (swByteGet(AP_GSW(0)) != 0) {
        return;
    }
    swByteSet(AP_GSW(0), 16);
    swByteSet(AP_GSW(1), 3);
    swByteSet(AP_GSW(3), 1);
    swByteSet(AP_GSW(4), 1);
    swByteSet(AP_GSW(12), 1);
    pouchGetStarStone(0);

    // The settings in GSWs, so the scripts read them easily
    swByteSet(1727, settings->grubbaBribeDirection);
    swByteSet(1728, settings->grubbaBribeCost);

    if (settings->cutsceneSkip) {
        swByteSet(AP_GSW(1), 5);
        swByteSet(AP_GSW(2), 11);
        swByteSet(AP_GSW(3), 4);
        swByteSet(AP_GSW(4), 7);
        swByteSet(AP_GSW(7), 2);
        swByteSet(AP_GSW(15), 1);
        swByteSet(AP_GSW(18), 2);
        swByteSet(AP_GSW(19), 1);
        for (i = 0; i < COUNT(cutsceneSkipFlags); i++) {
            swSet(cutsceneSkipFlags[i]);
        }
    }
    if (settings->enemyRandomizer != 0) {
        swSet(2509); // Chapter 3 first strike flag
    }

    pouchGetItem(ITEM_GOLDBOB_GUIDE_3_UNUSED); // the Return Pipe
    pouchGetItem(ITEM_TRIPLE_DIP);             // the Save Block

    apEnabled = settings->apEnabled != 0;
    if (apEnabled) {
        pouchSetPartyColor(PARTY_YOSHI, settings->yoshiColor);
        pouchSetYoshiName(settings->yoshiName);
        partyJoin(settings->startingPartner);
        marioPartyHello(settings->startingPartner);
        if (settings->openWestside) {
            swSet(6124); // Zess T. guards her kitchen instead of the west gate
        }
    }

    for (i = 0; i < COUNT(startFlags); i++) {
        swSet(startFlags[i]);
    }

    // A full recovery for Mario and the partners (the user funcs don't read their arguments); pouchRevisePartyParam
    // sets each partner's stats (else they'd have at most 10 HP)
    pouchReviseMarioParam();
    evt_pouch_mario_recovery(NULL, FALSE);
    pouchRevisePartyParam();
    evt_pouch_all_party_recovery(NULL, FALSE);

    if (apEnabled) {
        // Starting stats
        pouch = pouchGetPtr();
        pouch->baseMaxHP = settings->startingHP;
        pouch->maximumHP = settings->startingHP;
        pouch->currentHP = settings->startingHP;
        pouch->baseMaxFP = settings->startingFP;
        pouch->maximumFP = settings->startingFP;
        pouch->currentFP = settings->startingFP;
        pouch->maximumBP = settings->startingBP;
        pouch->availableBP = settings->startingBP;
        pouch->level = settings->startingLevel;
        pouch->rank = ap_getStageRankFromLevel(settings->startingLevel);
    }
}

/** The Excess Express map for the story phase: _a, _b (nights) or _c (days). */
static const char* rshPhaseMap(const char* map, const char* b, const char* c) {
    u8 value = (u8)swByteGet(AP_GSW(6));

    if ((value >= 8 && value < 14) || (value >= 29 && value < 30)) {
        return b;
    } else if ((value >= 14 && value < 22) || (value >= 30 && value < 31)) {
        return c;
    }
    return map;
}

BOOL ap_seq_SetSeq(SequenceType seq, const char** mapOut, const char** beroOut) {
    const char* map = *mapOut;
    const char* bero = *beroOut;
    ApState* st = ap_state();
    const char* destMap;
    const char* destBero;
    MarioWork* player;
    PartyEntry* follower;
    APSettings* settings;

    if (st == NULL) {
        return TRUE; // before boot (the mod's hook was set at boot)
    }
    settings = st->apSettings;

    // The client's memory test keeps battles from starting except the ones it asks for. The battle counts as won
    // (FieldBattleInfo.result), so a script waiting on it (evt_npc_wait_battle_end) goes on: a map's init event that
    // starts a fight would otherwise hold the map change forever
    if (seq == SEQ_BATTLE && ap_client_teleport_BattlesSuppressed()) {
        fbatGetPointer()->info.result = 1;
        return FALSE;
    }
    ap_deathlink_OnSetSeq(seq);

    // The starstone item pointers go (they'd be stale)
    st->starItemPtr = NULL;
    st->starstoneName = NULL;
    st->starstoneFunctionPtr = NULL;

    if (!map) {
        return TRUE;
    }
    // map 1: no strcmp on it
    if (map == (const char*)1) {
        return TRUE;
    }

    destMap = NULL;
    destBero = NULL;
    if (ap_entrance_GetDestination(st->entranceData, st->entranceDataCount, map, bero, &destMap, &destBero)) {
        map = destMap;
        bero = destBero;
    }
    st->fastTraveling = FALSE;

    // Once westside has been reached her gate block is redundant: Zess T. guards her kitchen door instead (gor_01).
    // Cooking still needs the Contact Lens delivered (GSWF 1188 stays)
    if (strcmp(map, "gor_03") == 0) {
        swSet(6124);
    }
    // Don Pianta's cutscene flag once the player leaves westside
    if (swByteGet(AP_GSW(9)) >= 3) {
        swSet(6000);
    }
    // Punio's sewer story, warped out of early
    if (swByteGet(AP_GSW(18)) >= 3 && strncmp(map, "win", 3) == 0) {
        swByteSet(AP_GSW(18), 5);
    }
    // The post-chapter 2 checks as soon as the chapter is beaten
    if (swByteGet(AP_GSW(13)) >= 11 && strncmp(map, "mri", 3) == 0) {
        swSet(2884);
    }
    // The chapter 5 prologue after Cortez
    if (swByteGet(AP_GSW(17)) >= 10 && swByteGet(AP_GSW(5)) < 7 && strncmp(map, "muj", 3) != 0 &&
        strncmp(map, "dou", 3) != 0) {
        swByteSet(AP_GSW(5), 11);
    }

    player = marioGetPtr();
    if (strncmp(map, "tou", 3) == 0 && swGet(6075) == 1 && player->prevPartyMemberId[1] == PARTY_EGG) {
        partyKill2(1);
    }

    if (settings->cutsceneSkip) {
        if (swByteGet(AP_GSW(11)) == 1) { // Hooktail's Castle Intro
            swByteSet(AP_GSW(11), 3);
        }
        if (swByteGet(AP_GSW(18)) == 3) { // Rogueport Sewers Punio Post Passageway Opened
            swByteSet(AP_GSW(18), 5);
        }
        if (swByteGet(AP_GSW(13)) == 3) { // The Great Tree Ms. Mowz Knocks Out X-Naut
            swByteSet(AP_GSW(13), 4);
        }
        if (swGet(2400) == 1 && swByteGet(AP_GSW(3)) == 12) { // Glitz Pit Rawk Hawk Defeated
            swByteSet(AP_GSW(3), 14);
        }
        if (swByteGet(AP_GSW(3)) == 15) { // Glitz Pit Air Vent (Champ's Room -> Grubba's Office)
            swByteSet(AP_GSW(3), 17);
        }
        if (swByteGet(AP_GSW(3)) == 18) { // Glitz Pit Finding Grubba's Paper in Desk
            swByteSet(AP_GSW(3), 19);
        }
        if (swByteGet(AP_GSW(14)) == 5) { // Creepy Steeple Intro
            swByteSet(AP_GSW(14), 6);
        }
        if (swByteGet(AP_GSW(19)) == 2) { // Keelhaul Key After Saving Bobbery from Tree
            swByteSet(AP_GSW(19), 3);
        }
        if (swByteGet(AP_GSW(17)) == 1) { // Pirate's Grotto Post Entry
            swByteSet(AP_GSW(17), 3);
        }
        if (swByteGet(AP_GSW(17)) == 7) { // Pirate's Grotto Pre-Cortez
            swByteSet(AP_GSW(17), 9);
        }
        if (swByteGet(AP_GSW(9)) == 5) { // Keelhaul Key Frankie's 100 I Love Yous
            swByteSet(AP_GSW(9), 6);
        }
        if (swByteGet(AP_GSW(9)) == 10) { // Rogueport Westside Post Train Ticket Check
            swByteSet(AP_GSW(9), 11);
        }
        if (swByteGet(AP_GSW(6)) == 2) { // Excess Express Long Intro
            swByteSet(AP_GSW(6), 6);
        }
        if (swByteGet(AP_GSW(6)) == 7) { // Excess Express Talking to Pennington
            swByteSet(AP_GSW(6), 10);
        }
        if (swByteGet(AP_GSW(6)) == 11) { // Excess Express Agreed to Help Bub the Bob-omb
            swByteSet(AP_GSW(6), 12);
        }
        if (swByteGet(AP_GSW(6)) == 15) { // Excess Express Agreed to Help the Conductor
            swByteSet(AP_GSW(6), 18);
        }
        if (swByteGet(AP_GSW(6)) == 23) { // Excess Express Talked to Pennington & Ratooey Businessman
            swByteSet(AP_GSW(6), 24);
        }
        if (swByteGet(AP_GSW(6)) == 26) { // Excess Express Examined Paper in Cabin 005
            swByteSet(AP_GSW(6), 27);
        }
        if (swByteGet(AP_GSW(20)) == 4) { // Riverside Station Seeing Smorgs
            swByteSet(AP_GSW(20), 5);
        }
        if (swByteGet(AP_GSW(6)) == 33) { // Excess Express Pre-Smorg
            swByteSet(AP_GSW(6), 35);
        }
        if (swByteGet(AP_GSW(6)) == 38) { // Poshley Heights Pre-Garnet Star
            swByteSet(AP_GSW(6), 40);
        }
        if (swByteGet(AP_GSW(7)) == 7) { // X-Naut Fortress Entry
            swByteSet(AP_GSW(7), 8);
        }
        if (swByteGet(AP_GSW(8)) == 5) { // Riddle Tower Intro
            swByteSet(AP_GSW(8), 6);
        }
        if (swByteGet(AP_GSW(8)) == 14) { // Palace of Shadow Pre-Grodus
            swByteSet(AP_GSW(8), 15);
        }
    }

    // The Pit with a checkpoint: its floor's map
    if (strcmp(_next_area, "tik") == 0 && strncmp(map, "jon", 3) == 0) {
        switch (swByteGet(1321)) {
            case 9:
            case 19:
            case 29:
            case 39:
                map = "jon_03";
                break;
            case 49:
            case 59:
            case 69:
                map = "jon_04";
                break;
            case 79:
            case 89:
                map = "jon_05";
                break;
            case 99:
                map = "jon_06";
                break;
            default: // 0: no checkpoint
                break;
        }
    }

    // The Great Tree: Punio follows
    if (strncmp(map, "mri", 3) == 0) {
        follower = partyGetPtr(PARTY_SLOT_FOLLOWER);
        if (follower) {
            if (follower->currentMemberId != PARTY_PUNIO) {
                ap_spawnPartnerOrFollower(PARTY_PUNIO);
            }
        } else {
            ap_spawnPartnerOrFollower(PARTY_PUNIO);
        }
    }

    if (strcmp(map, "rsh_01_a") == 0) {
        map = rshPhaseMap(map, "rsh_01_b", "rsh_01_c");
    } else if (strcmp(map, "rsh_02_a") == 0) {
        map = rshPhaseMap(map, "rsh_02_b", "rsh_02_c");
    } else if (strcmp(map, "rsh_03_a") == 0) {
        map = rshPhaseMap(map, "rsh_03_b", "rsh_03_c");
    } else if (strcmp(map, "rsh_04_a") == 0) {
        map = rshPhaseMap(map, "rsh_04_b", "rsh_04_c");
    } else if (strcmp(map, "aaa_00") == 0) {
        // Mario's house before the ending: Rogueport instead
        if (swByteGet(AP_GSW(8)) < 17) {
            *mapOut = "gor_01";
            *beroOut = bero;
            return TRUE;
        }
    } else if (strncmp(map, "rsh", 3) == 0) {
        // The train's second-ride entrances before the story gets there
        if (swByteGet(AP_GSW(6)) < 43) {
            if (bero && (strcmp(bero, "nidome") == 0 || strcmp(bero, "nidome_start") == 0)) {
                *mapOut = map;
                *beroOut = NULL;
                return TRUE;
            }
        }
    }

    if (settings->palaceSkip != 0) {
        if (strcmp(map, "las_00") == 0) {
            if (swByteGet(AP_GSW(8)) < 14) {
                swByteSet(AP_GSW(8), 14);
            }
            *mapOut = "las_27";
            *beroOut = "w_bero";
            return TRUE;
        } else if (strcmp(map, "las_25") == 0) {
            *mapOut = "tik_05";
            *beroOut = "n_bero";
            return TRUE;
        }
    }

    *mapOut = map;
    *beroOut = bero;
    return TRUE;
}

void ap_seq_GameInit(SequenceWork* wp) {
    // A map visit counts as Mario only
    if (marioGetPtr()->characterId == CHARACTER_MARIO) {
        ap_entrance_SetFirstVisit(_next_map);
    }
}

void ap_seq_BeforeLoad(void) {
    ap_save_block_ResetMap();
    ap_field_enemy_ResetMap();
}

void ap_seq_AfterLoad(void) {
    MessageWork* msg;

    // The mod's message tables 2 (mod.txt) and 3 (the seed's desc.txt) are in the default heap (msgLoad), so they're
    // loaded once and stay
    msg = msgGetWork();
    if (!msg->entries[2].length) {
        msgLoad("mod", 2);
    }
    if (!msg->entries[3].length) {
        msgLoad("desc", 3);
    }
}

void ap_seq_LogoMain(SequenceWork* work) {
#if VERSION == VERSION_JP
    // No Health and Safety screen, so the states differ: from the first logo's fade-out wait straight on
    if (work->state == 3) {
        work->state = 9;
    }
#else
    // From the Health and Safety fade-out wait straight to the demo's fade-out start
    if (work->state == 8) {
        work->state = 17;
    }
#endif
}

void ap_seq_OnModuleLinked(OSModuleInfo* newModule) {
    // The stat-scaling records point into the outgoing area REL: cleared before the area's _prolog registers its
    // setups (ap_apply_area_groups)
    ap_randomizer_ResetOriginalKindMap();
    ap_mirror_SyncCulling(newModule->id);
    ap_tracker_ClearPanelTints();
}
