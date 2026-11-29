// AP: the enemy and boss randomizers' rewrite of an area's battle groups (include/ap/randomizer.h;
// ap/archive/PLAN-mod-port.md phase 8b). Ported from TTYDAP rel/source/OWR.cpp (ResetOriginalKindMap, ReserveAreaTables,
// RegisterOriginalKind, ApplyEnemyGroup(s), ApplyBossGroups, GetFieldBattleLevel; the Crump party and the swapped
// boss stages of OWR.cpp / OWR.h).

#include "ap/randomizer.h"
#include "ap/field_enemy.h"
#include "ap/scaling.h"
#include "ap/state.h"
#include "ap/unit_packs.h"
#include "ap/unit_stats.h"
#include "battle/battle_stage.h"
#include "battle/battle_stage_object.h"
#include "battle/battle_unit.h"
#include "driver/npcdrv.h"
#include "mario/mariost.h"
#include "memory.h"
#include <dolphin/os/OSModule.h>
#include <stddef.h>

// battle_stage.c (AP_MOD): forgets the arena big-screen work
void ap_BattleStageClearScreenWork(void);

#define SLOTS 5 // units per battle group

// The Glitz Pit's stage for the Champion (Rawk Hawk) and Crump's X-Naut stage, for bosses that fight elsewhere
static const char* const champStageGlobalDir = "bti_01";
static const char* const champStageCurrentDir = "stg_03_0";
static BattleStageObjectData champStageProps[] = {
    {"gamen", 2, 0, {0.0f, 0.0f, -50.0f}, 0, 60, {0, 0}},
    {"etc", 2, 0, {0.0f, 0.0f, -54.0f}, 10, 50, {0, 0}},
    {"side__L", 2, 0, {-137.0f, 0.0f, -40.0f}, 20, 40, {0, 0}},
    {"side__R", 2, 0, {137.0f, 0.0f, -40.0f}, 30, 30, {0, 0}},
    {"B", 2, 2, {0.0f, 0.0f, 0.0f}, 0, 60, {0, 0}},
    {"C", 2, 3, {0.0f, 0.0f, 0.0f}, 0, 60, {0, 0}},
    {"if_wire", 5, 6, {0.0f, 130.0f, 0.0f}, 0, 0, {0, 0}},
    {"if_body", 5, 6, {0.0f, 130.0f, 0.0f}, 0, 0, {0, 0}},
};
#define CHAMP_NUM_PROPS 8

static const char* const zakoStageGlobalDir = "bti_01";
static const char* const zakoStageCurrentDir = "stg_05_0";
static BattleStageObjectData zakoStageProps[] = {
    {"A1", 2, 0, {107.0f, 0.0f, -53.0f}, 0, 60, {0, 0}},
    {"S_mae_l", 2, 1, {-90.0f, 0.0f, 48.0f}, 0, 60, {0, 0}},
    {"S_mae_r", 2, 1, {84.0f, 0.0f, 48.0f}, 0, 60, {0, 0}},
    {"S_oku_l", 2, 1, {-35.0f, 0.0f, -42.0f}, 0, 60, {0, 0}},
    {"S_oku_r", 2, 1, {35.0f, 0.0f, -42.0f}, 0, 60, {0, 0}},
    {"B", 2, 2, {0.0f, 0.0f, 0.0f}, 0, 60, {0, 0}},
    {"C", 2, 3, {0.0f, 0.0f, 0.0f}, 0, 60, {0, 0}},
    {"if_wire", 5, 6, {0.0f, 130.0f, 0.0f}, 0, 0, {0, 0}},
    {"if_body", 5, 6, {0.0f, 130.0f, 0.0f}, 0, 0, {0, 0}},
};
#define ZAKO_NUM_PROPS 9

#define KANBU_HOME_ARENA 16 // btlgrp_muj_muj_kanbu (zako stage)
#define CHAMP_HOME_ARENA 21 // btlgrp_tou_tou_champ (champion stage)

static BattleUnitSetup kanbuPartyUnits[2];
static BattleGroupSetup kanbuGroup;
static BattleStageData champStageData;
static BattleStageData zakoStageData;

// Per area, sized from its battle groups (ReserveAreaTables, from ap_apply_area_groups) and allocated in the default
// heap while the area is loaded: a static table sized for the Pit (150 groups) took 56 KiB of main.dol.
static ApOrigKindEntry* origKindMap;
static s32 origKindMapCapacity;
static s32 origKindMapCount;

// Setups of formations whose enemy count the randomizer changed (at most one per group)
static BattleUnitSetup (*resizedEnemySetups)[SLOTS];
static s32 resizedEnemySetupCapacity;
static s32 resizedEnemySetupCount;

/** The stage of a boss fighting away from its home stage: a copy of the encounter's stage with the boss's stage
 *  models and props and none of the stage's scripts (OWR.h SwapBossStage). */
static void swapBossStage(NpcBattleSelect* setup, BattleStageData* buffer, const char* globalDir,
                          const char* currentDir, BattleStageObjectData* props, s32 numProps) {
    ap_BattleStageClearScreenWork();

    *buffer = *setup->stageData;
    buffer->globalStageDataDir = (char*)globalDir;
    buffer->specificStageDataDir = (char*)currentDir;
    buffer->numObjects = numProps;
    buffer->objects = props;
    buffer->initEvt = NULL;
    buffer->destroyBgA1Evt = NULL;
    buffer->destroyBgA2Evt = NULL;
    buffer->destroyBgBEvt = NULL;
    buffer->bgA1Evt = NULL;
    buffer->bgA2Evt = NULL;
    buffer->bgBEvt = NULL;
    buffer->bgCEvt = NULL;
    setup->stageData = buffer;
}

// Setup pointers live inside the area rel, so entries go stale (and could alias another area's setups at the same
// address) once it unloads.
void ap_randomizer_ResetOriginalKindMap(void) {
    ap_field_enemy_ResetGroups();
    if (origKindMap) {
        __memFree(HEAP_DEFAULT, origKindMap);
    }
    if (resizedEnemySetups) {
        __memFree(HEAP_DEFAULT, resizedEnemySetups);
    }
    origKindMap = NULL;
    resizedEnemySetups = NULL;
    origKindMapCapacity = resizedEnemySetupCapacity = 0;
    origKindMapCount = 0;
    resizedEnemySetupCount = 0;
}

void ap_randomizer_ReserveAreaTables(s32 enemyGroups, s32 bossGroups) {
    // every slot of every group (enemy formations, boss groups) plus Crump's two party units
    s32 kinds = SLOTS * (enemyGroups + bossGroups) + 2;

    origKindMap = (ApOrigKindEntry*)__memAlloc(HEAP_DEFAULT, kinds * sizeof(ApOrigKindEntry));
    origKindMapCapacity = origKindMap ? kinds : 0;
    if (enemyGroups > 0) {
        resizedEnemySetups =
            (BattleUnitSetup(*)[SLOTS])__memAlloc(HEAP_DEFAULT, enemyGroups * sizeof(BattleUnitSetup[SLOTS]));
        resizedEnemySetupCapacity = resizedEnemySetups ? enemyGroups : 0;
    }
}

/** Records that setup's unit replaces orig, with orig's native HP and level (the recorded ones if a boss fight
 *  already scaled the shared kind). */
static void registerOriginalKind(BattleUnitSetup* setup, BattleUnitKind* orig, BOOL isBoss) {
    const ApNativeKindStats* native;
    s32 maxHp;
    s32 level;
    s32 i;

    if (!setup || !orig) {
        return;
    }
    native = ap_scaling_NativeBossStats(orig, FALSE);
    maxHp = native ? native->maxHp : orig->maxHp;
    level = native ? native->level : (s8)orig->level; // the mod's level is signed
    for (i = 0; i < origKindMapCount; i++) {
        if (origKindMap[i].setup == setup) {
            origKindMap[i].kind = orig;
            origKindMap[i].maxHp = maxHp;
            origKindMap[i].level = level;
            origKindMap[i].boss = isBoss;
            return;
        }
    }
    if (origKindMapCount < origKindMapCapacity) {
        origKindMap[origKindMapCount].setup = setup;
        origKindMap[origKindMapCount].kind = orig;
        origKindMap[origKindMapCount].maxHp = maxHp;
        origKindMap[origKindMapCount].level = level;
        origKindMap[origKindMapCount].boss = isBoss;
        origKindMapCount++;
    }
}

ApOrigKindEntry* ap_randomizer_LookupOriginal(BattleUnitSetup* setup) {
    s32 i;

    for (i = 0; i < origKindMapCount; i++) {
        if (origKindMap[i].setup == setup) {
            return &origKindMap[i];
        }
    }
    return NULL;
}

static void applyEnemyGroup(BattleGroupSetup* group, s32 index) {
    ApState* state = ap_state();
    const ApEnemyLoadout* loadout;
    const ApEnemyLoadout* templates;
    BattleUnitKind* kinds[SLOTS];
    BattleUnitSetup* units;
    s32 count;
    s32 scalingSource;
    s32 originalCount;
    s32 source;
    s32 j;

    if (!state->apSettings->enemyRandomizer || index < 0 || index >= AP_NUM_BATTLE_GROUPS) {
        return;
    }
    loadout = &state->enemyLoadouts[index];
    count = loadout->enemyCount;
    if (!group || !group->enemyData || group->numEnemies < 1 || group->numEnemies > SLOTS || count < 1 ||
        count > SLOTS) {
        return;
    }

    for (j = 0; j < count; j++) {
        kinds[j] = ap_unit_packs_GetKind(loadout->enemyIds[j]);
        if (!kinds[j]) {
            return;
        }
    }

    scalingSource = loadout->scalingSource;
    if (scalingSource < 0 || scalingSource >= AP_NUM_BATTLE_GROUPS) {
        return;
    }
    templates = &state->enemyLoadouts[scalingSource];
    for (j = 0; j < count; j++) {
        if (!templates->originalKinds[j]) {
            return;
        }
    }

    originalCount = group->numEnemies;
    units = group->enemyData;
    if (count != originalCount) {
        if (resizedEnemySetupCount >= resizedEnemySetupCapacity) {
            return;
        }
        units = resizedEnemySetups[resizedEnemySetupCount++];
        for (j = 0; j < count; j++) {
            // Added slots inherit the last vanilla setup; scaling is registered separately.
            source = j < originalCount ? j : originalCount - 1;
            units[j] = group->enemyData[source];
            if (j >= originalCount) {
                units[j].position.x += 40.0f * (j - originalCount + 1);
            }
        }
    }
    for (j = 0; j < count; j++) {
        registerOriginalKind(&units[j], templates->originalKinds[j], FALSE);
        units[j].position.y = ap_unit_stats_GetEnemyYPosition(loadout->enemyIds[j]);
        units[j].unitKindParams = kinds[j];
    }
    group->enemyData = units;
    group->numEnemies = count;
    ap_field_enemy_RegisterGroup(group);
}

void ap_randomizer_ApplyEnemyGroups(BattleGroupSetup* const* groups, const ApGroupRange* range) {
    ApState* state = ap_state();
    ApEnemyLoadout* loadout;
    const BattleGroupSetup* group;
    s32 source;
    s32 i;
    s32 j;

    if (!groups || range->start < 0 || range->end >= AP_NUM_BATTLE_GROUPS || range->start > range->end) {
        return;
    }
    // Capture every vanilla template before any formation's species is replaced.
    // The source may appear before or after its alternate in the area table.
    for (i = range->start; i <= range->end; i++) {
        loadout = &state->enemyLoadouts[i];
        for (j = 0; j < SLOTS; j++) {
            loadout->originalKinds[j] = NULL;
        }
        group = groups[i];
        if (!group || !group->enemyData || group->numEnemies < 1 || group->numEnemies > SLOTS) {
            continue;
        }
        for (j = 0; j < SLOTS; j++) {
            source = j < group->numEnemies ? j : group->numEnemies - 1;
            loadout->originalKinds[j] = group->enemyData[source].unitKindParams;
        }
    }
    for (i = range->start; i <= range->end; i++) {
        // Templates belong to the active area REL; never follow a stale pointer
        // from a different area's previously captured loadout.
        source = state->enemyLoadouts[i].scalingSource;
        if (source >= range->start && source <= range->end) {
            applyEnemyGroup(groups[i], i);
        }
    }
}

/** One of Crump's party units (an X-Naut, Crump), as the vanilla group has them. */
static void setKanbuUnit(BattleUnitSetup* unit, u8 kind, f32 x, f32 z, ItemDropData* itemDropTable) {
    unit->unitKindParams = ap_unit_packs_GetKind(kind);
    unit->alliance = 0x01;
    unit->attackPhase = 0x04000004;
    unit->position.x = x;
    unit->position.y = 0.0f;
    unit->position.z = z;
    unit->hitOffsetX = 0;
    unit->unitWork[0] = 0;
    unit->unitWork[1] = 0;
    unit->unitWork[2] = 0;
    unit->unitWork[3] = 0;
    unit->itemDropTable = itemDropTable;
}

void ap_randomizer_ApplyBossGroups(BattleGroupSetup* const* groups, NpcBattleSelect* const* setups,
                                   const ApGroupRange* range) {
    ApState* state = ap_state();
    BattleGroupSetup* bossGroup;
    const ApEnemyLoadout* loadout;
    BattleUnitSetup* unit;
    BOOL kanbuHere;
    BOOL championHere;
    s32 second;
    s32 i;
    s32 j;

    for (i = range->start; i <= range->end; i++) {
        bossGroup = groups[i];
        loadout = &state->bossLoadouts[i];
        if (state->apSettings->bossRandomizer == 0) {
            continue;
        }

        kanbuHere = FALSE;
        for (j = 0; j < bossGroup->numEnemies; j++) {
            if (loadout->enemyIds[j] == 0x63) {
                kanbuHere = TRUE;
            }
        }

        // Lord Crump is a two-member party: group-1 X-Naut (0x64) in slot 0,
        // Crump (0x63) in slot 1. Our random party only ever writes 0x63, so
        // build the full vanilla-shaped party and swap it in whole.
        if (kanbuHere) {
            second = bossGroup->numEnemies > 1 ? 1 : 0;
            setKanbuUnit(&kanbuPartyUnits[0], 0x64, 80.0f, -20.0f, bossGroup->enemyData[0].itemDropTable);
            setKanbuUnit(&kanbuPartyUnits[1], 0x63, 160.0f, 0.0f, bossGroup->enemyData[second].itemDropTable);

            kanbuGroup.numEnemies = 2;
            kanbuGroup.enemyData = kanbuPartyUnits;
            kanbuGroup.heldItemWeight = bossGroup->heldItemWeight;
            kanbuGroup.randomItemWeight = bossGroup->randomItemWeight;
            kanbuGroup.noItemWeight = bossGroup->noItemWeight;
            kanbuGroup.hpDropTable = bossGroup->hpDropTable;
            kanbuGroup.fpDropTable = bossGroup->fpDropTable;
            kanbuGroup.reserved_1C = bossGroup->reserved_1C;

            registerOriginalKind(&kanbuPartyUnits[0], bossGroup->enemyData[0].unitKindParams, TRUE);
            registerOriginalKind(&kanbuPartyUnits[1], bossGroup->enemyData[second].unitKindParams, TRUE);

            if (setups[i]) {
                setups[i]->groupSetup = &kanbuGroup;
            }

            if (i != KANBU_HOME_ARENA && setups[i] && setups[i]->stageData) {
                swapBossStage(setups[i], &zakoStageData, zakoStageGlobalDir, zakoStageCurrentDir, zakoStageProps,
                              ZAKO_NUM_PROPS);
            }
            continue;
        }

        // Every other boss encounter collapses to a single enemy. The vanilla
        // group may have >1 slot (e.g. the real kanbu group); process slot 0
        // and force the count to 1 so stale slots are never spawned.
        championHere = FALSE;
        unit = &bossGroup->enemyData[0];
        registerOriginalKind(unit, unit->unitKindParams, TRUE);
        unit->position.x = ap_unit_stats_GetEnemyXPosition(loadout->enemyIds[0], unit->position.x);
        unit->position.y = ap_unit_stats_GetEnemyYPosition(loadout->enemyIds[0]);
        unit->unitKindParams = ap_unit_packs_GetKind(loadout->enemyIds[0]);
        if (loadout->enemyIds[0] == 0x08) {
            // Blooper's init does not reset setup work 0..3. Shadow Queen
            // phase 2 supplies work[0] = 1, which Blooper interprets as
            // already fallen and skips the tentacle-death drop to the floor.
            for (j = 0; j < 4; j++) {
                unit->unitWork[j] = 0;
            }
        }
        if (loadout->enemyIds[0] == 0x40) {
            championHere = TRUE;
        }
        bossGroup->numEnemies = 1;

        // champion needs the Glitz Pit stage; rewrite this loaded encounter
        if (championHere && i != CHAMP_HOME_ARENA && setups[i] && setups[i]->stageData) {
            swapBossStage(setups[i], &champStageData, champStageGlobalDir, champStageCurrentDir, champStageProps,
                          CHAMP_NUM_PROPS);
        }
    }
}

// Field badge checks run before BtlUnit_Entry applies encounter scaling.
// Read the saved per-slot level instead of mutating shared species data early.
s32 ap_GetFieldBattleLevel(BattleGroupSetup* group) {
    ApState* state = ap_state();
    BattleUnitKind* first;
    BattleUnitSetup* setup;
    BattleUnitKind* kind;
    ApOrigKindEntry* entry;
    const OSModuleInfo* rel;
    const ApChapterStats* chapter;
    s32 vanillaLevel;
    s32 highestLevel;
    s32 level;
    BOOL scaled;
    s32 i;

    if (!group || !group->enemyData || group->numEnemies <= 0) {
        return 255;
    }
    first = group->enemyData[0].unitKindParams;
    if (!first) {
        return 255;
    }
    vanillaLevel = (u8)first->level;
    if (!(state->apSettings->enemyStatScaling != 0)) {
        return vanillaLevel;
    }

    rel = (const OSModuleInfo*)gp->relocationBase;
    chapter = rel ? ap_unit_stats_GetBattleStats(rel->id) : NULL;
    highestLevel = 0;
    scaled = FALSE;
    for (i = 0; i < group->numEnemies; ++i) {
        setup = &group->enemyData[i];
        kind = setup->unitKindParams;
        if (!kind) {
            return 255;
        }
        level = (u8)kind->level;
        entry = ap_randomizer_LookupOriginal(setup);
        if (entry && !entry->boss && (state->apSettings->enemyRandomizer != 0) &&
            !ap_scaling_IsHpScaleBlacklisted(kind->unitType)) {
            level = (u8)entry->level;
            scaled = TRUE;
        } else if (!entry && chapter && rel->id != AP_REL_JON && (state->apSettings->enemyRandomizer != 0) &&
                   ap_unit_packs_GetKind((u8)kind->unitType) && !ap_scaling_IsHpScaleBlacklisted(kind->unitType)) {
            level = (u8)chapter->level;
            scaled = TRUE;
        }
        if (level > highestLevel) {
            highestLevel = level;
        }
    }
    return scaled ? highestLevel : vanillaLevel;
}
