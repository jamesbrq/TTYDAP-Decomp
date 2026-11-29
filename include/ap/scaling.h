// AP: stat scaling for randomized enemies and bosses (src/ap/ap_scaling.c; ap/archive/PLAN-mod-port.md phase 8b). Ported from
// TTYDAP rel/source/OWR.cpp (BtlUnit_Entry_Hook, ExecAllUnitBattleEndEvent_Hook, ScaleUnitStats,
// AlterDamageCalculation and the scale-exclusion tables).
//
// A replacement fights with the stats of the unit it replaced (include/ap/randomizer.h): HP, level and part DEF as it
// enters, ATK as it attacks. Units the randomizer didn't place in an area with chapter stats get those
// (include/ap/unit_stats.h).

#pragma once

#include <dolphin/types.h>

struct BattleUnit;
struct BattleUnitKind;
struct BattleWorkUnitPart;
struct BattleUnitSetup;
struct BattleWeapon;

/** A boss kind's native stats, recorded before the first scaling write (NativeKindStats). */
typedef struct ApNativeKindStats {
    struct BattleUnitKind* kind;
    s32 unitType;
    s16 maxHp;
    s8 level;
} ApNativeKindStats;

/** The kind's recorded native stats; with record, records them now if they aren't yet (NULL when full). */
const ApNativeKindStats* ap_scaling_NativeBossStats(struct BattleUnitKind* kind, BOOL record);
/** Units whose HP and level are never scaled (the Mini-Yuxes). */
BOOL ap_scaling_IsHpScaleBlacklisted(s32 unitType);
/** Gives a unit the chapter's stats (enemy randomizer and enemy stat scaling on); rel is OSModuleInfo.id. */
void ap_scaling_ScaleUnitStats(struct BattleUnitKind* unit, u32 rel);

// The game's code calls these in place of its own (battle_unit.c, battle_damage.c, battle_seq_end.c)
struct BattleUnit* ap_scaling_BtlUnitEntry(struct BattleUnitSetup* setup); // BtlUnit_Entry
/** Frees the boss's messages (message table 15) once its battle is over (BattleEnd). */
void ap_scaling_OnBattleEnd(void);
s32 ap_scaling_CalculateDamage(struct BattleUnit* attacker, struct BattleUnit* target, struct BattleWorkUnitPart* part,
                               struct BattleWeapon* weapon, u32* result, u32 flags); // BattleCalculateDamage
/** _ExecAllUnitBattleEndEvent: the battle-end event (unit data 0x3F) of the unit in slot; a randomized boss runs
 *  the one of the boss it replaced. */
void* ap_scaling_BattleEndEvent(struct BattleUnit* unit, s32 slot);
