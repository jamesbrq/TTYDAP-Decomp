// AP: the music options (include/ap/sound.h; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP rel/source/OWR.cpp
// (psndBGMOn_f_d_Hook) and init/OWR.cpp (ApplyMainAssemblyPatches' music shuffle, invalidParams).

#include "ap/sound.h"
#include "ap/state.h"
#include "pmario_sound.h"
#include "system.h"
#include <string.h>

#define PSBGM_COUNT 262  // psbgmlist (checked in pmario_sound.c)
#define PSBGM_FIRST_SHUFFLED 3

// MSL rand.c
void srand(unsigned long seed);
unsigned long ap_randGetSeed(void); // AP_MOD

// The BGM files the shuffle never moves (psbgmlist paths; "" is the unused slots). Compared by name, as the mod
// did: the strings live in main.dol and move with it.
static const char* const keptPaths[] = {
    "sound/stream/sys_opn1_32k", "sound/stream/evt_ed4_32k", "sound/stream/btl_sif1_32k", "sound/stream/btl_win1_32k",
    "sound/stream/btl_win2_32k", "sound/stream/evt_nok1_32k", "sound/stream/evt_gnb1_32k", "sound/stream/evt_gnb4_32k",
    "sound/stream/evt_gnb3_32k", "sound/stream/evt_hpy1_32k", "sound/stream/evt_usg1_32k", "sound/stream/evt_dim1_32k",
    "sound/stream/evt_rst1_32k", "sound/stream/evt_pik1_32k", "sound/stream/evt_fsg1_32k", "sound/stream/evt_okk1_32k",
    "sound/stream/evt_urn1_32k", "sound/stream/evt_tug1_32k", "sound/stream/evt_fmo1_32k", "sound/stream/evt_v3d1_32k",
    "sound/stream/ff_stg1_32k", "sound/stream/ff_get2_32k", "sound/stream/ff_get3_32k", "sound/stream/ff_get4_32k",
    "sound/stream/ff_get8_32k", "sound/stream/ff_get6_32k", "sound/stream/ff_get7_32k", "sound/stream/ff_stt1_32k",
    "sound/stream/ff_spr1_32k", "sound/stream/ff_spr2_32k", "sound/stream/ff_spr3_32k", "sound/stream/ff_adm1_32k",
    "sound/stream/ff_scs1_32k", "sound/stream/ff_slp1_32k", "sound/stream/ff_crs1_32k", "sound/stream/ff_tou1_32k",
    "sound/stream/ff_tou2_32k", "sound/stream/ff_tou3_32k", "sound/stream/ff_s_apr1_32k", "sound/stream/ff_w_apr1_32k",
    "sound/stream/ff_bok1_32k", "sound/stream/ff_map1_32k", "sound/stream/ff_dor1_32k", "sound/stream/ff_kpa1_32k",
    "sound/stream/ff_kpa2_32k", "sound/stream/ff_disc_set1_32k", "sound/stream/ff_pow1_32k",
    "sound/stream/ff_mail_chakusin3_32k", "", "sound/stream/sys_demo1_32k", "sound/stream/sys_demo2_32k",
    "sound/stream/evt_ed3_32k", "sound/stream/sys_stf1_32k", "sound/stream/btl_die1_32k", "sound/stream/evt_wlt1_32k",
};
#define KEPT_COUNT (sizeof(keptPaths) / sizeof(keptPaths[0]))

BOOL ap_sound_BGMAllowed(const char* bgm) {
    ApState* st = ap_state();
    u32 idOrName = (u32)bgm;
    const char* name;

    if (st == NULL || st->apSettings == NULL || st->apSettings->music != 1) {
        return TRUE;
    }
    // The game takes a non-negative track index or a high-address name pointer
    if ((s32)idOrName >= 0) {
        if (idOrName >= PSBGM_COUNT) {
            return FALSE;
        }
        name = psbgmlist[idOrName].name;
    } else {
        name = bgm;
    }
    if (name == NULL) {
        return FALSE;
    }
    // BGM_FF_ENV_RPL_APPEAR1 is Doopliss's looping theme, not a jingle: gra_00's ambush starts it and nothing stops it
    // until jin_04's rematch, since the map BGM that would replace it is the one being dropped here
    if (strncmp(name, "BGM_FF_", 7) == 0 && strcmp(name, "BGM_FF_ENV_RPL_APPEAR1") != 0) {
        return TRUE;
    }
    return strcmp(name, "BGM_BATTLE_WIN1") == 0 || strcmp(name, "BGM_BATTLE_WIN2") == 0 ||
           strcmp(name, "BGM_BATTLE_LOSE1") == 0;
}

void ap_sound_ShuffleMusic(void) {
    s32 validIndices[PSBGM_COUNT - PSBGM_FIRST_SHUFFLED];
    const char* names[PSBGM_COUNT - PSBGM_FIRST_SHUFFLED];
    s32 validCount = 0;
    unsigned long old;
    const char* path;
    const char* temp;
    s32 i, j;
    u32 k;

    if (ap_settings()->music != 2) {
        return;
    }
    old = ap_randGetSeed();
    srand(ap_settings()->musicSeed);

    for (i = PSBGM_FIRST_SHUFFLED; i < PSBGM_COUNT; i++) {
        path = psbgmlist[i].path;
        for (k = 0; k < KEPT_COUNT; k++) {
            if (path && strcmp(path, keptPaths[k]) == 0) {
                break;
            }
        }
        if (k == KEPT_COUNT) {
            validIndices[validCount++] = i;
        }
    }

    if (validCount > 1) {
        for (i = 0; i < validCount; i++) {
            names[i] = psbgmlist[validIndices[i]].name;
        }
        for (i = validCount - 1; i > 0; i--) {
            j = irand(i + 1);
            temp = names[i];
            names[i] = names[j];
            names[j] = temp;
        }
        for (i = 0; i < validCount; i++) {
            psbgmlist[validIndices[i]].name = names[i];
        }
    }

    srand(old);
}
