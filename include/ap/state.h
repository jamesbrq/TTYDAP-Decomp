// AP: the mod's shared state (ported from the C++ mod's StateManager; ap/archive/PLAN-mod-port.md). src/ap/ap_state.c
// allocates and loads it at boot (ap_state_Init). Only the AP C (src/ap, the areas' <area>_ap*.c) uses it, all
// built with this header: neither the client nor the disc data reads it by offset, so its layout is free.

#pragma once

#include <dolphin/types.h>
#include <stddef.h>
#include "ap/ap.h"
#include "ap/lowmem.h"

struct BattleUnitKind;

#define AP_NUM_BATTLE_GROUPS 504 // battle groups the enemy randomizer can rewrite
#define AP_NUM_BOSS_GROUPS 24    // boss groups the boss randomizer can rewrite
#define AP_NAME_LEN 32

/** One entrance of the entrance randomizer (warp.txt). */
typedef struct ApEntranceData {
    char srcMap[AP_NAME_LEN];   // 0x00
    char srcBero[AP_NAME_LEN];  // 0x20
    char destMap[AP_NAME_LEN];  // 0x40
    char destBero[AP_NAME_LEN]; // 0x60
} ApEntranceData;

/** A randomized battle group (enemies.bin / bosses.bin). */
typedef struct ApEnemyLoadout {
    u8 enemyCount;                          // 0x00
    u8 enemyIds[5];                         // 0x01
    u16 scalingSource;                      // 0x06: the loadout whose vanilla stats are the scaling template
    struct BattleUnitKind* originalKinds[5]; // 0x08
} ApEnemyLoadout;

/** The AP state (default heap). */
typedef struct ApState {
    APSettings* apSettings;                      // AP_SETTINGS_ADDR
    u16* tattleItems;                            // AP_TATTLE_ITEMS_ADDR
    u16* maniacItems;                            // AP_MANIAC_ITEMS_ADDR
    ApEntranceData* entranceData;                // entranceDataCount entries, entrance randomizer only
    ApEnemyLoadout enemyLoadouts[AP_NUM_BATTLE_GROUPS];
    ApEnemyLoadout bossLoadouts[AP_NUM_BOSS_GROUPS];
    u32 entranceDataCount;
    void* iraiItem;
    u8 newTattle;
    u8 firstDeath;
    u8 fastTraveling;
    void* starItemPtr;
    const char* starstoneName;
    s32* starstoneFunctionPtr;
} ApState;

// APSettings (include/ap/ap.h): Rom.py writes it at AP_SETTINGS_ADDR and the client reads and writes its bytes there
AP_STATIC_ASSERT(settings_size, sizeof(APSettings) == 0x84);
AP_STATIC_ASSERT(settings_musicSeed, offsetof(APSettings, musicSeed) == 0x24);
AP_STATIC_ASSERT(settings_enemyRandomizer, offsetof(APSettings, enemyRandomizer) == 0x31);
AP_STATIC_ASSERT(settings_ghostState, offsetof(APSettings, ghostState) == 0x3C);
AP_STATIC_ASSERT(settings_yoshiNameBuffer, offsetof(APSettings, yoshiNameBuffer) == 0x40);
AP_STATIC_ASSERT(settings_patchTimeGC, offsetof(APSettings, patchTimeGC) == 0x68);
AP_STATIC_ASSERT(settings_expMultiplier, offsetof(APSettings, expMultiplier) == 0x70);
AP_STATIC_ASSERT(settings_fasterMario, offsetof(APSettings, fasterMario) == 0x80);

// src/ap/ap_state.c
/** The state (default heap), NULL before ap_state_Init. */
extern ApState* ap_state_ptr;
/** At boot: allocates the state, points it at the low-memory tables and loads the enemy, boss and entrance tables
 *  from the disc. */
void ap_state_Init(void);
ApState* ap_state(void);
APSettings* ap_settings(void);
