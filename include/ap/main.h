// AP: the AP code's boot and per-frame update (src/ap/ap_main.c; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP
// rel/source/mod.cpp (updateEarly, draw), init/main.cpp (initMain), init/OWR.cpp (the OWR constructor), the init
// gamePatches.cpp (the debug-mode patch: seq_title.c's work starts with it now) and OWR.cpp (OWR::Update).

#pragma once

#include <dolphin/types.h>

/** mariost.c marioStInit, where the game requests the logo (where the mod's entry ran): the state, the boot-time
 *  data (music, map markers, item table), the client mailboxes, the unit stubs, the ghosts and the font. */
void ap_main_Init(void);
/** mariost.c marioStMain, first: the AP update (the mod's updateEarly). */
void ap_main_StMain(void);
