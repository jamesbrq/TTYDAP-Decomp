// AP: randomized field enemies (include/ap/field_enemy.h; ap/archive/PLAN-mod-port.md phase 5). Ported from TTYDAP
// rel/source/FieldEnemy.cpp (and FieldEnemyInit.h): its 8 hooks are now calls from evt_npc.c and npcdrv.c.

#include "ap/field_enemy.h"
#include "ap/area_api.h"
#include "ap/boss_preview.h"
#include "ap/state.h"
#include "battle/battle_unit.h"
#include "data/npc_data.h"
#include "driver/animdrv.h"
#include "driver/hitdrv.h"
#include "driver/npcdrv.h"
#include "driver/seqdrv.h"
#include "evt/evt_cmd.h"
#include "evt/evt_npc.h"
#include "evt/evt_snd.h"
#include "manager/evtmgr.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario_hit.h"
#include "seq/seq_mapchange.h"
#include "system.h"
#include <dolphin/os.h>
#include <string.h>

// the game's functions (evt_npc.c, npcdrv.c)
// evt_npc.c: the game's natives
s32 evt_npc_setup_vanilla(EventEntry* event, BOOL isFirstCall);
s32 evt_npc_set_tribe_vanilla(EventEntry* event, BOOL isFirstCall);
s32 evt_npc_slave_entry_vanilla(EventEntry* event, BOOL isFirstCall);
s32 evt_npc_set_anim_vanilla(EventEntry* event, BOOL isFirstCall);
void npcExecAllInitEvt_vanilla(void); // npcdrv.c: the game's npcExecAllInitEvt

#define NPC_IN_USE 1
#define NPC_RUNNING 2 // npcMain runs its regular event
#define AI_FIRST 3    // npc_ai_type_table entries of the native field AIs
#define AI_LAST 45
#define AI_PLANT 28   // Piranha Plants: their roaming is PlantRoam
#define MAX_RECORDS 64 // the field holds 36 NPCs (NPC_FIELD_MAX_COUNT): room for NPCs deleted and re-entered
#define MAX_GROUPS 150

// Init polling (TTYDAP FieldEnemyInit.h): native AI stays stopped until an init thread has completed with the
// parts it needs
typedef enum InitAction { INIT_WAIT, INIT_LAUNCH, INIT_RESTART, INIT_READY } InitAction;
typedef struct InitState {
    BOOL started;
    BOOL ready;
    u32 retryTicks;
} InitState;

static InitAction initPoll(InitState* state, BOOL hadThread, BOOL running, BOOL partsReady) {
    if (hadThread) {
        state->started = TRUE;
        state->ready = FALSE;
    }
    if (running) {
        return INIT_WAIT;
    }
    if (state->ready) {
        return INIT_READY;
    }
    if (state->started) {
        if (partsReady) {
            state->ready = TRUE;
            return INIT_READY;
        }
        state->started = FALSE;
        state->retryTicks = 30;
        return INIT_RESTART;
    }
    if (state->retryTicks) {
        --state->retryTicks;
        return INIT_WAIT;
    }
    return INIT_LAUNCH;
}

static void initLaunched(InitState* state, BOOL success) {
    state->ready = FALSE;
    state->started = success;
    state->retryTicks = success ? 0 : 30;
}

typedef struct Pending {
    NpcEntry* npc;
    NpcTribeInfo* tribe;
    BOOL applied;
    const NpcAiInfo* ai;
    s32 pose;
    BOOL replaceAi;
    const char* originalModel;
    InitState initialization;
    u32 initFailures;
} Pending;

// pending model loads belong to one setup operation; the active records are reset on map load, before any room
// NPC address can be reused
static Pending pending[MAX_RECORDS];
static Pending actors[MAX_RECORDS];
static s32 actorCount;
static BattleGroupSetup* groups[MAX_GROUPS];
static s32 groupCount;
static s32 pendingCount;
static EventEntry* owner;
static s32 ownerId;
static BOOL batchDeferred;

static f32 maxf(f32 a, f32 b) {
    return a > b ? a : b;
}

static s32 aiIndex(const NpcAiInfo* ai) {
    return ai - npc_ai_type_table;
}

static USER_FUNC(plantPause) {
    (void)isFirstCall;
    evtSetValue(event, event->args[0], 600 + irand(1600));
    return EVT_RETURN_DONE;
}

static USER_FUNC(plantDestination) {
    NpcEntry* npc = event->ownerNPC;
    f32 rx;
    f32 rz;
    f32 dx;
    f32 dz;

    (void)isFirstCall;
    if (npc == NULL) {
        return EVT_RETURN_DONE;
    }
    // inside the territory, with a small margin at its edges
    rx = maxf(0.0f, npc->territoryLoiter.x * 0.45f);
    rz = maxf(0.0f, npc->territoryLoiter.z * 0.45f);
    dx = ((f32)irand(2001) / 1000.0f - 1.0f) * rx;
    dz = ((f32)irand(2001) / 1000.0f - 1.0f) * rz;
    if (npc->territoryType == NPC_TERRITORY_TYPE_NOTHING) {
        dx = 0.0f;
        dz = 0.0f;
    }
    if (npc->territoryType == NPC_TERRITORY_TYPE_CIRCLE) {
        dx *= 0.7071f;
        dz *= 0.7071f;
    }
    evtSetFloat(event, event->args[0], npc->territoryBase.x + dx);
    evtSetFloat(event, event->args[1], npc->territoryBase.z + dz);
    return EVT_RETURN_DONE;
}

// the native plant's burrow/emerge poses, sounds and movement flags; the native detection and attack scripts
// interrupt it
static EVT_BEGIN(plantRoam)
    CALL(evt_npc_flag_onoff, 0, PTR("me"), 0x200000)
    CALL(plantPause, LW(0))
    WAIT_MS(LW(0))
    LOOP(0)
        CALL(plantDestination, LW(1), LW(2))
        CALL(evt_npc_get_position, PTR("me"), LW(3), LW(4), LW(5))
        CALL(evt_snd_sfxon_3d, PTR("SFX_FLD_ENM_PAKKUN_MOVE1"), LW(3), LW(4), LW(5), 0)
        CALL(evt_npc_set_anim, PTR("me"), PTR("PKF_E_2"))
        WAIT_FRAMES(10)
        CALL(evt_npc_flag_onoff, 1, PTR("me"), 0x20)
        CALL(evt_npc_move_position, PTR("me"), LW(1), LW(2), 200, 0, 4)
        CALL(evt_npc_get_position, PTR("me"), LW(3), LW(4), LW(5))
        CALL(evt_snd_sfxon_3d, PTR("SFX_FLD_ENM_PAKKUN_MOVE2"), LW(3), LW(4), LW(5), 0)
        CALL(evt_npc_set_anim, PTR("me"), PTR("PKF_E_1"))
        WAIT_FRAMES(10)
        CALL(evt_npc_flag_onoff, 0, PTR("me"), 0x20)
        CALL(evt_npc_set_anim, PTR("me"), PTR("PKF_S_1"))
        CALL(plantPause, LW(0))
        WAIT_MS(LW(0))
    END_LOOP
    RETURN
EVT_END()

// Unit id -> its field tribe and AI. Shared models need their own tribe records (winged/spiked Goombas); arena-only
// species without a roaming AI use their walking or flying family's, with their own tribe's animations and sounds.
typedef struct Species {
    u8 id;
    s16 tribe;
    s8 ai;
} Species;
static const Species species[] = {
    {0x01, 214, 4}, {0x02, 216, 6}, {0x03, 215, 5}, {0x04, 310, 40}, {0x05, 309, 40}, {0x0e, 242, 7},
    {0x0f, 243, 8}, {0x10, 248, 16}, {0x11, 223, 14}, {0x12, 238, 21}, {0x13, 258, 23}, {0x16, 36, 14},
    {0x18, 286, 29}, {0x19, 261, 28}, {0x1a, 264, 22}, {0x1b, 266, 27}, {0x1c, 271, 24}, {0x1d, 268, 25},
    {0x24, 214, 4}, {0x25, 246, 7}, {0x26, 247, 8}, {0x27, 233, 20}, {0x28, 280, 36}, {0x29, 287, 4},
    {0x2a, 288, 21}, {0x2b, 283, 4}, {0x2c, 274, 30}, {0x2d, 275, 30}, {0x2e, 230, 11}, {0x2f, 282, 7},
    {0x30, 291, 8}, {0x31, 314, 42}, {0x33, 315, 42}, {0x35, 316, 42}, {0x37, 308, 4}, {0x38, 292, 43},
    {0x39, 294, 43}, {0x3a, 293, 43}, {0x3b, 306, 44}, {0x3c, 307, 45}, {0x42, 217, 4}, {0x43, 219, 6},
    {0x44, 218, 5}, {0x45, 252, 34}, {0x46, 253, 34}, {0x47, 236, 22}, {0x48, 225, 9}, {0x49, 226, 11},
    {0x4a, 239, 32}, {0x4b, 146, 33}, {0x54, 159, 36}, {0x55, 302, 36}, {0x56, 249, 16}, {0x57, 250, 16},
    {0x58, 262, 28}, {0x59, 228, 13},
    {0x5a, 254, 4}, // the launcher model with walking AI: never field projectiles
    {0x5b, 255, 6}, {0x5c, 304, 37}, {0x67, 284, 29}, {0x68, 234, 20}, {0x69, 227, 13}, {0x6a, 147, 33},
    {0x70, 285, 29}, {0x71, 263, 28}, {0x72, 235, 22}, {0x73, 269, 25}, {0x75, 270, 25}, {0x77, 273, 39},
    {0x78, 272, 24}, {0x7b, 240, 32}, {0x7c, 303, 36},
    {0x7d, 256, 4}, // the golden launcher: the same safe fallback
    {0x7e, 257, 6}, {0x7f, 301, 44}, {0x80, 296, 38}, {0x82, 196, 15}, {0x83, 197, 15}, {0x99, 220, 4},
    {0x9a, 222, 6}, {0x9b, 221, 5}, {0x9c, 244, 7}, {0x9d, 245, 8}, {0x9e, 275, 30}, {0x9f, 281, 36},
    {0xa1, 295, 38}, {0xa2, 260, 28}, {0xa3, 311, 40}, {0xa4, 267, 27}, {0xa5, 259, 23}, {0xa6, 265, 29},
    {0xa7, 241, 32}, {0xa8, 305, 37}, {0xa9, 297, 38},
};
#define SPECIES_COUNT ((s32)(sizeof(species) / sizeof(species[0])))

static const Species* findSpecies(s32 id) {
    s32 i;

    for (i = 0; i < SPECIES_COUNT; i++) {
        if (species[i].id == id) {
            return &species[i];
        }
    }
    return NULL;
}

static Pending* actorOf(NpcEntry* npc) {
    s32 i;

    if (npc == NULL) {
        return NULL;
    }
    if (npc->master != NULL) {
        npc = npc->master;
    }
    for (i = 0; i < actorCount; i++) {
        if (actors[i].npc == npc && (npc->flags & NPC_IN_USE) && npc->tribe == actors[i].tribe &&
            npc->poseId == actors[i].pose) {
            return &actors[i];
        }
    }
    return NULL;
}

static NpcEntry* argumentNpc(EventEntry* event) {
    const char* name = (const char*)evtGetValue(event, event->args[0]);

    return evtNpcNameToPtr_NoAssert(event, name);
}

static void stopNpc(NpcEntry* npc) {
    if (npc->initEvtId) {
        evtDeleteID(npc->initEvtId);
    }
    if (npc->regularEvtId) {
        evtDeleteID(npc->regularEvtId);
    }
    npc->initEvtId = npc->regularEvtId = 0;
}

static BOOL hasNativeFieldAi(NpcEntry* npc) {
    s32 i;

    for (i = AI_FIRST; i <= AI_LAST; i++) {
        if (npc->moveEvent != NULL && npc->moveEvent == npc_ai_type_table[i].moveEvent &&
            (npc->initEvent == NULL || npc->initEvent == npc_ai_type_table[i].initEvent)) {
            return TRUE;
        }
    }
    return FALSE;
}

/** An enemy (not a friendly NPC: battle setups can be set on those too), by its original tribe. */
static BOOL isEncounterEnemy(NpcEntry* npc) {
    s32 i;

    if (actorOf(npc) != NULL) {
        return TRUE;
    }
    for (i = 0; i < SPECIES_COUNT; i++) {
        s16 tribe = species[i].tribe;
        if (npc->tribe != &npcTribe[tribe]) {
            continue;
        }
        // tribes shared with non-combat characters and scenes
        if (tribe == 36 || tribe == 146 || tribe == 147 || tribe == 159) {
            return hasNativeFieldAi(npc);
        }
        return TRUE;
    }
    // the Monochrome Cleft has its own tribe (the randomized replacement uses the grey Cleft's)
    if (npc->tribe == &npcTribe[237]) {
        return hasNativeFieldAi(npc);
    }
    // the native Magikoopas' ground and air tribes
    for (i = 312; i <= 321; i++) {
        if (npc->tribe == &npcTribe[i]) {
            return hasNativeFieldAi(npc);
        }
    }
    return FALSE;
}

extern EvtWord ap_field_enemy_regularEvent[];

/**
 * Installs (on) or holds back (off) the new AI's find, lost and return events. npcMain raises the find interrupt
 * while the move event runs, and ours waits in regularParameters until the species' parts exist: a Wizzerd that
 * saw Mario before its limbs were made ran mahoon_find_event, whose evt_npc_set_ry on slave_0 wrote through NULL
 * (pit floor 1, EU). So species with parts get these only once ensureInitialized finds them.
 */
static void armInterrupts(NpcEntry* npc, const NpcAiInfo* ai, BOOL on) {
    npc->findEvent = on ? ai->findEvent : NULL;
    npc->lostEvent = on ? ai->lostEvent : NULL;
    npc->returnEvent = on ? ai->returnEvent : NULL;
}

/** The find, lost and return events are the AI's, or held back by armInterrupts (native setup didn't replace them). */
static BOOL interruptsOurs(const NpcEntry* npc, const NpcAiInfo* ai) {
    if (npc->findEvent == NULL && npc->lostEvent == NULL && npc->returnEvent == NULL) {
        return TRUE;
    }
    return npc->findEvent == ai->findEvent && npc->lostEvent == ai->lostEvent && npc->returnEvent == ai->returnEvent;
}

static void captureNpc(NpcEntry* npc) {
    BattleGroupSetup* group;
    BattleUnitKind* kind;
    const Species* sp;
    NpcTribeInfo* tribe;
    const NpcAiInfo* ai;
    Pending* actor;
    Pending* p;
    BOOL registered = FALSE;
    BOOL replaceAi;
    s32 i;

    if (npc == NULL || npc->tribe == NULL || npc->tribe->modelName == NULL || npc->master != NULL ||
        pendingCount >= MAX_RECORDS) {
        return;
    }
    // gon_03's hidden Karon1 supplies c_karon_g_h to the crowd renderer: its battle id 0 makes it look like an
    // encounter, and releasing its pose would hide every falling Bones of the horde
    if (strcmp(_next_map, "gon_03") == 0 && npc == npcNameToPtr_NoAssert("\x83\x4a\x83\x8d\x83\x93" "1")) {
        return;
    }
    // las_05: the hidden Dry Bones (カロン) supplies c_karon_h to the crowd renderer of the bone swarm, and Dark Bones
    // (黒カロン) is a scripted pile with KRN_ poses and no field AI; both have battle id 0, which is the room's own
    // Dark Bones formation, so they look like encounters (the battle itself stays randomized)
    if (strcmp(_next_map, "las_05") == 0 &&
        (npc == npcNameToPtr_NoAssert("\x83\x4a\x83\x8d\x83\x93") ||
         npc == npcNameToPtr_NoAssert("\x8d\x95\x83\x4a\x83\x8d\x83\x93"))) {
        return;
    }
    if (ap_boss_preview_IsBossSceneNpc(npc) || !isEncounterEnemy(npc)) {
        return;
    }
    group = npc->battleInfo.groupSetup;
    // the tower puzzle tells its defeat order by Bones species (the groups, from las while it is loaded)
    if (group != NULL && (group == ap_las17_groups[0] || group == ap_las17_groups[1] ||
                          group == ap_las17_groups[2] || group == ap_las17_groups[3])) {
        return;
    }
    for (i = 0; i < groupCount; i++) {
        if (groups[i] == group) {
            registered = TRUE;
        }
    }
    if (!registered || group->enemyData == NULL || group->numEnemies < 1) {
        return;
    }
    kind = group->enemyData[0].unitKindParams;
    sp = kind != NULL ? findSpecies(kind->unitType) : NULL;
    if (sp == NULL) {
        return;
    }
    tribe = &npcTribe[sp->tribe];
    ai = &npc_ai_type_table[sp->ai];
    actor = actorOf(npc);
    // native setup replaces the event pointers even when the tribe hook kept the randomized model: a matching
    // model alone doesn't mean its AI survived
    replaceAi = (actor != NULL && actor->replaceAi) || hasNativeFieldAi(npc);
    if (actor != NULL && actor->tribe == tribe && actor->ai == ai &&
        (!replaceAi || (npc->moveEvent == ap_field_enemy_regularEvent && npc->initEvent == ai->initEvent &&
                        interruptsOurs(npc, ai) && npc->blowEvent == ai->blowEvent))) {
        return;
    }
    for (i = 0; i < pendingCount; i++) {
        if (pending[i].npc == npc) {
            return;
        }
    }
    // a battle alone doesn't start field AI: room scripts install it later for sleeping guards, ambushes and
    // puzzle encounters
    if (replaceAi) {
        // npcMain mustn't restart movement while the model loads and the new init leaves no native parts
        npc->flags &= ~NPC_RUNNING;
        stopNpc(npc);
        // the old species' extra parts go before the new ones are made
        for (i = 0; i < 4; ++i) {
            NpcEntry* slave = npc->slaves[i];
            if (slave != NULL) {
                stopNpc(slave);
                npcDelete(slave);
                npc->slaves[i] = NULL;
            }
        }
        memset(npc->unitWork, 0, sizeof(npc->unitWork));
    }
    p = &pending[pendingCount++];
    memset(p, 0, sizeof(*p));
    p->npc = npc;
    p->tribe = tribe;
    p->ai = ai;
    p->pose = npc->poseId;
    p->replaceAi = replaceAi;
    p->originalModel = npc->tribe->modelName;
}

/** Parts the native init scripts make before roaming (bones, roots, spells, weapons are as needed as bodies). */
static u32 requiredParts(const Pending* actor) {
    s32 index = aiIndex(actor->ai);

    if (index == 15 || index == 25 || index == 26 || index == 28 || index == 39 || index == 41 || index == 42 ||
        index == 43) {
        return 1;
    }
    if (index == 38 || index == 44) {
        return 15; // the Wizzerd's limbs, the Chain Chomp's chain and stake
    }
    return 0;
}

static u32 presentParts(NpcEntry* npc) {
    u32 mask = 0;
    u32 i;

    for (i = 0; i < 4; ++i) {
        NpcEntry* part = npc->slaves[i];
        if (part != NULL && (part->flags & NPC_IN_USE) && part->master == npc) {
            mask |= 1u << i;
        }
    }
    return mask;
}

static void initDiagnostic(const Pending* actor, const char* reason) {
    const NpcEntry* npc = actor->npc;
    EventWork* events = evtGetWork();
    s32 activeCount = 0;
    s32 i;

    if (events != NULL && events->entries != NULL) {
        for (i = 0; i < events->count; ++i) {
            if (events->entries[i].flags & 1) {
                ++activeCount;
            }
        }
    }
    OSReport("FIELD INIT %s map=%s npc=%.31s old=%s new=%s ai=%d init=%u regular=%u required=%x present=%x "
             "failures=%u events=%d/%d\n",
             reason, _next_map, npc->description, actor->originalModel, actor->tribe->modelName, aiIndex(actor->ai),
             npc->initEvtId, npc->regularEvtId, requiredParts(actor), presentParts(actor->npc), actor->initFailures,
             activeCount, events != NULL ? events->count : 0);
}

static void discardParts(NpcEntry* npc) {
    s32 i;

    for (i = 0; i < 4; ++i) {
        NpcEntry* part = npc->slaves[i];
        npc->slaves[i] = NULL;
        if (part != NULL && (part->flags & NPC_IN_USE) && part->master == npc) {
            stopNpc(part);
            npcDelete(part);
        }
    }
}

static BOOL powerOfTwo(u32 n) {
    return (n & (n - 1)) == 0;
}

static BOOL ensureInitialized(Pending* actor) {
    NpcEntry* npc;
    BOOL running;
    u32 required;
    InitAction action;

    if (actor == NULL || !actor->replaceAi) {
        return actor != NULL;
    }
    npc = actor->npc;
    if (actor->initialization.ready && !npc->initEvtId) {
        return TRUE;
    }
    running = npc->initEvtId && evtCheckID(npc->initEvtId);
    required = requiredParts(actor);
    action = initPoll(&actor->initialization, npc->initEvtId != 0, running,
                      (presentParts(npc) & required) == required);
    if (action == INIT_READY) {
        npc->initEvtId = 0;
        npc->flags |= NPC_RUNNING;
        armInterrupts(npc, actor->ai, TRUE);
        return TRUE;
    }
    npc->flags &= ~NPC_RUNNING;
    if (action == INIT_RESTART) {
        ++actor->initFailures;
        if (powerOfTwo(actor->initFailures)) {
            initDiagnostic(actor, "missing-parts-retry");
        }
        npc->initEvtId = 0;
        discardParts(npc);
    } else if (action == INIT_LAUNCH) {
        EventEntry* event = evtEntry(actor->ai->initEvent, 0, 0);
        initLaunched(&actor->initialization, event != NULL);
        if (event != NULL) {
            event->wNpcEventType = 0;
            event->ownerNPC = npc;
            npc->initEvtId = event->eventId;
            if (required && (!actor->initFailures || powerOfTwo(actor->initFailures))) {
                initDiagnostic(actor, "started");
            }
        } else {
            ++actor->initFailures;
            if (powerOfTwo(actor->initFailures)) {
                initDiagnostic(actor, "event-allocation-retry");
            }
        }
    }
    return FALSE;
}

static USER_FUNC(regularParameters) {
    Pending* actor = actorOf(event->ownerNPC);
    EvtWord* regular;

    (void)isFirstCall;
    if (actor != NULL && actor->replaceAi) {
        // native regular-event restarts that bypass room setup too
        if (actor->initialization.ready &&
            (presentParts(actor->npc) & requiredParts(actor)) != requiredParts(actor)) {
            actor->initialization.ready = FALSE;
            armInterrupts(actor->npc, actor->ai, FALSE);
        }
        if (!ensureInitialized(actor)) {
            return EVT_RETURN_BLOCK;
        }
    }
    regular = actor != NULL ? actor->ai->moveEvent : NULL;
    if (actor != NULL && actor->ai == &npc_ai_type_table[AI_PLANT]) {
        regular = plantRoam;
    }
    evtSetValue(event, event->args[0], (EvtWord)regular);
    evtSetValue(event, event->args[1], irand(900));
    return EVT_RETURN_DONE;
}

// a replaced enemy's regular event: its new AI's, once its init is done, after a random start delay
EVT_BEGIN(ap_field_enemy_regularEvent)
    CALL(regularParameters, LW(14), LW(15))
    WAIT_MS(LW(15))
    IF_INT_NOT_EQUAL(LW(14), 0)
        CALL_CHILD(LW(14))
    END_IF
    RETURN
EVT_END()

/** On the floor below (hovering species at their height). */
static void placeNpc(NpcEntry* npc, const NpcAiInfo* ai, f32 tribeHeight) {
    HitCheckQuery query;
    s32 index = aiIndex(ai);
    f32 hover = 0.0f;
    f32 delta;

    memset(&query, 0, sizeof(query));
    query.targetPos = npc->position;
    query.targetPos.y += 30.0f;
    query.targetDir.y = -1.0f;
    query.targetDistance = 600.0f;
    if (hitCheckVecFilter(&query, chkfilterVec) == NULL || query.hitNormal.y <= 0.5f) {
        return;
    }
    if (index == 6 || index == 8 || index == 13 || index == 25 || index == 29 || index == 32 || index == 33) {
        hover = 40.0f;
    }
    if (index == 27) {
        hover = 120.0f;
    }
    delta = query.hitPos.y + hover - npc->position.y;
    npc->position.y += delta;
    npc->prevPosition = npc->position;
    npc->territoryBase.y += delta;
    if (index == 27) {
        // the Pider AI reads loiter.z as its thread's descent: down to the floor found
        f32 verticalRange = hover + tribeHeight;
        npc->territoryLoiter.z = hover;
        // hanging puts it above the old species' vertical search bounds: Mario at floor level is in range
        npc->territoryLoiter.y = maxf(npc->territoryLoiter.y, verticalRange);
        npc->territoryHoming.y = maxf(npc->territoryHoming.y, verticalRange);
        // a hanging enemy attacks below its home, not along a walking direction: all sides, the same radius
        npc->searchAngle = 360.0f;
    }
}

static void capture(EventEntry* event) {
    const NpcSetupInfo* setup;

    pendingCount = 0;
    owner = event;
    ownerId = event->eventId;
    for (setup = (const NpcSetupInfo*)evtGetValue(event, event->args[0]); setup != NULL && setup->name != NULL;
         ++setup) {
        captureNpc(npcNameToPtr_NoAssert(setup->name));
    }
}

static void storeActor(const Pending* p) {
    s32 j;

    for (j = 0; j < actorCount; j++) {
        if (actors[j].npc == p->npc) {
            actors[j] = *p;
            return;
        }
    }
    for (j = 0; j < actorCount; j++) {
        if (actors[j].npc == NULL) {
            actors[j] = *p;
            return;
        }
    }
    if (actorCount < MAX_RECORDS) {
        actors[actorCount++] = *p;
    }
}

/** The pending NPCs' new tribes, once their models are loaded (startInit: and their AI inits). */
static BOOL prepare(BOOL startInit) {
    BOOL ready = TRUE;
    s32 i;
    s32 j;

    for (i = 0; i < pendingCount; i++) {
        Pending* p = &pending[i];
        NpcEntry* npc = p->npc;
        const NpcAiInfo* ai = p->ai;
        NpcTribeInfo* tribe = p->tribe;
        s32 pose;

        if (npc == NULL || !(npc->flags & NPC_IN_USE) || npc->poseId != p->pose) {
            continue;
        }
        if (p->applied) {
            if (startInit && p->replaceAi && !ensureInitialized(actorOf(npc))) {
                ready = FALSE;
            }
            continue;
        }
        if (!animGroupBaseAsync(tribe->modelName, 0, NULL)) {
            ready = FALSE;
            continue;
        }
        pose = animPoseEntry(tribe->modelName, 0);
        if (pose < 0) {
            ready = FALSE;
            continue;
        }
        if (p->replaceAi) {
            placeNpc(npc, ai, tribe->height);
            npc->flags &= ~(0x10000000u | 0x04000000u | 0x02000000u | 0x08000000u | 0x20000u | 0x400u);
            // both setup paths wait for the new init event to finish
            npc->flags &= ~NPC_RUNNING;
        }
        animPoseRelease(npc->poseId);
        npc->poseId = pose;
        p->pose = pose;
        // as npcEntry: field poses face as paper, so turning doesn't rotate the sprite as a battle model
        animPosePeraOn(pose);
        animPoseSetMaterialLightFlagOn(pose, 2);
        // rotation.y (movement, facing) stays; the old species' rig offsets don't
        npc->rotation.x = npc->rotation.y = npc->rotation.z = 0.0f;
        npc->rotationOffset.x = npc->rotationOffset.y = npc->rotationOffset.z = 0.0f;
        npc->tribe = tribe;
        npc->width = tribe->width;
        npc->height = tribe->height;
        strcpy(npc->stayAnim, tribe->stayAnim);
        strcpy(npc->talkAnim, tribe->talkAnim);
        strcpy(npc->currentAnim, tribe->initialAnim);
        animPoseSetAnim(pose, npc->currentAnim, TRUE);
        animPoseSetLocalTime(pose, (f32)irand(30));
        npc->footstepSfxA = tribe->footstepSfxA;
        npc->footstepSfxB = tribe->footstepSfxB;
        npc->jumpSfx = tribe->jumpSfx;
        npc->landSfx = tribe->landSfx;
        npc->footstepStride = tribe->footstepStride;
        npc->footstepToggle = 1;
        npc->footstepAccum = 0.0f;
        if (p->replaceAi) {
            // native dead scripts can need species-only parts: ordinary native AI death is replaced, room-specific
            // callbacks stay
            for (j = AI_FIRST; j <= AI_LAST; j++) {
                if (npc->deadEvent == npc_ai_type_table[j].deadEvent) {
                    npc->deadEvent = ai->deadEvent;
                    break;
                }
            }
            npc->moveEvent = ap_field_enemy_regularEvent;
            // species with parts get find/lost/return once ensureInitialized sees the parts (armInterrupts)
            armInterrupts(npc, ai, requiredParts(p) == 0);
            npc->blowEvent = ai->blowEvent;
            // the room's talk scripts and territory and search ranges stay
            npc->initEvent = ai->initEvent;
        }
        storeActor(p);
        p->applied = TRUE;
        if (startInit && p->replaceAi && !ensureInitialized(actorOf(npc))) {
            ready = FALSE;
        }
    }
    return ready;
}

static void forget(NpcEntry* npc) {
    s32 i;

    for (i = 0; i < actorCount; i++) {
        if (actors[i].npc == npc) {
            actors[i].npc = NULL;
        }
    }
    for (i = 0; i < pendingCount; i++) {
        if (pending[i].npc == npc) {
            pending[i].npc = NULL;
        }
    }
}

void ap_field_enemy_Delete(NpcEntry* npc) {
    forget(npc);
}

void ap_field_enemy_DeleteGroup(NpcEntry* npc) {
    if (npc != NULL) {
        forget(npc->master != NULL ? npc->master : npc);
    }
}

/** Runs a native with replaced arguments, putting the script's back. */
static s32 callWithArgs(EventEntry* event, BOOL isFirstCall, s32 (*native)(EventEntry*, BOOL), EvtWord* args) {
    EvtWord* original = event->args;
    s32 result;

    event->args = args;
    result = native(event, isFirstCall);
    event->args = original;
    return result;
}

s32 ap_field_enemy_SetTribe(EventEntry* event, BOOL isFirstCall) {
    Pending* actor = actorOf(argumentNpc(event));
    EvtWord args[2];

    if (actor == NULL) {
        return evt_npc_set_tribe_vanilla(event, isFirstCall);
    }
    // a replaced enemy keeps its new tribe
    args[0] = event->args[0];
    args[1] = (EvtWord)actor->tribe->nameJp;
    return callWithArgs(event, isFirstCall, evt_npc_set_tribe_vanilla, args);
}

s32 ap_field_enemy_SlaveEntry(EventEntry* event, BOOL isFirstCall) {
    Pending* actor = actorOf(argumentNpc(event));
    EvtWord args[5];
    s32 ai;

    if (actor == NULL) {
        return evt_npc_slave_entry_vanilla(event, isFirstCall);
    }
    ai = aiIndex(actor->ai);
    if (ai != 25 && ai != 26 && ai != 28 && ai != 38 && ai != 39 && ai != 41 && ai != 42 && ai != 44) {
        return evt_npc_slave_entry_vanilla(event, isFirstCall);
    }
    // the native AIs' slaves are the root, shield, spell, chain or other parts of the same model: they keep the
    // chosen palette and species
    memcpy(args, event->args, sizeof(args));
    args[2] = (EvtWord)actor->tribe->modelName;
    return callWithArgs(event, isFirstCall, evt_npc_slave_entry_vanilla, args);
}

s32 ap_field_enemy_SetAnim(EventEntry* event, BOOL isFirstCall) {
    Pending* actor = actorOf(argumentNpc(event));

    if (actor != NULL) {
        const char* anim = (const char*)evtGetValue(event, event->args[1]);
        const char* initial = actor->tribe->initialAnim;
        // the coloured Magikoopas' AI spells name the base model's KMK poses
        if (anim != NULL && initial != NULL && strncmp(anim, "KMK_", 4) == 0 &&
            (strncmp(initial, "KMR_", 4) == 0 || strncmp(initial, "KMW_", 4) == 0 ||
             strncmp(initial, "KMG_", 4) == 0)) {
            char replacement[32];
            EvtWord args[2];
            strncpy(replacement, anim, sizeof(replacement));
            replacement[31] = '\0';
            memcpy(replacement, initial, 3);
            args[0] = event->args[0];
            args[1] = (EvtWord)replacement;
            return callWithArgs(event, isFirstCall, evt_npc_set_anim_vanilla, args);
        }
    }
    return evt_npc_set_anim_vanilla(event, isFirstCall);
}

s32 ap_field_enemy_NpcSetup(EventEntry* event, BOOL isFirstCall) {
    s32 result;

    if (groupCount == 0) {
        return evt_npc_setup_vanilla(event, isFirstCall);
    }
    // a waiting call can come with isFirstCall FALSE before it has entered the native setup: one owner of the
    // shared batch at a time
    if (owner != event || ownerId != event->eventId) {
        if (owner != NULL && evtCheckID(ownerId)) {
            return EVT_RETURN_BLOCK;
        }
        result = evt_npc_setup_vanilla(event, TRUE);
        if (result != EVT_RETURN_BLOCK) {
            return result;
        }
        capture(event);
    }
    if (!prepare(TRUE)) {
        return EVT_RETURN_BLOCK;
    }
    result = evt_npc_setup_vanilla(event, FALSE);
    if (result == EVT_RETURN_DONE) {
        owner = NULL;
        ownerId = 0;
        pendingCount = 0;
    }
    return result;
}

/**
 * npcExecAllInitEvt restarts every NPC's init event, and a replaced actor's is its new AI's, which the setup's
 * prepare may already have run. A second run makes the parts again: evt_npc_slave_entry's npcEntry makes a new
 * "<name>_s0" but looks the name up and sets up the first, so the new NPC stayed tribe-less, visible and solid at
 * the origin (the "lifeless copy"). The init goes to the native pass: the earlier run's parts and state dropped and
 * the init marked started (the native pass runs it next, and npcWaitAllInitEvtEnd clears initEvtId when it ends;
 * unmarked, ensureInitialized would see "never started" and run it again after the native one: database NPCs such
 * as tik_01's never had a randomizer run, which is how the copy survived the first fix). The poll then follows the
 * native thread while initEvtId is set and takes the parts it made once it's gone.
 */
static void handInitToNative(void) {
    s32 i;

    for (i = 0; i < actorCount; i++) {
        Pending* actor = &actors[i];
        NpcEntry* npc = actor->npc;
        if (npc == NULL || !actor->replaceAi || !(npc->flags & NPC_IN_USE) || npc->tribe != actor->tribe ||
            npc->poseId != actor->pose || npc->initEvent != actor->ai->initEvent) {
            continue;
        }
        if (npc->initEvtId) {
            evtDeleteID(npc->initEvtId);
        }
        npc->initEvtId = 0;
        if (actor->initialization.started || actor->initialization.ready) {
            discardParts(npc);
        }
        memset(&actor->initialization, 0, sizeof(actor->initialization));
        actor->initialization.started = TRUE;
        npc->flags &= ~NPC_RUNNING;
    }
}

void ap_field_enemy_ExecAllInitEvt(void) {
    pendingCount = 0;
    owner = NULL;
    ownerId = 0;
    batchDeferred = FALSE;
    if (groupCount != 0) {
        NpcWork* work = npcGetWorkPtr();
        s32 i;
        if (work != NULL && work->entries != NULL) {
            for (i = 0; i < work->total; ++i) {
                if (work->entries[i].flags & NPC_IN_USE) {
                    captureNpc(&work->entries[i]);
                }
            }
        }
        if (!prepare(FALSE)) {
            batchDeferred = TRUE;
            return;
        }
        handInitToNative();
    }
    npcExecAllInitEvt_vanilla();
}

BOOL ap_field_enemy_WaitAllInitEvtEnd(void) {
    if (batchDeferred) {
        if (!prepare(FALSE)) {
            return FALSE;
        }
        batchDeferred = FALSE;
        pendingCount = 0;
        handInitToNative();
        npcExecAllInitEvt_vanilla();
    }
    return TRUE;
}

void ap_field_enemy_ResetMap(void) {
    pendingCount = actorCount = 0;
    owner = NULL;
    ownerId = 0;
    batchDeferred = FALSE;
}

void ap_field_enemy_ResetGroups(void) {
    ap_field_enemy_ResetMap();
    groupCount = 0;
}

void ap_field_enemy_RegisterGroup(BattleGroupSetup* group) {
    s32 i;

    for (i = 0; i < groupCount; i++) {
        if (groups[i] == group) {
            return;
        }
    }
    if (group != NULL && groupCount < MAX_GROUPS) {
        groups[groupCount++] = group;
    }
}

void ap_field_enemy_PlaceScriptedSpawn(NpcEntry* npc) {
    // set_position / set_home_position after the setup put back the old species' spawn height (and a fixed home
    // for its fliers)
    Pending* actor = actorOf(npc);

    if (actor == NULL || !actor->replaceAi) {
        return;
    }
    placeNpc(npc, actor->ai, actor->tribe->height);
    npc->territoryBase.y = npc->position.y;
}

void ap_field_enemy_Update(void) {
    NpcWork* work;
    s32 i;

    // enemies made by events may get their battle after the setup
    if (owner != NULL && !evtCheckID(ownerId)) {
        owner = NULL;
        ownerId = 0;
        pendingCount = 0;
    }
    if (seqGetSeq() != SEQ_GAME || owner != NULL || batchDeferred || !groupCount) {
        return;
    }
    work = npcGetWorkPtr();
    if (work == NULL || work->entries == NULL) {
        return;
    }
    for (i = 0; i < actorCount; i++) {
        NpcEntry* npc = actors[i].npc;
        if (actors[i].replaceAi && !actors[i].initialization.ready && npc != NULL && (npc->flags & NPC_IN_USE) &&
            npc->tribe == actors[i].tribe && npc->poseId == actors[i].pose) {
            ensureInitialized(&actors[i]);
        }
    }
    for (i = 0; i < work->total; ++i) {
        NpcEntry* npc = &work->entries[i];
        if ((npc->flags & (NPC_IN_USE | NPC_RUNNING)) == (NPC_IN_USE | NPC_RUNNING) && !npc->initEvtId) {
            captureNpc(npc);
        }
    }
    if (prepare(TRUE)) {
        pendingCount = 0;
    }
}
