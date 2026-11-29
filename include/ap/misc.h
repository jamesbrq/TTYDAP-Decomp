// AP: small pieces of the mod the game's code and the area scripts call (src/ap/ap_misc.c, ported from TTYDAP
// rel/source/AP/main.cpp; ap/archive/PLAN-mod-port.md phase 7).

#pragma once

#include <dolphin/types.h>
#include "ap/ap.h"
#include "ap/lowmem.h" // AP_STATIC_ASSERT
#include "evt/evt_cmd.h"

/** The Pit checkpoint's and the arena's number prompt (mod::owr::NumericInputData, OWR.cpp g_numericInput; the
 *  mod's message hooks fill it while a "<numselect>" window is up). */
typedef struct ApNumericInput {
    s32 window_id;     // 0x0
    s16 initialValue;  // 0x4
    s16 currentValue;  // 0x6
    s16 selectedValue; // 0x8
    s16 minValue;      // 0xA
    s16 maxValue;      // 0xC
    u8 stepSize;       // 0xE
    u8 active;         // 0xF (C++ bool)
} ApNumericInput;
AP_STATIC_ASSERT(numeric_input_size, sizeof(ApNumericInput) == 0x10);

/** BattleSetStockExp's EXP after a battle, scaled by the seed's EXP multiplier (percent). */
s32 ap_applyExpMultiplier(s32 exp);
/** evt_mobj_brick's kind: with the block visibility setting, hidden blocks are shown as their visible kind. */
s32 ap_getBlockVisibility(s32 brickType);

/** USER_FUNC(ap_irai_complete_item_get, item): a trouble's reward the AP way: the item appears at Mario as "irai_c"
 *  and is taken; done once it has been. */
USER_FUNC(ap_irai_complete_item_get);
/** USER_FUNC(ap_evt_msg_numselect, message, out): shows a "<numselect>" message and waits for the number picked. */
USER_FUNC(ap_evt_msg_numselect);
