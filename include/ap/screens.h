// AP: the pause menu's AP screens (src/ap/ap_screens.c; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP
// rel/source/OWR.cpp (WinItemMainHook, WinLogMainHook, the tracker hint and screen, the warp scripts and their user
// funcs) and include/customWarp.h (FastTravelPair), and the map markers from init/OWR.cpp
// (ApplyMainAssemblyPatches).
//   * Items menu, key items, A: the Return Pipe asks to warp home (gor_01), the Save Block key item saves (an
//     item save, include/ap/save_block.h); the menu closes.
//   * Journal map: with fast travel on, A on a visited area asks to warp to its arrival point; with the tracker,
//     X opens the node's check list (scroll with up/down or the stick, page with L/R, B or X closes). A hint line
//     shows which of the two the hovered node offers.
//   * Warps aren't offered in the scenes that can't be left (the Great Tree's chapter-2 rescue, chapter 5 before
//     Cortez's lair on Keelhaul Key, the train's last night).

#pragma once

#include <dolphin/types.h>

struct WindowWork;

// Called first by the game's winItemMain / winLogMain (win_item.c, win_log.c): TRUE when the AP handled the frame
// (the menu function returns *ret), FALSE for the game's own
BOOL ap_screens_WinItemMain(struct WindowWork* w, s32* ret);
BOOL ap_screens_WinLogMain(struct WindowWork* w, s32* ret);

/** At boot (ap_main_Init): ap_map_markers from the 93 dots and the seed's virtual nodes (tattles, recipes). */
void ap_screens_InitMarkers(void);
