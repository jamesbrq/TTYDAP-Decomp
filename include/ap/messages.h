// AP: the message side of the mod (src/ap/ap_messages.c; ap/archive/PLAN-mod-port.md phase 8a): msgSearch's replacements,
// the "<numselect>" number prompt, the badges' FP costs in their descriptions. Ported from TTYDAP
// rel/source/OWR.cpp (msgSearchHook, badgeFpDescription, MsgAnalizeHook, msgWindow_Entry_Hook, the numeric window).

#pragma once

#include <dolphin/types.h>
#include "ap/misc.h"
#include "memory.h"

/** The number prompt's state (mod::owr::g_numericInput): set while a "<numselect>" window is up. */
extern ApNumericInput ap_numericInput;
/** The badges' vanilla FP costs (index from ITEM_POWER_JUMP), recorded at boot before the badge FP randomizer
 *  changes them (the mod's ApplyItemDataTablePatches, init/OWR.cpp): mod::owr::g_badgeVanillaFp. */
#define AP_BADGE_FP_COUNT 89
extern s8 ap_badgeVanillaFp[AP_BADGE_FP_COUNT];

// The game's code calls these (msgdrv.c)
/** msgSearch: the AP's replacement lines, partner lines' fallbacks, badge FP costs. */
const char* ap_messages_Search(const char* tag);
/** msgAnalize: the game's parse, then a "<numselect min max initial step>" tag becomes a 0xFFF0 entry. */
void ap_messages_Analize(smartEntry* smart, char* msg);
/** msgWindow_Entry, with the window it opened: a message with a 0xFFF0 entry opens as the number prompt window. */
void ap_messages_WindowEntry(s32 windowId);
