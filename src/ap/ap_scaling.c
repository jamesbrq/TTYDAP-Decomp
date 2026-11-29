// AP: stat scaling for randomized enemies and bosses (include/ap/scaling.h; ap/archive/PLAN-mod-port.md phase 8b). Ported from
// TTYDAP rel/source/OWR.cpp: BtlUnit_Entry_Hook, ExecAllUnitBattleEndEvent_Hook, ScaleUnitStats, PartyLvPowerReference,
// AlterDamageCalculation, NativeBossStats, GetData_FromTable and the scale-exclusion tables (IsBossHpScaleExcluded,
// IsBossDefScaleExcluded, IsHpScaleBlacklisted, IsEnemyPowScaleBlacklisted), ApplyBossScriptPatches.

#include "ap/scaling.h"
#include "ap/boss_script.h"
#include "ap/randomizer.h"
#include "ap/state.h"
#include "ap/unit_packs.h"
#include "ap/unit_stats.h"
#include "battle/battle.h"
#include "battle/battle_database_common.h"
#include "battle/battle_unit.h"
#include "battle/battle_weapon_power.h"
#include "driver/msgdrv.h"
#include "mario/mariost.h"
#include "memory.h"
#include <dolphin/os/OSModule.h>
#include <stddef.h>
#include <string.h>

// the game's functions (battle_unit.c, battle_damage.c)
BattleUnit* BtlUnit_Entry_vanilla(BattleUnitSetup* setup); // battle_unit.c: the game's BtlUnit_Entry
s32 BattleCalculateDamage_vanilla(BattleUnit* attacker, BattleUnit* target, BattleUnitPart* part,
                                     BattleWeapon* weapon, u32* result, u32 flags);

#define UNIT_SLOTS 0x40
#define BATTLE_END_EVENT 0x3F // UNIT_DATA_BATTLE_END_EVENT
#define BOSS_MSG_TABLE 15     // include/driver/msgdrv.h MessageWork: a boss's map messages

static BattleUnitKind* endScriptKind[UNIT_SLOTS];
static BattleUnitKind* powOrigKind[UNIT_SLOTS];
static BattleUnitKind* currentBossOrigKind;

// Boss scaling writes HP and level into the shared kind structs, which
// outlive a flee, game over or reload. Record each boss kind's native
// stats before the first write so later fights never scale a scaled value.
// Bosses plus their script-spawned extras (Kammy, Sirens, Magnus fists, ...).
#define NATIVE_BOSS_STAT_CAPACITY 96
static ApNativeKindStats nativeBossStats[NATIVE_BOSS_STAT_CAPACITY];
static s32 nativeBossStatCount;

const ApNativeKindStats* ap_scaling_NativeBossStats(BattleUnitKind* kind, BOOL record) {
    ApNativeKindStats* entry;
    s32 i;

    if (!kind) {
        return NULL;
    }
    for (i = 0; i < nativeBossStatCount; i++) {
        if (nativeBossStats[i].kind == kind && nativeBossStats[i].unitType == kind->unitType) {
            return &nativeBossStats[i];
        }
    }
    if (!record || nativeBossStatCount >= NATIVE_BOSS_STAT_CAPACITY) {
        return NULL;
    }
    entry = &nativeBossStats[nativeBossStatCount++];
    entry->kind = kind;
    entry->unitType = kind->unitType;
    entry->maxHp = kind->maxHp;
    entry->level = (s8)kind->level;
    return entry;
}

static void* getDataFromTable(BattleDataEntry* table, s32 id) {
    if (!table) {
        return NULL;
    }
    for (; table->tag != 0; table++) {
        if (table->tag == id) {
            return table->data;
        }
    }
    return NULL;
}

static BOOL isBossHpScaleExcluded(s32 unitType) {
    switch (unitType) {
        case 0x09: // gesso_left_arm
        case 0x0A: // gesso_right_arm
        case 0x15: // chorobon_gundan
        case 0x23: // rocket_punch
        case 0x50: // gullible_christine
        case 0x51: // gullible_nokotarou
        case 0x52: // gullible_yoshi
        case 0x53: // gullible_clauda
        case 0x5F: // cortez_claw
        case 0x60: // cortez_rapier
        case 0x61: // cortez_sword
        case 0x62: // cortez_saber
        case 0x64: // gundan_zako
        case 0x65: // gundan_zako
        case 0x66: // gundan_zako
        case 0x6C: // moamoa_tentacle
        case 0x6D: // moamoa_tentacle
        case 0x6E: // moamoa_tentacle
        case 0x6F: // moamoa_mouth
        case 0x7A: // rocket_punch_mkII
        case 0x95: // SQ hand
        case 0x97: // SQ hand
        case 0x98: // SQ hand
            return TRUE;
        default:
            return FALSE;
    }
}

static BOOL isBossDefScaleExcluded(s32 unitType) {
    switch (unitType) {
        case 0x09: // gesso_left_arm
        case 0x0A: // gesso_right_arm
        case 0x15: // chorobon_gundan
        case 0x23: // rocket_punch
        case 0x50: // gullible_christine
        case 0x51: // gullible_nokotarou
        case 0x52: // gullible_yoshi
        case 0x53: // gullible_clauda
        case 0x5F: // cortez_claw
        case 0x60: // cortez_rapier
        case 0x61: // cortez_sword
        case 0x62: // cortez_saber
        case 0x64: // gundan_zako
        case 0x65: // gundan_zako
        case 0x66: // gundan_zako
        case 0x6C: // moamoa_tentacle
        case 0x6D: // moamoa_tentacle
        case 0x6E: // moamoa_tentacle
        case 0x6F: // moamoa_mouth
        case 0x7A: // rocket_punch_mkII
        case 0x93: // batten_satellite
        case 0x95: // SQ hand
        case 0x97: // SQ hand
        case 0x98: // SQ hand
            return TRUE;
        default:
            return FALSE;
    }
}

BOOL ap_scaling_IsHpScaleBlacklisted(s32 unitType) {
    return unitType == UNIT_MINI_YUX || unitType == UNIT_MINI_Z_YUX || unitType == UNIT_MINI_X_YUX;
}

static BOOL isEnemyPowScaleBlacklisted(s32 unitType) {
    return unitType == 0x46; // twinkling_pansy (Amazy Dayzee)
}

static void applyBossScriptPatches(s32 unitType, s32 scaledHp) {
    switch (unitType) {
        case 0x14: // gold_chorobon
            GoldChorobonPatches(scaledHp);
            break;
        case 0x15: // chorobon_gundan (Fuzzy Horde)
            FuzzyHordePatches(scaledHp);
            break;
        case 0x17: // gonbaba (Hooktail)
            HooktailPatches(scaledHp);
            break;
        case 0x22: // magnum_battender
            MagnumBattenderPatches(scaledHp);
            break;
        case 0x4F: // faker_mario
            FakerMarioPatches(scaledHp);
            break;
        case 0x63: // kanbu3
            Kanbu3Patches(scaledHp);
            break;
        case 0x79: // magnum_battender_mkII
            MagnumBattenderMKIIPatches(scaledHp);
            break;
        default:
            break;
    }
}

/** The replacement's parts take the DEF of the original's (a stub outside its battle: the defenses come from the
 *  unit packs). */
static void copyPartDefenses(BattleUnitKind* newKind, BattleUnitKind* origKind) {
    s32 origParts;
    s32 partCount;
    s8* def;
    s32 i;

    origParts = ap_unit_packs_PartCount(origKind);
    partCount = newKind->numParts < origParts ? newKind->numParts : origParts;
    for (i = 0; i < partCount; i++) {
        def = ap_unit_packs_PartDefense(origKind, i);
        if (def) {
            newKind->parts[i].defense = (BattleUnitDefense*)def;
        }
    }
}

void ap_scaling_ScaleUnitStats(BattleUnitKind* unit, u32 rel) {
    ApState* state = ap_state();
    const ApChapterStats* statRelValues;
    BattleUnitKind* unitKind;

    if (!unit) {
        return;
    }
    if (state->apSettings->enemyRandomizer == 0 || state->apSettings->enemyStatScaling == 0) {
        return;
    }
    statRelValues = ap_unit_stats_GetBattleStats(rel);
    unitKind = ap_unit_packs_GetKind((u8)unit->unitType);
    if (!unitKind || !statRelValues || rel == AP_REL_JON) {
        return;
    }
    if (ap_scaling_IsHpScaleBlacklisted(unit->unitType)) {
        return;
    }
    unit->maxHp = statRelValues->baseHp;
    unit->level = statRelValues->level;
}

/** A boss in another boss's slot gets the original's HP (times the nerf ratio), level and DEF. */
static void scaleBoss(BattleUnitSetup* setup, ApOrigKindEntry* origEntry, BattleUnitKind* bossOrigKind) {
    ApState* state = ap_state();
    const ApNativeKindStats* origNative;
    const ApNativeKindStats* newNative;
    BattleUnitKind* newKind;
    s32 origLevel;
    s32 origHp;
    s32 newHp;
    s32 nativeHp;
    s32 scriptHp;

    // Stats come from the registration-time snapshots when this slot has an
    // entry (guaranteed-vanilla values); the pointer fallback only serves
    // event-spawned extra units, which are HP/DEF-excluded below anyway.
    origNative = ap_scaling_NativeBossStats(bossOrigKind, FALSE);
    origLevel = origEntry ? origEntry->level : (origNative ? origNative->level : (s8)bossOrigKind->level);
    origHp = origEntry ? origEntry->maxHp : (origNative ? origNative->maxHp : bossOrigKind->maxHp);
    if (bossOrigKind->unitType >= 0x1F && bossOrigKind->unitType <= 0x21) {
        origHp = 31;
    }
    if (bossOrigKind->unitType == 0x5D || bossOrigKind->unitType == 0x5E) {
        origHp = 60;
    }
    if (bossOrigKind->unitType >= 0x85 && bossOrigKind->unitType <= 0x87) {
        origHp = 110;
    }
    if (bossOrigKind->unitType == 0x90 || bossOrigKind->unitType == 0x91) {
        origHp = 120;
    }

    newHp = origHp;

    newKind = setup->unitKindParams;
    newNative = ap_scaling_NativeBossStats(newKind, TRUE);
    nativeHp = newNative ? newNative->maxHp : newKind->maxHp;
    if (!isBossHpScaleExcluded(newKind->unitType)) {
        if (state->apSettings->bossScalingNerfs) {
            if (newKind->unitType >= 0x1F && newKind->unitType <= 0x21) { // boss_majolyne, boss_marilyn, boss_vivian
                newHp = (origHp * nativeHp) / 31;
            }

            if (newKind->unitType == 0x5D || newKind->unitType == 0x5E) { // boss_cortez, boss_honeduka
                newHp = (origHp * nativeHp) / 60;
            }

            // boss_majolyne_las, boss_marilyn_las, boss_rampell_las
            if (newKind->unitType >= 0x85 && newKind->unitType <= 0x87) {
                newHp = (origHp * nativeHp) / 110;
            }

            if (newKind->unitType == 0x90 || newKind->unitType == 0x91) { // boss_koopa, boss_kamec_obaba
                newHp = (origHp * nativeHp) / 120;
            }
        }

        if (newKind->unitType == 0x93) { // batten_satellite
            newHp = 2;                   // Small nerf for early game beatability
        } else {
            newKind->level = origLevel;
        }

        newKind->maxHp = newHp;
    }
    if (!isBossDefScaleExcluded(newKind->unitType) && newKind->parts && bossOrigKind->parts) {
        copyPartDefenses(newKind, bossOrigKind);
    }
    // A Horde spawned by vanilla Gold Fuzzy retains its native 20 HP.
    scriptHp = newKind->unitType == 0x15 && !origEntry && bossOrigKind->unitType == 0x14 ? 20 : origHp;
    applyBossScriptPatches(newKind->unitType, scriptHp);
}

static const char* sBossMsgMap = NULL; // the boss messages loaded (table 15, default heap): once per file

void ap_scaling_OnBattleEnd(void) {
    MessageEntry* entry = &msgGetWork()->entries[BOSS_MSG_TABLE];

    // the boss's messages are only read in its battle: give the default heap back their space
    if (entry->address) {
        __memFree(HEAP_DEFAULT, entry->address);
    }
    if (entry->lookup) {
        smartFree(entry->lookup);
    }
    entry->address = NULL;
    entry->lookup = NULL;
    entry->length = 0;
    entry->count = 0;
    sBossMsgMap = NULL;
}

BattleUnit* ap_scaling_BtlUnitEntry(BattleUnitSetup* setup) {
    ApState* state = ap_state();
    BattleUnitKind* kind = setup->unitKindParams;
    ApOrigKindEntry* origEntry;
    BattleUnitKind* bossOrigKind;
    BattleUnitKind* enemyOrigKind;
    BattleUnitKind* newKind;
    const ApNativeKindStats* native;
    const OSModuleInfo* relPtr;
    const char* mapName;
    BattleUnit* entered;
    BattleUnit* caster;
    BattleWork* bw;
    BOOL vanillaPlacement;
    s32 casterType;
    s32 slot;
    s32 i;

    if (setup) {
        if (kind && kind->unitType == UNIT_SYSTEM) {
            for (i = 0; i < UNIT_SLOTS; i++) {
                endScriptKind[i] = NULL;
            }
            for (i = 0; i < UNIT_SLOTS; i++) {
                powOrigKind[i] = NULL;
            }
            currentBossOrigKind = NULL;
        }
    }

    origEntry = ap_randomizer_LookupOriginal(setup);
    bossOrigKind = (origEntry && origEntry->boss) ? origEntry->kind : NULL;
    enemyOrigKind = (origEntry && !origEntry->boss) ? origEntry->kind : NULL;
    if (bossOrigKind) {
        currentBossOrigKind = bossOrigKind;
    } else if (!origEntry && currentBossOrigKind && kind && kind->unitType <= UNIT_BONETAIL) {
        bossOrigKind = currentBossOrigKind;
    }

    // A unit standing in its own vanilla slot needs no scaling at all - skipping it
    // keeps its untouched vanilla stats regardless of what earlier fights may have
    // written into the shared kind structs.
    vanillaPlacement = origEntry && origEntry->kind && setup && setup->unitKindParams &&
                       origEntry->kind->unitType == setup->unitKindParams->unitType;

    relPtr = (const OSModuleInfo*)gp->relocationBase;
    if (relPtr && setup && setup->unitKindParams) {
        if (bossOrigKind) {
            // Boss scaling only means anything when bosses can actually move: with the
            // boss randomizer off, every boss is vanilla and must keep vanilla stats.
            if ((state->apSettings->bossStatScaling != 0) && (state->apSettings->bossRandomizer != 0) &&
                !vanillaPlacement) {
                scaleBoss(setup, origEntry, bossOrigKind);
            } else {
                native = ap_scaling_NativeBossStats(setup->unitKindParams, FALSE);
                if (native) {
                    // A replacement fight elsewhere may have scaled this kind.
                    setup->unitKindParams->maxHp = native->maxHp;
                    setup->unitKindParams->level = native->level;
                }
            }
        } else if (enemyOrigKind && (state->apSettings->enemyRandomizer != 0) &&
                   (state->apSettings->enemyStatScaling != 0) &&
                   !ap_scaling_IsHpScaleBlacklisted(setup->unitKindParams->unitType)) {
            // Enemy scaling mirrors boss scaling: the replacement fights with the
            // vanilla HP, DEF and level of the enemy it replaced.
            newKind = setup->unitKindParams;
            newKind->maxHp = enemyOrigKind->maxHp;
            newKind->level = origEntry->level;
            if (newKind->parts && enemyOrigKind->parts) {
                // as for bosses: a stub original's part defenses come from unit_packs
                copyPartDefenses(newKind, enemyOrigKind);
            }
        } else {
            ap_scaling_ScaleUnitStats(setup->unitKindParams, relPtr->id);
        }
    }

    // The boss's own messages (table 15, default heap): loaded once per file, not per unit entry, and not at all when
    // they are this map's own (table 0 already holds them: a boss fought at home, 25 KiB for the Shadow Queen)
    mapName = ap_unit_stats_GetBossMsgMap((u8)kind->unitType);
    if (mapName && strncmp(mapName, gp->currentMapName, 6) != 0 &&
        (!sBossMsgMap || strcmp(sBossMsgMap, mapName) != 0 || !msgGetWork()->entries[BOSS_MSG_TABLE].length)) {
        msgLoad(mapName, BOSS_MSG_TABLE);
        sBossMsgMap = mapName;
    }

    entered = BtlUnit_Entry_vanilla(setup);
    if (entered) {
        slot = entered->unitId & 0x3F;
        endScriptKind[slot] = (origEntry && origEntry->boss) ? origEntry->kind : NULL;
        powOrigKind[slot] = NULL;
        if (kind) {
            if (bossOrigKind && (state->apSettings->bossStatScaling != 0) && (state->apSettings->bossRandomizer != 0)) {
                powOrigKind[slot] = bossOrigKind;
            } else if (enemyOrigKind && (state->apSettings->enemyRandomizer != 0) &&
                       (state->apSettings->enemyStatScaling != 0) && !isEnemyPowScaleBlacklisted(kind->unitType)) {
                powOrigKind[slot] = enemyOrigKind;
            }
        }
        // Wizzerd clones copy only the caster's current HP (mahorn_copy_status);
        // max HP comes from the clone kind, so a scaled caster's clones showed
        // vanilla max HP and gave the real one away. Match the caster's max.
        casterType = -1;
        if (entered->initialKind == UNIT_DARK_WIZZERD_CLONE) {
            casterType = UNIT_DARK_WIZZERD;
        } else if (entered->initialKind == UNIT_ELITE_WIZZERD_CLONE) {
            casterType = UNIT_ELITE_WIZZERD;
        }
        if (casterType >= 0) {
            bw = _battleWorkPointer;
            for (i = 0; i < UNIT_SLOTS; i++) {
                caster = BattleGetUnitPtr(bw, i);
                if (!caster || caster == entered || caster->initialKind != casterType ||
                    caster->alliance != entered->alliance) {
                    continue;
                }
                entered->maxHp = caster->maxHp;
                entered->baseMaxHp = caster->baseMaxHp;
                entered->currentHp = caster->currentHp;
                break;
            }
        }
    }
    return entered;
}

void* ap_scaling_BattleEndEvent(BattleUnit* unit, s32 slot) {
    BattleUnitKind* orig = endScriptKind[slot];

    return orig ? getDataFromTable(orig->dataTable, BATTLE_END_EVENT) : BtlUnit_GetData(unit, BATTLE_END_EVENT);
}

// weaponGetPowerFromGulliblePartyAttackLv reads params[min(lv, 5)].
#define PARTY_LV_POWER_COUNT 6

// ATK the party-level power tables were balanced against: ch8 Doopliss
// uses his own; the ch4 gullible partners fight beside Faker Mario.
static s32 partyLvPowerReference(s32 trueKind) {
    s32 atk = ap_unit_stats_GetBossAtk(trueKind);

    return atk > 0 ? atk : ap_unit_stats_GetBossAtk(0x4F);
}

s32 ap_scaling_CalculateDamage(BattleUnit* attacker, BattleUnit* target, BattleUnitPart* part, BattleWeapon* weapon,
                               u32* result, u32 flags) {
    s32 baseAtk = weapon ? (s32)weapon->hpDamageWork[0] : 0;
    BOOL partyLvPower;
    u32 savedParams[PARTY_LV_POWER_COUNT];
    BOOL overrode = FALSE;
    BattleUnitKind* origKind;
    s32 nativeAtk;
    s32 power;
    s32 atk;
    s32 damage;
    s32 i;

    // Gullible-party weapons index params[0..5] by the player's partner
    // attack level (ch4 rematch partners, ch8 Doopliss's transformations).
    partyLvPower = weapon && (void*)weapon->hpDamageFn == (void*)weaponGetPowerFromGulliblePartyAttackLv;
    // powOrigKind slots are only populated when the matching stat-scaling
    // option (boss or enemy) is enabled, so no settings check is needed here.
    if (attacker && weapon && weapon->hpDamageFn && !weapon->itemId &&
        !(weapon->targetPropertyFlags & TARGET_PROP_RECOIL) && baseAtk > 0) {
        origKind = powOrigKind[attacker->unitId & 0x3F];
        if (origKind) {
            atk = ap_unit_stats_GetBossAtk(origKind->unitType);
            if (atk < 0) {
                atk = ap_unit_stats_GetEnemyAtk(origKind->unitType);
            }
            if (atk >= 0) {
                if (atk < 1) {
                    atk = 1;
                }
                if (atk > 99) {
                    atk = 99;
                }
                if (partyLvPower) {
                    // Keep the upgrade-level curve and the move's relative
                    // strength; rescale it from the native fight's ATK.
                    nativeAtk = partyLvPowerReference(attacker->initialKind);
                    for (i = 0; i < PARTY_LV_POWER_COUNT; i++) {
                        savedParams[i] = weapon->hpDamageWork[i];
                        power = ((s32)savedParams[i] * atk + nativeAtk / 2) / nativeAtk;
                        if (savedParams[i] > 0 && power < 1) {
                            power = 1;
                        }
                        weapon->hpDamageWork[i] = (u32)(power > 99 ? 99 : power);
                    }
                } else {
                    weapon->hpDamageWork[0] = (u32)atk;
                }
                overrode = TRUE;
            }
        }
    }

    damage = BattleCalculateDamage_vanilla(attacker, target, part, weapon, result, flags);

    if (overrode && partyLvPower) {
        for (i = 0; i < PARTY_LV_POWER_COUNT; i++) {
            weapon->hpDamageWork[i] = savedParams[i];
        }
    } else if (overrode) {
        weapon->hpDamageWork[0] = (u32)baseAtk;
    }
    return damage;
}
