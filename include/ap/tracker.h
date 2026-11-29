// AP: the in-game logic tracker (src/ap/ap_tracker.c, ported from TTYDAP rel/source/tracker.cpp;
// ap/archive/PLAN-mod-port.md phase 4).
//
// /mod/tracker.bin (worlds/ttyd/Tracker.py, "TRK2") holds the seed's regions, connections, locations and their
// rules as bytecode. Twice a second the tracker re-solves which locations are in logic from the pouch, the
// ever-obtained flags and the save flags; the map screen colours its markers by the result, the tracker screen lists
// a node's locations, and with panel hints the flipping floor panels are tinted by their check's status.

#pragma once

#include <dolphin/types.h>
#include "ap/lowmem.h"

struct AnimationPose;
struct MapObjectEntry;

// A location's status (the tracker screen's rows, the panel tints)
#define AP_LOC_CHECKED 0
#define AP_LOC_AVAILABLE 1
#define AP_LOC_OUT_OF_LOGIC 2

// The ever-obtained ledger the client reads too: GSWF(AP_EVER_FLAG_BASE + item) once an item has been held, and
// count bytes for the items logic counts (TTYDClient.py)
#define AP_EVER_FLAG_BASE 6600
#define AP_EVER_GSW_STAR_PIECE 1801

// The map's markers (win_log.c TubuDt): ap_map_markers is the 93 dots plus the seed's virtual nodes (tattles,
// recipes), filled at boot (src/ap/ap_screens.c); win_log.c's mapGX / winLogMain draw and read it
typedef struct ApMapMarker {
    s16 x;
    s16 y;
    u8 big; // a location (not a trail dot)
    u8 type;
    u16 progress;
    const char* map; // the map prefix ("gor"), or a virtual node ("tattle", "cook")
} ApMapMarker;
AP_STATIC_ASSERT(map_marker_size, sizeof(ApMapMarker) == 0xC);
#define MAP_MARKER_COUNT 95
#define MAP_MARKER_VANILLA_COUNT 93 // tubuDt
extern ApMapMarker ap_map_markers[MAP_MARKER_COUNT];
// win_log.c (AP_MOD): its tubuDt, the 93 vanilla dots (with the AP fast-travel nodes)
const void* ap_winLogTubuDt(void);

/** An item was granted (pouchGetItem, from the mod): records it in the ever-obtained ledger. */
void ap_tracker_RecordItemObtained(s32 item);
/** Cooksanity's unlock index of an item (GSWF(6460 + it)), -1 if it is no ingredient. */
s32 ap_tracker_IngredientIndex(s32 item);
/** Per frame in the field (the mod's update): the solver, at most every 30 frames, and the panel overlays. */
void ap_tracker_PanelOverlayTick(void);
/** tracker.bin is loaded and the tracker setting is on (the tracker screen may open). */
BOOL ap_tracker_Ready(void);
/** The tracker screen's rows for a map node (a marker's map prefix): available, then out of logic, then
 *  checked. Returns the row count. */
s32 ap_tracker_BuildNodeList(const char* prefix);
/** A row of the last list: the location's name and AP_LOC_* status; FALSE past the end. */
BOOL ap_tracker_GetListRow(s32 row, const char** name, u8* status);
/** Forgets the tinted panels (a map REL was unlinked: its poses may be reused). */
void ap_tracker_ClearPanelTints(void);

// The game's code calls these (evt_mobj.c mobj_kururing_floor, animdrv.c _animPoseDrawMtx)
void ap_tracker_KururingFloor(struct MapObjectEntry* mobj);
void ap_tracker_PoseDraw(struct AnimationPose* pose);
