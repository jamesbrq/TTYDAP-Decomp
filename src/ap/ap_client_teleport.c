// AP: the client's teleport, boss and test-battle requests (include/ap/client_teleport.h; ap/archive/PLAN-mod-port.md
// phase 4). Ported from TTYDAP rel/source/ClientTeleport.cpp.

#include "ap/client_teleport.h"
#include "ap/lowmem.h"
#include "ap/state.h"
#include "countdown.h"
#include "data/mapdata.h"
#include "driver/npcdrv.h"
#include "driver/seqdrv.h"
#include "driver/swdrv.h"
#include "evt/evt_cmd.h"
#include "evt/evt_npc.h"
#include "manager/evtmgr.h"
#include "mario/mariost.h"
#include "pmario_sound.h"
#include <string.h>

#define TELEPORT_MAGIC 0x54545750    // "TTWP"
#define BOSS_MAGIC 0x54544254        // "TTBT"
#define TEST_BATTLE_MAGIC 0x54544246 // "TTBF"
#define DIRTY_REASONS_GSW 1696       // bit 0x08: a debug action ran (as the client's debug commands)
#define BGM_OFF_FADE 513

// status: 0 idle, 1 requested, 2 started, 3 unknown room, 4 busy
typedef struct TeleportRequest {
    u32 magic;
    volatile u32 status;
    char room[32];
    char entrance[32];
} TeleportRequest;
AP_STATIC_ASSERT(teleport_box_size, sizeof(TeleportRequest) == 72);

// status: 0 idle, 1 requested, 2 started, 3 invalid boss, 4 busy, 5 boss randomizer off
typedef struct BossRequest {
    u32 magic;
    volatile u32 status;
    u32 enemy;     // the boss's unit id
    u32 encounter; // the boss encounter (loadout index) to fight it as
} BossRequest;
AP_STATIC_ASSERT(boss_box_size, sizeof(BossRequest) == 16);

// status: 0 idle, 1 start requested, 2 started, 3 no NPC with a battle, 4 busy, 5 over
typedef struct TestBattleRequest {
    u32 magic;
    volatile u32 status;
    volatile u32 endNext; // 1: end the next battle at its first turn check (then 0)
    char npc[32];         // "": the first NPC with a battle setup
    volatile u32 suppress; // 1: no battle may start (the test clears it around the ones it wants)
} TestBattleRequest;
AP_STATIC_ASSERT(test_battle_box_size, sizeof(TestBattleRequest) == 48);

// The boxes follow the received-item sender ring and must not overlap
AP_STATIC_ASSERT(teleport_box_after_ring, AP_TELEPORT_BOX_ADDR >= AP_SENDER_RING_ADDR + 0x100);
AP_STATIC_ASSERT(boss_box_after_teleport, AP_BOSS_BOX_ADDR >= AP_TELEPORT_BOX_ADDR + 72);
AP_STATIC_ASSERT(test_box_after_boss, AP_TEST_BATTLE_BOX_ADDR >= AP_BOSS_BOX_ADDR + 16);

#define teleportBox ((TeleportRequest*)AP_TELEPORT_BOX_ADDR)
#define bossBox ((BossRequest*)AP_BOSS_BOX_ADDR)
#define testBox ((TestBattleRequest*)AP_TEST_BATTLE_BOX_ADDR)

static const u8 bossIds[] = {
    0x79, 0x17, 0x06, 0x07, 0x14, 0x4C, 0x4F, 0x4D, 0xAB, 0x87, 0x84, 0x90,
    0x92, 0x94, 0x95, 0x22, 0x63, 0x5D, 0x6B, 0x08, 0x41, 0x40, 0x3F, 0x21,
};

typedef struct BossTarget {
    u32 encounter;
    const char* room;
    const char* entrance;
} BossTarget;
static const BossTarget bossTargets[] = {
    {1, "gon_11", NULL},
    {4, "hei_10", "w_bero"},
    {19, "tik_02", "w_bero_1"},
    {23, "win_00", "e_bero"},
    {15, "mri_01", "e_bero"},
    {21, "tou_03", "s_bero_1"},
    {20, "tou_03", "s_bero_1"},
    {5, "jin_00", "w_bero"},
    {7, "jin_04", "s_bero"},
    {6, "jin_04", "s_bero"},
    {17, "muj_12", "w_bero"},
    {16, "muj_00", "e_bero"},
    {18, "rsh_06_a", "w_bero"},
    {0, "aji_14", "w_bero"},
    {9, "las_09", "majyorin_evt"},
    {10, "las_26", "w_bero"},
    {12, "las_28", "w_bero"},
    {11, "las_28", "koopa_evt"},
    {13, "las_29", "sekai_yami2"},
    {14, "las_29", "starstone"},
    {8, "jon_06", "dokan_2"},
    {3, "gor_02", NULL}, // Gus: no scene starts him; his fight is the test battle request's (his NPC)
};
#define ARRAY_COUNT(a) ((s32)(sizeof(a) / sizeof((a)[0])))

static char battleNpc[32];
static char room[32];
static char entrance[32];

static USER_FUNC(testBattleOver) {
    (void)event;
    (void)isFirstCall;
    testBox->status = 5;
    return EVT_RETURN_DONE;
}

// the test battle: the NPC's own battle, through the game's evt_npc_battle_start
static EVT_BEGIN(testBattleEvt)
    CALL(evt_npc_battle_start, PTR(battleNpc))
    CALL(evt_npc_wait_battle_end)
    CALL(testBattleOver)
    RETURN
EVT_END()

/** The first NPC in the room with a battle setup (Update runs only in the field). */
static const char* firstBattleNpc(void) {
    NpcWork* work = npcGetWorkPtr();
    s32 i;

    for (i = 0; work->entries != NULL && i < work->total; i++) {
        NpcEntry* npc = &work->entries[i];
        if ((npc->flags & 1) && npc->battleInfo.groupSetup != NULL) { // in use, with a battle
            return npc->description;
        }
    }
    return NULL;
}

static BOOL is(const char* a, const char* b) {
    return strcmp(a, b) == 0;
}

/** Story flags a boss room needs for its boss scene to start (encounter 0: a plain teleport). */
static void prepareBossRoom(const char* r, u32 encounter) {
    s32 rule;
    s32 story;

    if (is(r, "jon_06") && encounter == 8) {
        swByteSet(1321, 99);
        swClear(5085); // replay the boss entrance
        swClear(5084); // the normal chest reward sequence
    } else if (is(r, "las_09") && encounter == 9) {
        swByteSet(1708, 8);
    } else if (is(r, "las_26") && encounter == 10) {
        swClear(6072);
    } else if (is(r, "las_28") && (encounter == 11 || encounter == 12)) {
        swByteSet(1708, encounter == 12 ? 14 : 15);
    } else if (is(r, "las_29") && (encounter == 13 || encounter == 14)) {
        swByteSet(1708, 16);
    } else if (is(r, "aji_14")) {
        swByteSet(1707, 15);
    } else if (is(r, "rsh_06_a") && encounter == 18) {
        swByteSet(1706, 35);
        swByteSet(1720, 0); // the train story, not postgame travel
    } else if (is(r, "muj_12") && encounter == 17) {
        swByteSet(1717, 9);
    } else if (is(r, "muj_00") && encounter == 16) {
        swByteSet(1717, 16);
        // the arrival cutscene would win over the ship fight
        if (swByteGet(1705) == 9) {
            swByteSet(1705, 10);
        }
    } else if (is(r, "jin_04") && (encounter == 6 || encounter == 7)) {
        swByteSet(1715, encounter == 7 ? 1 : 5);
    } else if (is(r, "jin_00") && encounter == 5) {
        swByteSet(1715, 3);
        swByteSet(1716, 2);
        swSet(6045);   // the steeple entrance puzzle done
        swSet(6046);   // the entrance key collected
        swSet(6047);   // the upper door unlocked
        swClear(2226); // the Boo swarm on
        swClear(2242); // the Atomic Boo reward not collected
    } else if (is(r, "tou_03") && (encounter == 20 || encounter == 21)) {
        swClear(2383); // skip the earlier championship confinement scene
        swClear(2389); // clear the previous match result
        swClear(2450); // keep the current partner for the fight
        if (encounter == 20) {
            swByteSet(1703, 19);
            swClear(2388);
        } else {
            swByteSet(1703, 12);
            swByteSet(501, 0);
            for (rule = 502; rule <= 504; ++rule) {
                swByteSet(rule, 0);
            }
            swSet(2388);
            swClear(2399); // replay Rawk Hawk's full entrance
            swClear(2400); // let the win event run again
            swSet(2455);
        }
    } else if (is(r, "win_00")) {
        swByteSet(1702, 13);
        swByteSet(1712, 1);
    } else if (is(r, "mri_01")) {
        swByteSet(1713, 9);
        // from the bomb escape state, not an expired timer or Bowser's intermission
        countDownEnd();
        swSet(2880);
        story = swByteGet(1703);
        if (story >= 25 && story <= 27) {
            swByteSet(1703, 24);
        }
    } else if (is(r, "hei_10")) {
        // hei_10_init_evt needs both stone pickups and unfinished chapter 1 for Gold Fuzzy's scene
        swSet(1774);
        swSet(1775);
        swByteSet(1701, 8);
    }
}

BOOL ap_client_teleport_TakeForcedBattleEnd(void) {
    if (testBox->magic != TEST_BATTLE_MAGIC || !testBox->endNext) {
        return FALSE;
    }
    testBox->endNext = 0;
    return TRUE;
}

BOOL ap_client_teleport_BattlesSuppressed(void) {
    return testBox->magic == TEST_BATTLE_MAGIC && testBox->suppress != 0;
}

void ap_client_teleport_Init(void) {
    memset(testBox, 0, sizeof(TestBattleRequest));
    testBox->magic = TEST_BATTLE_MAGIC;
    memset(bossBox, 0, sizeof(BossRequest));
    bossBox->magic = BOSS_MAGIC;
    bossBox->encounter = 1;
    memset(teleportBox, 0, sizeof(TeleportRequest));
    teleportBox->magic = TELEPORT_MAGIC;
}

static BOOL inField(void) {
    return seqGetSeq() == SEQ_GAME && seqGetNextSeq() == SEQ_GAME;
}

static void markDebugAction(void) {
    swByteSet(DIRTY_REASONS_GSW, swByteGet(DIRTY_REASONS_GSW) | 0x08);
}

static void updateTestBattle(void) {
    const char* name;

    if (!inField()) {
        testBox->status = 4;
        return;
    }
    name = testBox->npc[0] ? testBox->npc : firstBattleNpc();
    if (name == NULL || npcNameToPtr_NoAssert(name) == NULL) {
        testBox->status = 3;
        return;
    }
    memcpy(battleNpc, name, sizeof(battleNpc));
    battleNpc[31] = ' ';
    markDebugAction();
    testBox->status = 2;
    evtEntry(testBattleEvt, 0, 0);
}

static void updateBoss(void) {
    const BossTarget* target = NULL;
    ApState* state = ap_state();
    BOOL valid = FALSE;
    s32 i;

    for (i = 0; i < ARRAY_COUNT(bossIds); i++) {
        if (bossBox->enemy == bossIds[i]) {
            valid = TRUE;
        }
    }
    for (i = 0; i < ARRAY_COUNT(bossTargets); i++) {
        if (bossTargets[i].encounter == bossBox->encounter) {
            target = &bossTargets[i];
        }
    }
    if (!valid || target == NULL) {
        bossBox->status = 3;
    } else if (state == NULL || state->apSettings == NULL || !state->apSettings->bossRandomizer) {
        bossBox->status = 5;
    } else if (teleportBox->status == 1 || !inField()) {
        bossBox->status = 4;
    } else {
        ApEnemyLoadout* loadout = &state->bossLoadouts[bossBox->encounter];
        loadout->enemyCount = 1;
        for (i = 0; i < 5; ++i) {
            loadout->enemyIds[i] = i == 0 ? (u8)bossBox->enemy : 0;
            loadout->originalKinds[i] = NULL;
        }
        markDebugAction();
        // reload the area: it rebuilds the boss group and picks the dragon / non-dragon scene patches
        psndBGMOff(BGM_OFF_FADE);
        state->fastTraveling = TRUE;
        bossBox->status = 2;
        prepareBossRoom(target->room, target->encounter);
        // a scene left mid-way may have raised the system level, which keeps the next map's init event stopped
        // (and its map change waiting forever): a map change starts at level 0
        marioStSystemLevel(0);
        seqSetSeq(SEQ_MAP_CHANGE, target->room, target->entrance);
    }
}

/** The entrance for a room the client named without one: the boss rooms' usual doors. */
static const char* defaultEntrance(const char* r) {
    if (is(r, "tik_02")) {
        return "w_bero_1";
    }
    if (is(r, "hei_10")) {
        return "w_bero";
    }
    if (is(r, "win_00") || is(r, "mri_01")) {
        return "e_bero";
    }
    return NULL;
}

void ap_client_teleport_Update(void) {
    ApState* state;

    if (testBox->status == 1) {
        updateTestBattle();
        return;
    }
    if (bossBox->status == 1) {
        updateBoss();
        return;
    }
    if (teleportBox->status != 1) {
        return;
    }
    memcpy(room, teleportBox->room, sizeof(room));
    memcpy(entrance, teleportBox->entrance, sizeof(entrance));
    room[31] = '\0';
    entrance[31] = '\0';
    if (!room[0] || mapDataPtr(room) == NULL) {
        teleportBox->status = 3;
        return;
    }
    if (!inField()) {
        teleportBox->status = 4;
        return;
    }
    state = ap_state();
    markDebugAction();
    psndBGMOff(BGM_OFF_FADE);
    if (state != NULL) {
        state->fastTraveling = TRUE;
    }
    teleportBox->status = 2;
    if (!ap_client_teleport_BattlesSuppressed()) { // the memory test's room tour: rooms as they are
        prepareBossRoom(room, 0);
    }
    marioStSystemLevel(0); // as for the boss request: a map change starts at level 0
    seqSetSeq(SEQ_MAP_CHANGE, room, entrance[0] ? entrance : defaultEntrance(room));
}
