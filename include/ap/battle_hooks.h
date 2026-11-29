// AP: the randomizers' battle rules (src/ap/ap_battle_hooks.c; ap/archive/PLAN-mod-port.md phase 8b). Ported from TTYDAP
// rel/source/OWR.cpp (InterruptStopHook, BattleCheckConcludedHook, btlseqFirstAct_Hook, IsFirstStrikeUnsafe,
// npcSetupBattleInfoHook, now in npcdrv.c).
//   * With the boss randomizer, a script ending the battle (btlevtcmd_InterruptStop type 1) instead knocks out
//     every enemy-kind unit (kinds up to Bonetail: 0 HP, inactive) and ends it as type 0 does (BATTLE_FLAG_ESCAPED);
//     not in the Shadow Queen's room (las_29), where the battle ends (BATTLE_FLAG_INTERRUPT_STOP) once it would
//     conclude and no unit is up.
//   * A first strike on a randomized group whose leader can't take one (the Embers) starts normally.
//   * The client's memory test can end a battle at its first turn check (include/ap/client_teleport.h).
// (No field battles during a hide-and-seek round: npcdrv.c's npcSetupBattleInfo reads ap_ghost_state itself.)

#pragma once

#include <dolphin/types.h>

struct BattleWork;
struct EventEntry;

// Called by the game's code (battle_event_cmd.c, battle_seq.c)
/** btlevtcmd_InterruptStop, first: TRUE when the AP rule ended the battle (the native is done). */
BOOL ap_battle_InterruptStop(struct EventEntry* event, BOOL isFirstCall);
/** BattleCheckConcluded in AP builds: the game's (BattleCheckConcluded_vanilla) with the rules above. */
BOOL ap_battle_CheckConcluded(struct BattleWork* wp);
/** btlseqFirstAct, first: the first strike a randomized group's leader can't take is dropped. */
void ap_battle_FirstAct(struct BattleWork* wp);
