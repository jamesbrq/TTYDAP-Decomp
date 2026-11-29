// AP: the entrance randomizer and the area-visit flags (src/ap/ap_entrance.c; ap/archive/PLAN-mod-port.md phase 8c). Ported
// from TTYDAP rel/source/OWR.cpp (getDestination, entranceSequenceUpdate, setFirstVisitSW, kErFirstVisitRooms).
//   * warp.txt (loaded at boot into ApState.entranceData, src/ap/ap_state.c) maps a map and entrance to another;
//     seqSetSeq takes the map change there (not while fast travelling, nor outside a file). The Excess Express maps
//     match on their first six characters (rsh_01_a etc.), "null" is no entrance.
//   * Taking a Blooper pipe through a shuffled entrance marks the fight it would have gone through as done.
//   * GSWF(6300 + node): the fast-travel / tracker node of an area was visited. With the entrance randomizer only
//     the node's arrival room counts; otherwise any room of the area (the original rules).

#pragma once

#include <dolphin/types.h>

struct ApEntranceData;

/** The shuffled destination of srcMap / srcBero (NULL: "null"): TRUE and *outDestMap / *outDestBero (NULL: no
 *  entrance) if warp.txt has one. */
BOOL ap_entrance_GetDestination(struct ApEntranceData* entranceData, u32 count, const char* srcMap,
                                const char* srcBero, const char** outDestMap, const char** outDestBero);
/** seq_gameInit, as Mario: the visit flag of the map being entered. */
void ap_entrance_SetFirstVisit(const char* map);
