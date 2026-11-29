// AP: the music options (src/ap/ap_sound.c; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP rel/source/OWR.cpp
// (psndBGMOn_f_d_Hook) and init/OWR.cpp (ApplyMainAssemblyPatches' music shuffle).
//   * APSettings.music 1: only jingles play (BGM_FF_* but Doopliss's looping theme, the battle win and lose
//     fanfares); every other BGM request is dropped.
//   * APSettings.music 2: the BGM names are shuffled among the table's entries at boot (seeded by the seed), so
//     every request plays another track; the jingles, the title, credits and a few cutscene tracks keep theirs.
// The ghosts' sound replay (__psndSFXOn / psndSFXOff) is called from pmario_sound.c directly (include/ap/ghosts.h).

#pragma once

#include <dolphin/types.h>

/** psndBGMOn_f_d: whether the request (a psbgmlist index, or a name) plays. */
BOOL ap_sound_BGMAllowed(const char* bgm);
/** At boot (ap_main_Init): the music shuffle. */
void ap_sound_ShuffleMusic(void);
