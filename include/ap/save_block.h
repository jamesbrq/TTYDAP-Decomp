// AP: the item save block (src/ap/ap_save_block.c, ported from TTYDAP rel/source/SaveBlock.cpp): a save made from
// an item while Mario is inside a building is written with Mario at that building's exterior door, so loading it
// doesn't put him inside a room whose interior isn't shown.

#pragma once

#include <dolphin/types.h>
#include "evt/evt_cmd.h"

/** Forgets the current map's door interiors (map change). */
void ap_save_block_ResetMap(void);

/** door_entry's AP part (evt_door.c): records the door's interior after the game's setup. */
void ap_save_block_DoorEntry(EventEntry* event);

/** evt_door_param's AP part (evt_door.c): records a mode-3 door's interior before the game's handling. */
void ap_save_block_DoorParam(EventEntry* event);

/** USER_FUNC(ap_save_block_SetItemSaveActive, on): whether the next save is an item save. */
USER_FUNC(ap_save_block_SetItemSaveActive);

/** cardWrite's copy of the global work (cardmgr.c): memcpy, then for an item save Mario's saved position moves to
 *  the exterior door of the interior he's in. */
void* ap_copySaveWork(void* dst, const void* src, u32 size);
