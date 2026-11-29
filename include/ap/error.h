// AP: the per-frame heap checks and on-screen error notes (src/ap/ap_error.c; ap/archive/PLAN-mod-port.md phase 8a).
// Ported from TTYDAP rel/source/errorHandling.cpp.

#pragma once

#include <dolphin/types.h>

struct NpcEntry;

#define AP_ERROR_TEXT_DEFAULT_POS_Y 120.0f

/** At boot (the mod's initMain): sizes the heap report for this console's heaps. */
void ap_error_Init(void);
/** Every frame (the mod's marioStMain hook): walks the OS heaps, the smart heap and the map heap(s) and notes
 *  each list that looks corrupt. */
void ap_error_CheckHeaps(void);
/** Every frame on CAMERA_DEBUG_3D (the mod's draw): the heap report and the error counters. */
void ap_error_DrawMessages(void);

// The game's code calls these (npcdrv.c npcNameToPtr, animdrv.c animPoseMain)
/** npcNameToPtr, with what it found: notes on screen when no NPC has the name. */
void ap_error_NpcNameToPtr(struct NpcEntry* found);
/** animPoseMain, first: FALSE (and a note on screen) for a negative pose id, which the game then skips instead of
 *  crashing. */
BOOL ap_error_AnimPoseMain(s32 poseId);
