// AP: the sequence and map-change rules (src/ap/ap_seq.c; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP
// rel/source/OWR.cpp (seqSetSeqHook, seq_gameInitHook, _load_Hook, logoSkip, OSLinkHook, OWR::SequenceInit,
// OWR::OnModuleLoaded, GSWF_ARR).
//   * seqSetSeq: the client's battle suppression, death link's game-over check, the entrance randomizer
//     (include/ap/entrance.h), the story fixes for maps reached out of order, the cutscene skips, the Pit's
//     checkpoints, the Excess Express phases, the Palace skip.
//   * seq_gameInit: the area-visit flags. _load: the per-map resets and the mod's message tables.
//   * The logo skips to the title; a linked area REL resets the per-area AP state.
//   * A new file (GSW(1700) still 0 at a map change): the AP start (story bytes, flags, partner, stats).

#pragma once

#include <dolphin/types.h>
#include "driver/seqdrv.h"

struct OSModuleInfo;

// Called by the game's code (seqdrv.c, seq_game.c, seq_mapchange.c, seq_logo.c)
/** seqSetSeq, first: the map and entrance to request (*map, *bero, rewritten in place); FALSE drops the request. */
BOOL ap_seq_SetSeq(SequenceType seq, const char** map, const char** bero);
/** seq_gameInit, first. */
void ap_seq_GameInit(SequenceWork* wp);
/** _load: first (the per-map resets) and last (the mod's message tables). */
void ap_seq_BeforeLoad(void);
void ap_seq_AfterLoad(void);
/** seq_logoMain, first. */
void ap_seq_LogoMain(SequenceWork* work);
/** OSLink.c OSLink: a REL was linked (result TRUE). */
void ap_seq_OnModuleLinked(struct OSModuleInfo* newModule);

/** Per frame (the AP update): a new file's AP start, once its first map change is under way. */
void ap_seq_NewFileSetup(void);
