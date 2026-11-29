// AP: the icons the apworld appends to icon.bin (data/icon.bsdiff4), after the game's own: JP has 536 icons, US and
// PAL 572 (include/icon_ids.h). The mod's IconType enum ended with them (TTYDAP rel/include/ttyd/icondrv.h,
// icondrv_jp.inc); ap/archive/PLAN-mod-port.md phase 8c.

#pragma once

#include "version.h"

#define AP_ICON_FIRST VERSION_PICK(0x218, 0x23C)
#define AP_ICON_AP_ITEM (AP_ICON_FIRST + 0)
#define AP_ICON_RETURN_PIPE (AP_ICON_FIRST + 1)
#define AP_ICON_WALRUS_WHISKERS (AP_ICON_FIRST + 2)
#define AP_ICON_COURAGE_SHELL_PACKAGE (AP_ICON_FIRST + 3)
#define AP_ICON_BATTLE_TRUNK_PACK (AP_ICON_FIRST + 4)
#define AP_ICON_SAVE_BLOCK (AP_ICON_FIRST + 5)
