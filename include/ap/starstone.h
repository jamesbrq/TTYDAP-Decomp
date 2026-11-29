// AP: the Crystal Stars as AP items (src/ap/ap_starstone.c, ported from TTYDAP rel/source/AP/main.cpp;
// ap/archive/PLAN-mod-port.md phase 7). A star item picked up anywhere plays evt_sub_starstone turned to the side Mario
// faces, gives the star (or the AP item in its place) and its pickup script, then skips the intermission and checks
// the crystal-star goal; GSWF(6119) marks a scene started this way, GSW(1725) the side (0..3).

#pragma once

#include <dolphin/types.h>
#include "evt/evt_cmd.h"

struct ItemEntry;

/** itemMain, ITEM_MODE_GET: a Crystal Star (items 114..120) starts the mod's star scene; 1 if it took the item. */
s32 ap_starstone_ItemHandle(struct ItemEntry* item);
/** The power-up block's item: a Crystal Star in it turns to face Mario. */
void ap_starstone_PowerupBlkRotation(const char* itemName, s32 itemId);

// Scripts evt_sub_starstone runs (evt_sub.c)
extern EvtWord ap_starstone_item_handler[];      // the star into the pouch; LW(2) = 90, the label to continue at
extern EvtWord ap_starstone_cam_z[];             // the scene camera on the side Mario faces (GSW(1725))
extern EvtWord ap_starstone_interpolate_angle[]; // LW(9) = LW(3); LW(12) = the turn from Mario's facing
extern EvtWord ap_starstone_eff_z[];             // the effect 10 in front of the side Mario faces
extern EvtWord ap_starstone_item_z[];            // stone_bg, and the star's icon drawn in front
extern EvtWord ap_starstone_end_evt[];           // the mod's ending of a scene it started (GSWF(6119))
extern EvtWord ap_starstone_save_evt[];          // the intermission skip or the save: LW(1) 0 to go on
