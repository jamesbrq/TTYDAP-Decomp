// AP: the Star Power display (src/ap/ap_star_power.c; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP
// rel/source/OWR.cpp (DisplayStarPowerOrbs, DisplayStarPowerNumber, SetMaxSP).
//   * The gauge draws up to 8 orbs (the maximum / 100, rounded up), full ones from the crystal stars' colours.
//   * The HUD shows the Star Power numerically (in 0.01 units) below the status window, once there is any.
//   * Getting a crystal star never lowers the maximum (the stars come in any order).

#pragma once

#include <dolphin/types.h>

/** statuswindow.c gaugeDisp: the gauge at x, y for starPower. */
void ap_star_power_DisplayOrbs(f32 x, f32 y, s32 starPower);
/** statuswindow.c statusWinDisp, before the HUD (its y: hudY): draws the number; FALSE: the HUD isn't drawn this
 *  frame (no Star Power yet, or the window is off screen), as the mod's hook returned before the game's. */
BOOL ap_star_power_DisplayNumber(f32 hudY);
/** mario_pouch.c pouchGetStarStone, last, with the maximum it started with: a higher maximum stays. */
void ap_star_power_GetStarStone(u32 id, s32 maxSP);
