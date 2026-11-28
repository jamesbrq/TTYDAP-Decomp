// AP: the in-game logic tracker (include/ap/tracker.h; ap/PLAN-mod-port.md phase 4). Ported from TTYDAP
// rel/source/tracker.cpp: its two hooks (mobj_kururing_floor, _animPoseDrawMtx) are now calls from those functions.

#include "ap/tracker.h"
#include "ap/lowmem.h"
#include "ap/state.h"
#include "driver/animdrv.h"
#include "driver/camdrv.h"
#include "driver/dispdrv.h"
#include "driver/mobjdrv.h"
#include "driver/seqdrv.h"
#include "driver/swdrv.h"
#include "mario/mario_pouch.h"
#include "memory.h"
#include <dolphin/dvd.h>
#include <dolphin/gx.h>
#include <string.h>

// Bytecode ops and the file layout are worlds/ttyd/Tracker.py's
enum {
    OP_TRUE = 0x00,
    OP_FALSE = 0x01,
    OP_AND = 0x02,
    OP_OR = 0x03,
    OP_HAS = 0x04,
    OP_REACH_LOC = 0x05,
    OP_REACH_REGION = 0x06,
    OP_COUNT_LOCS = 0x07,
    OP_COUNT_ITEMS = 0x08,
};

#define STARS_PSEUDO_ITEM 0x7F00
#define NO_RULE 0xFFFF
#define LOC_ENTRY_SIZE 12
#define NODE_ENTRY_SIZE 16
#define TATTLE_LOCATION_COUNT 124
#define TATTLE_GSWF_BASE 0x117A
#define SOLVE_INTERVAL_FRAMES 30
#define MAX_REGIONS 64
#define ITEM_CACHE_SIZE 512
#define MAX_LIST_ROWS 512
#define MAX_PANEL_TINTS 16
#define INGREDIENT_FLAG_BASE 6460 // Cooksanity: GSWF(base + k) once ingredient k is unlocked (OWR.cpp, gor_01)
#define DAZZLE_PURCHASES_GSW 1726

// The tracker's map marker textures, appended to win.tpl by the apworld (each one's blink frame is one before)
#define TEX_NODE_RED 194       // remaining checks out of logic
#define TEX_NODE_GREEN 196     // checks available
#define TEX_NODE_GOOMBELLA 198 // the tattle node
#define TEX_NODE_COOKBOOK 200  // the cooking node
#define TEX_NODE_GREY 202      // every location checked

// The map's markers (win_log.c TubuDt ap_map_markers[95]) and their textures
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
extern ApMapMarker ap_map_markers[MAP_MARKER_COUNT];
extern u16 win_map_marker_tex[MAP_MARKER_COUNT];

// Items whose count logic takes from a GSW ever-counter (the most ever held), not the pouch
typedef struct EverCounter {
    u16 item;
    u16 gsw;
} EverCounter;
static const EverCounter everCounters[] = {
    {ITEM_STAR_PIECE, AP_EVER_GSW_STAR_PIECE},
    {38, 1802}, // Palace Key (Tower)
    {12, 1803}, // Castle Key
    {46, 1804}, // Palace Key
    {73, 1805}, // Wedding Ring
};
#define EVER_COUNTER_COUNT ((s32)(sizeof(everCounters) / sizeof(everCounters[0])))

// Cooksanity's ingredients, in unlock-flag order (TTYDAP rel_patch_definitions.h ap_cooking::kIngredientIds)
static const s16 ingredientIds[] = {
    // the 27 base ingredients
    ITEM_SHOOTING_STAR, ITEM_ICE_STORM, ITEM_FIRE_FLOWER, ITEM_VOLT_SHROOM, ITEM_RUIN_POWDER, ITEM_COURAGE_SHELL,
    ITEM_MUSHROOM, ITEM_SUPER_SHROOM, ITEM_ULTRA_SHROOM, ITEM_LIFE_SHROOM, ITEM_TASTY_TONIC, ITEM_HONEY_SYRUP,
    ITEM_MAPLE_SYRUP, ITEM_JAMMIN_JELLY, ITEM_SLOW_SHROOM, ITEM_POINT_SWAP, ITEM_WHACKA_BUMP, ITEM_COCONUT,
    ITEM_DRIED_BOUQUET, ITEM_MYSTIC_EGG, ITEM_GOLDEN_LEAF, ITEM_KEEL_MANGO, ITEM_FRESH_PASTA, ITEM_CAKE_MIX,
    ITEM_HOT_SAUCE, ITEM_TURTLEY_LEAF, ITEM_PEACHY_PEACH,
    // the 10 dishes that are ingredients too
    ITEM_SHROOM_FRY, ITEM_SPICY_SOUP, ITEM_ZESS_DINNER, ITEM_SNOW_BUNNY, ITEM_COCONUT_BOMB, ITEM_EGG_BOMB,
    ITEM_POISON_SHROOM, ITEM_MANGO_DELIGHT, ITEM_COUPLES_CAKE, ITEM_INKY_SAUCE,
};
AP_STATIC_ASSERT(ingredient_count, sizeof(ingredientIds) / sizeof(ingredientIds[0]) == 37);

static u8* bin;
static BOOL loadTried;
static u16 numRegions;
static u16 numLocs;
static u16 numConns;
static u16 numNodes;
static const u8* locs;
static const u8* conns;
static const u8* nodes;
static const u8* rules;
static const u8* strings;
static const u8* tattle;

static u8 regionOk[MAX_REGIONS];
static u8* locOk;      // in logic
static u8* locChecked; // already collected
static s16 itemCache[ITEM_CACHE_SIZE];
static s32 solveCooldown;

static u16 list[MAX_LIST_ROWS]; // the tracker screen's rows: location indices
static s32 listCount;

typedef struct PanelTint {
    AnimationPose* pose;
    MapObjectEntry* mobj;
    u32 rgba;
} PanelTint;
static PanelTint panelTints[MAX_PANEL_TINTS];
static s32 panelTintCount;

static const APSettings* settings(void) {
    ApState* state = ap_state();

    return state != NULL ? state->apSettings : NULL;
}

static u16 rd16(const u8* p) {
    return (u16)((p[0] << 8) | p[1]);
}

static u32 rd32(const u8* p) {
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static BOOL ensureLoaded(void) {
    DVDFileInfo file;
    u32 size;
    u32 aligned;
    u8* buffer;
    s32 read;

    if (bin != NULL) {
        return TRUE;
    }
    if (loadTried) {
        return FALSE;
    }
    loadTried = TRUE;
    if (!DVDOpen("/mod/tracker.bin", &file)) {
        return FALSE;
    }
    size = file.length;
    aligned = (size + 31) & ~31;
    buffer = (u8*)__memAlloc(HEAP_DEFAULT, aligned);
    if (buffer == NULL) {
        DVDClose(&file);
        return FALSE;
    }
    read = DVDReadPrio(&file, buffer, (s32)aligned, 0, 0);
    DVDClose(&file);
    if (read <= 0 || size < 36 || memcmp(buffer, "TRK2", 4) != 0) {
        __memFree(HEAP_DEFAULT, buffer);
        return FALSE;
    }
    numRegions = rd16(buffer + 4);
    numLocs = rd16(buffer + 6);
    numConns = rd16(buffer + 8);
    numNodes = rd16(buffer + 10);
    locs = buffer + rd32(buffer + 12);
    conns = buffer + rd32(buffer + 16);
    nodes = buffer + rd32(buffer + 20);
    rules = buffer + rd32(buffer + 24);
    strings = buffer + rd32(buffer + 28); // the location names
    tattle = buffer + rd32(buffer + 32);
    if (numRegions > MAX_REGIONS) {
        __memFree(HEAP_DEFAULT, buffer);
        return FALSE;
    }
    locOk = (u8*)__memAlloc(HEAP_DEFAULT, numLocs * 2);
    if (locOk == NULL) {
        __memFree(HEAP_DEFAULT, buffer);
        return FALSE;
    }
    locChecked = locOk + numLocs;
    bin = buffer;
    return TRUE;
}

static s32 ingredientIndex(s32 item) {
    s32 k;

    for (k = 0; k < (s32)(sizeof(ingredientIds) / sizeof(ingredientIds[0])); k++) {
        if (ingredientIds[k] == item) {
            return k;
        }
    }
    return -1;
}

static s32 partnerJoined(s32 slot) {
    return (pouchGetPtr()->partyData[slot].flags & 1) ? 1 : 0;
}

/** How many of an item logic counts as owned. */
static s32 itemCount(u16 item) {
    // Dazzle's lifetime Star Pieces: the pouch plus what the completed purchases cost
    static const s32 dazzleSpent[] = {0, 1, 3, 6, 10, 14, 18, 23, 29, 35, 42, 50, 60, 70, 85, 100};
    PouchData* pouch = pouchGetPtr();
    s32 ingredient = ingredientIndex(item);
    s32 count;
    s32 i;

    // Cooksanity's ingredient menu uses the permanent unlocks, not the inventory or the ever-owned items
    if (settings()->cooksanity && ingredient >= 0) {
        return swGet(INGREDIENT_FLAG_BASE + ingredient) ? 1 : 0;
    }
    switch (item) {
        case STARS_PSEUDO_ITEM: // crystal stars held
            count = 0;
            for (i = 114; i <= 120; i++) {
                if (pouchCheckItem(i) > 0) {
                    count++;
                }
            }
            return count;
        case 6: // Progressive Boots: N owned = pouch level N + 1
            count = pouchGetJumpLv();
            return count > 0 ? count - 1 : 0;
        case 9: // Progressive Hammer
            count = pouchGetHammerLv();
            return count > 0 ? count - 1 : 0;
        case 55: // Goombella
            return partnerJoined(1);
        case 56: // Koops
            return partnerJoined(2);
        case 57: // Flurrie
            return partnerJoined(5);
        case 58: // Yoshi
            return partnerJoined(4);
        case 59: // Vivian
            return partnerJoined(6);
        case 111: // Bobbery
            return partnerJoined(3);
        case 112: // Ms. Mowz
            return partnerJoined(7);
        case 87: // Shine Sprite
            return pouch->shineSpriteCount;
    }
    // Randomized Dazzle sells its rewards in order: rebuild the lifetime total from the pouch and the purchases,
    // so an inflated saved ever-counter can't unlock later rewards
    if (item == ITEM_STAR_PIECE && settings()->dazzle > 1) {
        s32 purchases = swByteGet(DAZZLE_PURCHASES_GSW);
        if (purchases < 0) {
            purchases = 0;
        }
        if (purchases > 15) {
            purchases = 15;
        }
        return pouch->starPieceCount + dazzleSpent[purchases];
    }
    // the Star Piece is a pouch counter, not in the item arrays
    count = item == ITEM_STAR_PIECE ? pouch->starPieceCount : pouchCheckItem(item);
    for (i = 0; i < EVER_COUNTER_COUNT; i++) {
        if (everCounters[i].item == item) {
            s32 ever = swByteGet(everCounters[i].gsw);
            return ever > count ? ever : count;
        }
    }
    if (count == 0 && item >= 1 && item < 256 && swGet(AP_EVER_FLAG_BASE + item)) {
        count = 1;
    }
    return count;
}

void ap_tracker_RecordItemObtained(s32 item) {
    s32 i;

    if (item < 1 || item > 255) {
        return;
    }
    swSet(AP_EVER_FLAG_BASE + item);
    for (i = 0; i < EVER_COUNTER_COUNT; i++) {
        if (everCounters[i].item == item) {
            s32 v = swByteGet(everCounters[i].gsw);
            if (v < 255) {
                swByteSet(everCounters[i].gsw, v + 1);
            }
        }
    }
}

static s32 cachedItemCount(u16 item) {
    s32 count;

    if (item >= ITEM_CACHE_SIZE) {
        return itemCount(item);
    }
    if (itemCache[item] < 0) {
        count = itemCount(item);
        itemCache[item] = (s16)(count > 0x7FFF ? 0x7FFF : count);
    }
    return itemCache[item];
}

static BOOL evalAt(const u8** pc) {
    u8 op = *(*pc)++;
    u8 n;
    u8 k;
    u8 count;
    u8 i;
    BOOL result;

    switch (op) {
        case OP_TRUE:
            return TRUE;
        case OP_FALSE:
            return FALSE;
        case OP_AND:
        case OP_OR:
            n = *(*pc)++;
            result = op == OP_AND;
            for (i = 0; i < n; i++) {
                BOOL sub = evalAt(pc);
                result = op == OP_AND ? (result && sub) : (result || sub);
            }
            return result;
        case OP_HAS: {
            u16 item = rd16(*pc);
            u16 need = rd16(*pc + 2);
            *pc += 4;
            return cachedItemCount(item) >= (s32)need;
        }
        case OP_REACH_LOC: {
            u16 idx = rd16(*pc);
            *pc += 2;
            return idx < numLocs && locOk[idx] != 0;
        }
        case OP_REACH_REGION: {
            u8 idx = *(*pc)++;
            return idx < numRegions && regionOk[idx] != 0;
        }
        case OP_COUNT_LOCS:
            n = (*pc)[0];
            k = (*pc)[1];
            *pc += 2;
            count = 0;
            for (i = 0; i < n; i++) {
                u16 idx = rd16(*pc);
                *pc += 2;
                if (idx < numLocs && locOk[idx]) {
                    count++;
                }
            }
            return count >= k;
        case OP_COUNT_ITEMS:
            n = (*pc)[0];
            k = (*pc)[1];
            *pc += 2;
            count = 0;
            for (i = 0; i < n; i++) {
                u16 item = rd16(*pc);
                *pc += 2;
                if (cachedItemCount(item) >= 1) {
                    count++;
                }
            }
            return count >= k;
        default:
            return FALSE; // an unknown op fails closed and stops this rule
    }
}

static BOOL evalRule(u16 ruleOffset) {
    const u8* pc;

    if (ruleOffset == NO_RULE) {
        return TRUE;
    }
    pc = rules + ruleOffset;
    return evalAt(&pc);
}

static BOOL locationChecked(const u8* entry) {
    u8 gswType = entry[5];
    u16 gswId = rd16(entry + 6);
    u8 gswValue = entry[8];

    switch (gswType) {
        case 0: // a GSW byte
            return swByteGet(gswId) >= gswValue;
        case 1: // a GSWF
            return swGet(gswId);
        case 2: { // a tattle: any of its units' monosiri flags
            const u8* rec = tattle + TATTLE_LOCATION_COUNT * 2 + rd16(tattle + gswId * 2);
            u8 numUnits = rec[0];
            u8 i;
            for (i = 0; i < numUnits; i++) {
                if (swGet(TATTLE_GSWF_BASE + rec[1 + i])) {
                    return TRUE;
                }
            }
            return FALSE;
        }
        default: // not detectable
            return FALSE;
    }
}

static void solve(void) {
    BOOL changed = TRUE;
    u16 i;

    memset(itemCache, 0xFF, sizeof(itemCache)); // -1: not cached
    memset(regionOk, 0, sizeof(regionOk));
    memset(locOk, 0, numLocs);
    regionOk[0] = 1; // Menu
    for (i = 0; i < numLocs; i++) {
        locChecked[i] = locationChecked(locs + i * LOC_ENTRY_SIZE) ? 1 : 0;
    }
    while (changed) {
        changed = FALSE;
        for (i = 0; i < numConns; i++) {
            const u8* conn = conns + i * 4;
            if (regionOk[conn[0]] && !regionOk[conn[1]] && evalRule(rd16(conn + 2))) {
                regionOk[conn[1]] = 1;
                changed = TRUE;
            }
        }
        for (i = 0; i < numLocs; i++) {
            const u8* entry = locs + i * LOC_ENTRY_SIZE;
            if (locOk[i] || (entry[9] & 1)) { // done, or disabled
                continue;
            }
            if (regionOk[entry[4]] && evalRule(rd16(entry + 2))) {
                locOk[i] = 1;
                changed = TRUE;
            }
        }
    }
}

/** A map node by prefix; unknown prefixes fast-travel to Rogueport, so they get its node. */
static const u8* findNode(const char* prefix) {
    const u8* gorNode = NULL;
    u16 i;

    for (i = 0; i < numNodes; i++) {
        const u8* entry = nodes + i * NODE_ENTRY_SIZE;
        if (strncmp((const char*)entry, prefix, 7) == 0) {
            return entry;
        }
        if (strncmp((const char*)entry, "gor", 7) == 0) {
            gorNode = entry;
        }
    }
    return gorNode;
}

static BOOL nodeContainsRegion(const u8* node, u8 region) {
    u8 count = node[8];
    u8 j;

    for (j = 0; j < count && j < 6; j++) {
        if (node[9 + j] == region) {
            return TRUE;
        }
    }
    return FALSE;
}

static u8 locationStatus(u16 idx) {
    if (locChecked[idx]) {
        return AP_LOC_CHECKED;
    }
    return locOk[idx] ? AP_LOC_AVAILABLE : AP_LOC_OUT_OF_LOGIC;
}

/** The map marker texture for a node: green with checks in logic, grey when done, red otherwise; -1 keeps the
 *  vanilla marker. */
static s32 nodeTexture(const char* prefix) {
    const u8* node = findNode(prefix);
    u16 total = 0;
    u16 checked = 0;
    u16 available = 0;
    u16 i;

    if (node == NULL) {
        return -1;
    }
    for (i = 0; i < numLocs; i++) {
        const u8* entry = locs + i * LOC_ENTRY_SIZE;
        if ((entry[9] & 1) || !nodeContainsRegion(node, entry[10])) { // disabled, or not shown on this node
            continue;
        }
        total++;
        if (locChecked[i]) {
            checked++;
        } else if (locOk[i]) {
            available++;
        }
    }
    if (available > 0) {
        return TEX_NODE_GREEN;
    }
    return total > 0 && checked == total ? TEX_NODE_GREY : TEX_NODE_RED;
}

static void updateMarkerTextures(void) {
    s32 i;

    for (i = 0; i < MAP_MARKER_COUNT; i++) {
        const ApMapMarker* marker = &ap_map_markers[i];
        s32 tex;
        if (!marker->big || marker->map == NULL) {
            continue;
        }
        if (strncmp(marker->map, "tattle", 7) == 0) {
            win_map_marker_tex[i] = TEX_NODE_GOOMBELLA;
            continue;
        }
        if (strncmp(marker->map, "cook", 7) == 0) {
            win_map_marker_tex[i] = TEX_NODE_COOKBOOK;
            continue;
        }
        tex = nodeTexture(marker->map);
        if (tex >= 0) {
            win_map_marker_tex[i] = (u16)tex;
        }
    }
}

static void tick(void) {
    const APSettings* s = settings();

    // panel hints need the solver even with the tracker screen off
    if (s == NULL || (!s->tracker && !s->panelHints) || !ensureLoaded()) {
        return;
    }
    if (solveCooldown > 0) {
        solveCooldown--;
        return;
    }
    solve();
    if (s->tracker) {
        updateMarkerTextures();
    }
    solveCooldown = SOLVE_INTERVAL_FRAMES;
}

BOOL ap_tracker_Ready(void) {
    const APSettings* s = settings();

    return bin != NULL && s != NULL && s->tracker;
}

s32 ap_tracker_BuildNodeList(const char* prefix) {
    const u8* node;
    u8 group;
    u16 i;

    listCount = 0;
    if (bin == NULL || prefix == NULL || (node = findNode(prefix)) == NULL) {
        return 0;
    }
    // grouped by status, actionable rows first; file order within a group
    for (group = AP_LOC_AVAILABLE;;) {
        for (i = 0; i < numLocs && listCount < MAX_LIST_ROWS; i++) {
            const u8* entry = locs + i * LOC_ENTRY_SIZE;
            if (!(entry[9] & 1) && nodeContainsRegion(node, entry[10]) && locationStatus(i) == group) {
                list[listCount++] = i;
            }
        }
        if (group == AP_LOC_AVAILABLE) {
            group = AP_LOC_OUT_OF_LOGIC;
        } else if (group == AP_LOC_OUT_OF_LOGIC) {
            group = AP_LOC_CHECKED;
        } else {
            break;
        }
    }
    return listCount;
}

BOOL ap_tracker_GetListRow(s32 row, const char** name, u8* status) {
    const u8* entry;

    if (bin == NULL || row < 0 || row >= listCount) {
        return FALSE;
    }
    entry = locs + list[row] * LOC_ENTRY_SIZE;
    *name = (const char*)(strings + rd16(entry));
    *status = locationStatus(list[row]);
    return TRUE;
}

/** A flip panel's check status by its GSWF: checked is read live, availability is the last solve's; 0xFF for
 *  none (or disabled in this seed). */
static u8 statusByGswf(u16 gswf) {
    u16 i;

    if (bin == NULL) {
        return 0xFF;
    }
    for (i = 0; i < numLocs; i++) {
        const u8* entry = locs + i * LOC_ENTRY_SIZE;
        if (entry[5] != 1 || rd16(entry + 6) != gswf) {
            continue;
        }
        if (entry[9] & 1) {
            return 0xFF;
        }
        if (swGet(gswf)) {
            return AP_LOC_CHECKED;
        }
        return locOk[i] ? AP_LOC_AVAILABLE : AP_LOC_OUT_OF_LOGIC;
    }
    return 0xFF;
}

static u32 rgbaOf(GXColor c) {
    return ((u32)c.r << 24) | ((u32)c.g << 16) | ((u32)c.b << 8) | c.a;
}

/** TRUE when the pose is newly tinted or its colour changed. */
static BOOL setPanelTint(AnimationPose* pose, GXColor color) {
    u32 rgba = rgbaOf(color);
    s32 i;

    for (i = 0; i < panelTintCount; i++) {
        if (panelTints[i].pose == pose) {
            if (panelTints[i].rgba == rgba) {
                return FALSE;
            }
            panelTints[i].rgba = rgba;
            return TRUE;
        }
    }
    if (panelTintCount >= MAX_PANEL_TINTS) {
        return FALSE;
    }
    panelTints[panelTintCount].pose = pose;
    panelTints[panelTintCount].mobj = NULL;
    panelTints[panelTintCount].rgba = rgba;
    panelTintCount++;
    return TRUE;
}

static void removePanelTint(AnimationPose* pose) {
    s32 i;

    for (i = 0; i < panelTintCount; i++) {
        if (panelTints[i].pose == pose) {
            panelTints[i] = panelTints[--panelTintCount];
            return;
        }
    }
}

void ap_tracker_ClearPanelTints(void) {
    panelTintCount = 0;
}

#define PANEL_QUAD_HALF 30.0f
#define PANEL_QUAD_Y_OFFSET 0.8f
#define PANEL_QUAD_ALPHA 0x78
#define MATERIAL_FLAG_EVT_COLOR 0x40 // animPoseSetMaterialEvtColor's colour is blended in
#define EVT_GSWF_BASE 0xF8405B80     // an evt GSWF(0) variable

static BOOL idleAnim(s32 poseId) {
    AnimTableEntry* anim = animPoseGetCurrentAnim(poseId);

    return anim != NULL && strcmp(anim->name, "S_1") == 0;
}

/** An idle panel draws nothing (its pose only draws once the flip starts): its tint is a translucent quad over
 *  the panel's floor area. */
static void kururingTintDisp(CameraId cameraId, void* param) {
    MapObjectEntry* mobj = (MapObjectEntry*)param;
    AnimationPose* pose;
    u32 rgba = 0;
    f32 x;
    f32 y;
    f32 z;
    s32 i;

    (void)cameraId;
    // only while the panel is idle: a flipping panel draws (tinted) itself, and the quad would float over the hole
    if (!idleAnim(mobj->poseId)) {
        return;
    }
    pose = animPoseGetAnimPosePtr(mobj->poseId);
    for (i = 0; i < panelTintCount; i++) {
        if (panelTints[i].pose == pose) {
            rgba = panelTints[i].rgba;
            break;
        }
    }
    if (rgba == 0) {
        return;
    }
    x = mobj->position.x;
    y = mobj->position.y + PANEL_QUAD_Y_OFFSET;
    z = mobj->position.z;
    GXLoadPosMtxImm(camGetPtr(CAMERA_3D)->view, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT7, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT7, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_NONE);
    GXBegin(GX_QUADS, GX_VTXFMT7, 4);
    GXPosition3f32(x - PANEL_QUAD_HALF, y, z - PANEL_QUAD_HALF);
    GXColor4u8(rgba >> 24, rgba >> 16, rgba >> 8, PANEL_QUAD_ALPHA);
    GXPosition3f32(x + PANEL_QUAD_HALF, y, z - PANEL_QUAD_HALF);
    GXColor4u8(rgba >> 24, rgba >> 16, rgba >> 8, PANEL_QUAD_ALPHA);
    GXPosition3f32(x + PANEL_QUAD_HALF, y, z + PANEL_QUAD_HALF);
    GXColor4u8(rgba >> 24, rgba >> 16, rgba >> 8, PANEL_QUAD_ALPHA);
    GXPosition3f32(x - PANEL_QUAD_HALF, y, z + PANEL_QUAD_HALF);
    GXColor4u8(rgba >> 24, rgba >> 16, rgba >> 8, PANEL_QUAD_ALPHA);
}

void ap_tracker_PoseDraw(AnimationPose* pose) {
    s32 i;

    // the paper draw paths white the event colour out: put a tinted panel's back
    for (i = 0; i < panelTintCount; i++) {
        if (panelTints[i].pose == pose) {
            if (pose->materialFlag & MATERIAL_FLAG_EVT_COLOR) {
                u32 rgba = panelTints[i].rgba;
                pose->materialColor.r = (u8)(rgba >> 24);
                pose->materialColor.g = (u8)(rgba >> 16);
                pose->materialColor.b = (u8)(rgba >> 8);
                pose->materialColor.a = (u8)rgba;
            }
            return;
        }
    }
}

// The panel colours (the tracker screen's row colours)
static const GXColor tintChecked = {0x9A, 0x9A, 0x9A, 0xFF};
static const GXColor tintAvailable = {0x66, 0xEE, 0x66, 0xFF};
static const GXColor tintOutOfLogic = {0xFA, 0x80, 0x72, 0xFF};

void ap_tracker_KururingFloor(MapObjectEntry* mobj) {
    const APSettings* s = settings();
    u32 rawFlag;
    u32 gswf;
    GXColor tint;
    AnimationPose* pose;
    s32 i;

    if (s == NULL || !s->panelHints) {
        return;
    }
    rawFlag = (u32)mobj->flagVar;
    gswf = rawFlag - EVT_GSWF_BASE;
    if (mobj->poseId < 0 || rawFlag < EVT_GSWF_BASE || gswf >= 0x8000) {
        return;
    }
    pose = animPoseGetAnimPosePtr(mobj->poseId);
    switch (statusByGswf((u16)gswf)) {
        case AP_LOC_CHECKED:
            tint = tintChecked;
            break;
        case AP_LOC_AVAILABLE:
            tint = tintAvailable;
            break;
        case AP_LOC_OUT_OF_LOGIC:
            tint = tintOutOfLogic;
            break;
        default:
            // unknown: the vanilla look, without the blend stage
            animPoseSetMaterialFlagOff(mobj->poseId, MATERIAL_FLAG_EVT_COLOR);
            removePanelTint(pose);
            return;
    }
    animPoseSetMaterialFlagOn(mobj->poseId, MATERIAL_FLAG_EVT_COLOR);
    animPoseSetMaterialEvtColor(mobj->poseId, tint);
    if (setPanelTint(pose, tint) && idleAnim(mobj->poseId)) {
        animPoseSetAnim(mobj->poseId, "S_1", TRUE); // redraw with the new colour
    }
    for (i = 0; i < panelTintCount; i++) {
        if (panelTints[i].pose == pose) {
            panelTints[i].mobj = mobj;
        }
    }
}

void ap_tracker_PanelOverlayTick(void) {
    s32 i;

    // the mobj mains stop during pauses, talks and events: the overlays are queued from the always-running update
    if (seqGetSeq() != SEQ_GAME) {
        return;
    }
    tick();
    for (i = 0; i < panelTintCount; i++) {
        if (panelTints[i].mobj != NULL) {
            dispEntry(CAMERA_3D, 0.0f, DISP_MODE_CUSTOM_MID, kururingTintDisp, panelTints[i].mobj);
        }
    }
}
