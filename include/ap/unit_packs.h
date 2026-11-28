// AP: battle units for the enemy and boss randomizers, loaded per battle from unit packs (src/ap/ap_unit_packs.c,
// ported from TTYDAP rel/source/unit_packs.cpp and rel_shrink.cpp).
//
// The packs (/mod/units/packNNN.rel) are built by ap/tools/unit_packs.py, one per unit family (and per area
// variant), from the decomp's unit objects. Outside battles every group points at small stub units holding the
// values field code reads (the generated ap_unit_info.inc); the area RELs' groups point at their area's stubs
// from the start (include/ap/unit_stubs.h). Battle start loads the packs of the battle's group and swaps the stubs
// for the real units; battle end swaps them back and frees the packs.

#pragma once

#include <dolphin/types.h>

struct BattleUnitKind;

// Symbols patched besides the units (src/ap/ap_boss_script.c). Order = ap/unit_ids.json "extras"; packs list
// them as id 0x100 + this value.
typedef enum ApUnitExtra {
    AP_EXTRA_GOLD_CHOROBON_DAMAGE_EVENT,
    AP_EXTRA_CHOROBON_GUNDAN_DAMAGE_EVENT,
    AP_EXTRA_GONBABA_NEGOTIATION_EVENT,
    AP_EXTRA_MAGNUM_BATTENDER_DAMAGE_EVENT,
    AP_EXTRA_FAKER_MARIO_PHASE_EVENT,
    AP_EXTRA_KANBU3_DAMAGE_EVENT,
    AP_EXTRA_KANBU3_DEAD_EVENT,
    AP_EXTRA_MAGNUM_BATTENDER_MKII_DAMAGE_EVENT,
} ApUnitExtra;

/** The unit for a randomizer id (BattleUnitType numbering): the real unit while its pack is loaded (during a
 *  battle), else its field stub; NULL for ids without a unit. */
struct BattleUnitKind* ap_unit_packs_GetKind(u8 id);

/** An extra symbol from a loaded pack (ApUnitExtra), NULL if its pack isn't loaded. */
void* ap_unit_packs_GetExtra(s32 extra);

/** Builds every stub; at boot, before any area REL (their battle groups point at the stubs). */
void ap_unit_packs_InitStubs(void);

/** A unit's part count and a part's defense values (5 bytes), for a real unit or a stub (whose parts aren't
 *  real: these come from the unit's own data, ap_unit_defense.inc). */
s32 ap_unit_packs_PartCount(const struct BattleUnitKind* kind);
s8* ap_unit_packs_PartDefense(const struct BattleUnitKind* kind, s32 part);

/** Battle start (BattleInit's FieldBattleInfo) and battle end. */
void ap_unit_packs_OnBattleInit(void* fieldBattleInfo);
void ap_unit_packs_OnBattleEnd(void);
