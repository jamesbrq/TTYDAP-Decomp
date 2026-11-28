// AP: the mod's shared state (TTYDAP rel/include/StateManager.h, class StateManager; the object
// mod::owr::gState points at) as C code sees it while the mod is ported into the decomp (ap/PLAN-mod-port.md).
// Until phase 8 moves the state itself into C, the mod's C++ owns this object and C code reads and writes the
// same memory through ap_gState (include/ap/mod.h). The layout checks below are the C++ layout measured with the
// mod's compiler (devkitPPC GCC, US and JP alike); if the C++ class changes, change this struct and the checks.

#pragma once

#include <dolphin/types.h>
#include <stddef.h>
#include "ap/ap.h"
#include "ap/lowmem.h"

struct BattleUnitKind;

#define AP_NUM_BATTLE_GROUPS 504 // battle groups the enemy randomizer can rewrite
#define AP_NUM_BOSS_GROUPS 24    // boss groups the boss randomizer can rewrite
#define AP_NAME_LEN 32

/** One entrance of the entrance randomizer (warp.txt), mod::owr::EntranceData. */
typedef struct ApEntranceData {
    char srcMap[AP_NAME_LEN];   // 0x00
    char srcBero[AP_NAME_LEN];  // 0x20
    char destMap[AP_NAME_LEN];  // 0x40
    char destBero[AP_NAME_LEN]; // 0x60
} ApEntranceData;

/** A randomized battle group (enemies.bin / bosses.bin), mod::owr::EnemyLoadout. */
typedef struct ApEnemyLoadout {
    u8 enemyCount;                          // 0x00
    u8 enemyIds[5];                         // 0x01
    u16 scalingSource;                      // 0x06: the loadout whose vanilla stats are the scaling template
    struct BattleUnitKind* originalKinds[5]; // 0x08
} ApEnemyLoadout;

/** mod::owr::StateManager (members only; its functions stay in the mod until phase 8). */
typedef struct ApState {
    APSettings* apSettings;                      // 0x0000: AP_SETTINGS_ADDR
    u16* tattleItems;                            // 0x0004: AP_TATTLE_ITEMS_ADDR
    u16* maniacItems;                            // 0x0008: AP_MANIAC_ITEMS_ADDR
    u32 msgWorkUnused[17];                       // 0x000C: unused, kept for the layout
    ApEntranceData* entranceData;                // 0x0050: entranceDataCount entries, entrance randomizer only
    ApEnemyLoadout enemyLoadouts[AP_NUM_BATTLE_GROUPS]; // 0x0054
    ApEnemyLoadout bossLoadouts[AP_NUM_BOSS_GROUPS];    // 0x3774
    u32 entranceDataCount;                       // 0x3A14
    void* iraiItem;                              // 0x3A18
    u8 newTattle;                                // 0x3A1C (C++ bool)
    u8 firstDeath;                               // 0x3A1D
    u8 fastTraveling;                            // 0x3A1E
    void* starItemPtr;                           // 0x3A20
    const char* starstoneName;                   // 0x3A24
    s32* starstoneFunctionPtr;                   // 0x3A28
} ApState;

// The mod's C++ layout (TTYDAP rel StateManager.h, measured 2026-11-28)
AP_STATIC_ASSERT(state_size, sizeof(ApState) == 0x3A2C);
AP_STATIC_ASSERT(state_entranceData, offsetof(ApState, entranceData) == 0x50);
AP_STATIC_ASSERT(state_enemyLoadouts, offsetof(ApState, enemyLoadouts) == 0x54);
AP_STATIC_ASSERT(state_bossLoadouts, offsetof(ApState, bossLoadouts) == 0x3774);
AP_STATIC_ASSERT(state_entranceDataCount, offsetof(ApState, entranceDataCount) == 0x3A14);
AP_STATIC_ASSERT(state_newTattle, offsetof(ApState, newTattle) == 0x3A1C);
AP_STATIC_ASSERT(state_starItemPtr, offsetof(ApState, starItemPtr) == 0x3A20);
AP_STATIC_ASSERT(state_starstoneFunctionPtr, offsetof(ApState, starstoneFunctionPtr) == 0x3A28);
AP_STATIC_ASSERT(loadout_size, sizeof(ApEnemyLoadout) == 0x1C);
AP_STATIC_ASSERT(entrance_size, sizeof(ApEntranceData) == 0x80);

// APSettings (include/ap/ap.h) against the mod's and Rom.py's layout
AP_STATIC_ASSERT(settings_size, sizeof(APSettings) == 0x84);
AP_STATIC_ASSERT(settings_musicSeed, offsetof(APSettings, musicSeed) == 0x24);
AP_STATIC_ASSERT(settings_enemyRandomizer, offsetof(APSettings, enemyRandomizer) == 0x31);
AP_STATIC_ASSERT(settings_ghostState, offsetof(APSettings, ghostState) == 0x3C);
AP_STATIC_ASSERT(settings_yoshiNameBuffer, offsetof(APSettings, yoshiNameBuffer) == 0x40);
AP_STATIC_ASSERT(settings_patchTimeGC, offsetof(APSettings, patchTimeGC) == 0x68);
AP_STATIC_ASSERT(settings_expMultiplier, offsetof(APSettings, expMultiplier) == 0x70);
AP_STATIC_ASSERT(settings_fasterMario, offsetof(APSettings, fasterMario) == 0x80);

// src/ap/ap_state.c
ApState* ap_state(void);
APSettings* ap_settings(void);
