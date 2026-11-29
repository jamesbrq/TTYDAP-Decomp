// Declarations shared by the moo.rel units (月, the Moon).

#pragma once

#include "dolphin/types.h"
#include "version.h"
#include "driver/npcdrv.h"
#include "evt/evt_word.h"

extern NpcTerritoryInfo btl_moo_setup_no_tbl[];
extern NpcSetupBattleInfo btlsetup_moo_tbl[];
extern EvtWord moo_00_init_evt[];
extern EvtWord moo_01_init_evt[];
extern EvtWord moo_02_init_evt[];
extern EvtWord moo_03_init_evt[];
extern EvtWord moo_04_init_evt[];
extern EvtWord moo_05_init_evt[];
extern EvtWord moo_06_init_evt[];
extern EvtWord moo_07_init_evt[];
extern BattleUnitKind unit_kuriboo;
extern BattleUnitKind unit_sinemon;

// The rock-blasting scripts: US and later (and the AP build on every version) use US's. Before US each unit has its
// own copy that locks Mario's controls until the crumble animation ends, and doesn't check the rock's capture: a
// rock blown up off screen captures nothing, its animation never ends and the controls stay locked (a softlock
// on the AP's JP build, which also showed the lock as a cutscene the other releases don't have).
#if VERSION >= VERSION_US || defined(AP_MOD)
#define MOO_ROCK_US 1
#else
#define MOO_ROCK_US 0
#endif

// MOO_ROCK_US: moo_00 defines the rock script once for moo_01..07 (before US each unit has its own static copy).
extern EvtWord rock_main[];
