// AP: the Star Power display (include/ap/star_power.h; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP
// rel/source/OWR.cpp (DisplayStarPowerOrbs, DisplayStarPowerNumber, SetMaxSP).

#include "ap/star_power.h"
#include "driver/icondrv.h"
#include "icon_ids.h"
#include "mario/mario_pouch.h"
#include <dolphin/gx.h>
#include <dolphin/mtx.h>

// statuswindow.c (global under AP_MOD)
extern u16 gauge_back[8];
extern u16 gauge_wakka[16];
// mario_pouch.c: the game's pouchGetStarStone

void ap_star_power_DisplayOrbs(f32 x, f32 y, s32 starPower) {
    Vec pos;
    s32 maxStarPower = pouchGetMaxAP();
    s32 fullOrbs, remainder, partFrame;
    s32 i;
    u16 icon;

    pos.y = y;
    pos.z = 0.0f;
    if (maxStarPower > 800) {
        maxStarPower = 800;
    }
    if (starPower > maxStarPower) {
        starPower = maxStarPower;
    }
    if (starPower < 0) {
        starPower = 0;
    }
    fullOrbs = starPower / 100;
    remainder = starPower % 100;
    partFrame = remainder * 15 / 99;
    if (remainder > 0 && starPower > 0 && partFrame == 0) {
        partFrame = 1;
    }
    if (partFrame != 0) {
        pos.x = x + 32.0f * (f32)fullOrbs;
        iconDispGx(&pos, ICON_FLAG_2D, 1.0f, gauge_wakka[partFrame]);
    }

    // Grey orbs up to the maximum / 100 (rounded up, at most 8), the full ones in their star's colour
    pos.y += 12.0f;
    for (i = 0; i < (maxStarPower + 99) / 100; ++i) {
        pos.x = x + 32.0f * (f32)i;
        icon = i < fullOrbs ? gauge_back[i] : ICON_SP_ORB_EMPTY;
        iconDispGx(&pos, ICON_FLAG_2D, 1.0f, icon);
    }
}

BOOL ap_star_power_DisplayNumber(f32 hudY) {
    Mtx m;
    GXColor white;

    // Nothing before a Star Power is unlocked
    if (pouchGetMaxAP() <= 0) {
        return FALSE;
    }
    // Nor while the status window is off screen
    if (hudY < 100.0f || hudY > 330.0f) {
        return FALSE;
    }
    PSMTXTrans(m, 192.0f, hudY - 100.0f, 0.0f);
    white.r = 0xFF;
    white.g = 0xFF;
    white.b = 0xFF;
    white.a = 0xFF;
    iconNumberDispGx(m, pouchGetAP(), TRUE, white);
    return TRUE;
}

void ap_star_power_GetStarStone(u32 id, s32 maxSP) {
    PouchData* pouch = pouchGetPtr();
    s32 newMaxSP;

    newMaxSP = (s32)id * 100;
    if (newMaxSP < maxSP) {
        pouch->maximumSP = (s16)maxSP;
    }
}
