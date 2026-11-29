// AP: the run timer and the run-integrity checks (src/ap/ap_rta.c; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP
// rel/source/OWR.cpp (the RTA timer and credits results, updatePaperModePersistence, MarioEntryHook, DVDMgrOpenHook).
//
// Save-persisted, in the GSW bytes (the client and the apworld's verification.py read them):
//   * GSW(1680-1695): the (still obfuscated) seed name, stamped the first frame a file is active; a stamp that no
//     longer matches AP_SEED_ADDR (a save copied from another seed) dirties the run.
//   * GSW(1696): the dirty flag, AP_RUN_DIRTY_* reasons (the client sets some too).
//   * GSW(1668-1671): wall seconds elapsed at the goal (0: not finished); GSW(1672-1675): the RTC when the file was
//     bound to the seed (0: unset).
//   * GSW(1796-1799): the run's frame counter, after the received-item index (GSW(1792-1795)).
//   * GSW(1800): Mario's paper mode (0 normal, 1 boat, 2 tube, 3 paper, 4 plane), restored on the next load.
// While a file is active (the logo, title and file select clear it) the counter ticks every frame and, once a
// second, is reconciled up to the RTC (loading screens and pauses count); an RTC jump outside a sequence change or
// disc read dirties the run. The timer shows bottom left (red with the reasons when dirty); in the credits the time,
// the seed and the verification code (FNV-1a, as verification.py) replace it. APSettings.rtaTimer gates the timer
// and its display; the seed stamp works either way.

#pragma once

#include <dolphin/types.h>

// GSW(1696) bits
#define AP_RUN_DIRTY_CROSS_SEED_SAVE 0x01  // save stamped with a different seed
#define AP_RUN_DIRTY_WALL_CLOCK_JUMP 0x02  // savestate load / emulator pause
#define AP_RUN_DIRTY_CLOCK_BEFORE_GEN 0x04 // RTC predates seed generation
#define AP_RUN_DIRTY_EXTERNAL_FLAGS 0x08   // flags written from outside the game
#define AP_RUN_DIRTY_EXTERNAL_ITEMS 0x10   // items delivered from outside the game

/** Per frame, first in the AP update: the file-active latch, the seed stamp, the timer; the paper mode. */
void ap_rta_Update(void);
/** Per frame, last in the AP update: the timer or the credits results. */
void ap_rta_Draw(void);
/** dvdmgr.c DVDMgrOpen: a disc read (its stall isn't a savestate). */
void ap_rta_OnDiscRead(void);
/** mario.c marioEntry, before the game's: the saved paper mode after a file load. */
void ap_rta_BeforeMarioEntry(void);
