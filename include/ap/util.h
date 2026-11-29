// AP: small helpers the AP code shares (src/ap/ap_util.c; ap/archive/PLAN-mod-port.md phase 8a). Ported from TTYDAP
// rel/source/util.cpp, common.cpp and OWR.cpp (checkIfInGame, checkIfInGameNotBattle, OWR::DrawString).

#pragma once

#include <dolphin/types.h>
#include "version.h"

// The title demo's REL (dmo): JP and PAL have dig.rel before it (as src/ap/ap_mirror.c)
#if VERSION == VERSION_US
#define AP_REL_ID_DMO 4
#else
#define AP_REL_ID_DMO 5
#endif

/** A file is running: the game or a battle (now and next), and not the title demo. */
BOOL ap_checkIfInGame(void);
/** As ap_checkIfInGame, in the field only (no battle). */
BOOL ap_checkIfInGameNotBattle(void);

/** Draws text (lines split at '\n', 32 * scale apart) at x, y in color (RGBA) on the current camera. */
void ap_DrawString(const char* text, f32 x, f32 y, u32 color, f32 scale);

// mod::util::PointerVerificationType
#define AP_PTR_INVALID 0
#define AP_PTR_CACHED 1   // 0x80000000-0x817FFFFF
#define AP_PTR_UNCACHED 2 // 0xC0000000-0xC17FFFFF
/** Which part of the console's 24 MB ptr points into (AP_PTR_*). */
u32 ap_ptrIsValid(const void* ptr);
/** The height text drawn at scale takes, plus additionalLines lines. */
f32 ap_getTextMultilineIncrement(const char* text, f32 scale, u32 additionalLines);
/** The stage rank for a level (Rookie 0 .. Superstar 3). */
u16 ap_getStageRankFromLevel(u16 level);

/** The current map's / area's name ("gor_01", "gor"); NULL without the global work. */
const char* ap_GetCurrentMap(void);
const char* ap_GetCurrentArea(void);

/** snprintf (the mod's printf.cpp): formats into a 256-byte buffer first, so at most 255 characters; returns the
 *  full length, writes at most max - 1 characters and the NUL; -1 for max <= 0. */
s32 ap_util_snprintf(char* buffer, s32 max, const char* format, ...);
