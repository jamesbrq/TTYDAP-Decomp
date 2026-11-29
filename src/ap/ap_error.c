// AP: the per-frame heap checks and on-screen error notes (include/ap/error.h; ap/archive/PLAN-mod-port.md phase 8a).
// Ported from TTYDAP rel/source/errorHandling.cpp (HeapCorruptionInfo, NpcNameToPtrErrorInfo,
// AnimPoseMainErrorInfo, checkHeaps, drawErrorMessages and the npcNameToPtr / animPoseMain hooks, now direct calls
// from npcdrv.c and animdrv.c).

#include "ap/error.h"
#include "ap/util.h"
#include "driver/animdrv.h"
#include "driver/npcdrv.h"
#include "memory.h"
#include "system.h"
#include <string.h>

// OSAlloc.c (AP_MOD): the heap table the mod read as OSAlloc_HeapArray / OSAlloc_NumHeaps
int ap_OSNumHeaps(void);
void* ap_OSHeapList(int heap, BOOL used, u32* size);
// memory.c
extern void* heapStart[HEAP_COUNT];
extern void* heapEnd[HEAP_COUNT];
#if !BATTLE_MAP_SUBHEAP
extern void* mapalloc_base_ptr;
#endif
// npcdrv.c / animdrv.c: the game's functions

/** OSAlloc.c's Cell (the mod's gc::os::ChunkInfo). */
typedef struct ApOSCell {
    struct ApOSCell* prev; // 0x0
    struct ApOSCell* next; // 0x4
    s32 size;              // 0x8
} ApOSCell;

/** An error counter shown for a while after it last counted (NpcNameToPtrErrorInfo, AnimPoseMainErrorInfo). */
typedef struct ApErrorCounter {
    u16 counter;
    u16 timer;
} ApErrorCounter;

static f32 errorTextPosY;
static ApErrorCounter npcNameToPtrError;
static ApErrorCounter animPoseMainError;

// HeapCorruptionInfo: this frame's report, allocated when the first corrupt list is found
static char* heapBuffer;
static s16 heapIndex;
static u16 heapBufferSize;

void ap_error_Init(void) {
    s32 totalLines = ap_OSNumHeaps() + 2;

#if !BATTLE_MAP_SUBHEAP
    totalLines += 1;
#endif
    heapBufferSize = (u16)((totalLines * 2) * 64);
    errorTextPosY = AP_ERROR_TEXT_DEFAULT_POS_Y;
}

static void freeHeapBuffer(void) {
    if (heapBuffer != NULL) {
        __memFree(HEAP_DEFAULT, heapBuffer);
        heapBuffer = NULL;
    }
}

static char* heapBufferEntry(u32 index) {
    if (heapBuffer == NULL) {
        heapBuffer = (char*)__memAlloc(HEAP_DEFAULT, heapBufferSize);
    }
    return &heapBuffer[index];
}

static BOOL heapIndexValid(void) {
    s32 index = heapIndex;

    return index >= 0 && index < 64 * heapBufferSize; // (sic: the mod's check)
}

static void drawHeapBuffer(void) {
    const f32 scale = 0.6f;
    const char* text = heapBuffer;
    f32 posY = errorTextPosY;

    ap_DrawString(text, -233.0f, errorTextPosY, 0xFFFFFFFF, scale);
    errorTextPosY = posY - ap_getTextMultilineIncrement(text, scale, 0);
    heapIndex = 0;
    freeHeapBuffer();
}

static void drawCounter(ApErrorCounter* info, const char* format) {
    const f32 scale = 0.6f;
    u32 timer = (u32)info->timer - 1;
    u32 counter;
    char buf[64];
    f32 posY;

    info->timer = (u16)timer;
    counter = info->counter;
    if (timer == 0) {
        info->counter = 0;
    }
    ap_util_snprintf(buf, sizeof(buf), format, counter);
    posY = errorTextPosY;
    ap_DrawString(buf, -233.0f, posY, 0xFFFFFFFF, scale);
    errorTextPosY = posY - (32.0f * scale);
}

static const void* checkStandardHeap(const ApOSCell* start, u32 heapSize) {
    const ApOSCell* prevChunk = NULL;
    const ApOSCell* cur;

    for (cur = start; cur != NULL; cur = cur->next) {
        if (!ap_ptrIsValid(cur)) {
            return cur;
        }
        if ((u32)cur->size > heapSize) { // no chunk can exceed its heap
            return cur;
        }
        if (prevChunk != cur->prev) {
            return cur;
        }
        prevChunk = cur;
    }
    return NULL;
}

static const void* checkSmartHeap(const smartEntry* start, u32 heapSize) {
    const smartEntry* prevChunk = NULL;
    const smartEntry* cur;

    for (cur = start; cur != NULL; cur = cur->next) {
        if (!ap_ptrIsValid(cur)) {
            return cur;
        }
        if (cur->size > heapSize) {
            return cur;
        }
        if (prevChunk != cur->prev) {
            return cur;
        }
        prevChunk = cur;
    }
    return NULL;
}

static const void* checkMapHeap(const MapAllocEntry* start, u32 heapSize) {
    const MapAllocEntry* cur;

    for (cur = start; cur != NULL; cur = cur->next) {
        if (!ap_ptrIsValid(cur)) {
            return cur;
        }
        if (cur->size > heapSize) {
            return cur;
        }
    }
    return NULL;
}

/** Adds one line to the heap report (the mod's snprintf at the report's index). */
static void reportLine(const char* format, const char* a, const char* b, u32 address) {
    s32 index;

    if (!heapIndexValid()) {
        return;
    }
    index = heapIndex;
    if (b == NULL) {
        index += ap_util_snprintf(heapBufferEntry(index), (s32)(heapBufferSize - index), format, a, address);
    } else {
        index += ap_util_snprintf(heapBufferEntry(index), (s32)(heapBufferSize - index), format, a, b, address);
    }
    heapIndex = (s16)index;
}

static void standardHeapError(const void* address, s32 heap, BOOL used) {
    s32 index;

    if (!heapIndexValid()) {
        return;
    }
    index = heapIndex;
    index += ap_util_snprintf(heapBufferEntry(index), (s32)(heapBufferSize - index),
                              "Main Heap %ld (%s) corrupt at 0x%08lX\r\n", heap, used ? "used" : "free",
                              (u32)address);
    heapIndex = (s16)index;
}

static void smartHeapError(const void* address, BOOL used) {
    reportLine("Smart Heap (%s) corrupt at 0x%08lX\n", used ? "used" : "free", NULL, (u32)address);
}

#if !BATTLE_MAP_SUBHEAP
static void mapHeapError(const void* address, u16 inUse) {
    reportLine("Map Heap (%s) corrupt at 0x%08lX\n", inUse ? "used" : "free", NULL, (u32)address);
}
#else
static void mapHeapError(const void* address, u16 inUse, BOOL isBattleHeap) {
    // (the mod passes NULL for "%s" outside the battle heap)
    reportLine("%sMap Heap (%s) corrupt at 0x%08lX\n", isBattleHeap ? "Battle " : NULL, inUse ? "used" : "free",
               (u32)address);
}
#endif

void ap_error_CheckHeaps(void) {
    const void* addressWithError;
    s32 numHeaps = ap_OSNumHeaps();
    s32 i;
    u32 heapSize;
    const ApOSCell* cell;
    SmartWork* smart;
    u32 smartHeapSize;

    // the OS heaps
    for (i = 0; i < numHeaps; i++) {
        cell = (const ApOSCell*)ap_OSHeapList(i, TRUE, &heapSize);
        addressWithError = checkStandardHeap(cell, heapSize);
        if (addressWithError != NULL) {
            standardHeapError(addressWithError, i, TRUE);
        }
        cell = (const ApOSCell*)ap_OSHeapList(i, FALSE, &heapSize);
        addressWithError = checkStandardHeap(cell, heapSize);
        if (addressWithError != NULL) {
            standardHeapError(addressWithError, i, FALSE);
        }
    }

    // the smart heap
    smart = smartGetWorkPtr();
    smartHeapSize = (u32)heapEnd[HEAP_SMART] - (u32)heapStart[HEAP_SMART];
    addressWithError = checkSmartHeap(smart->allocHead, smartHeapSize);
    if (addressWithError != NULL) {
        smartHeapError(addressWithError, TRUE);
    }
    addressWithError = checkSmartHeap(smart->head, smartHeapSize);
    if (addressWithError != NULL) {
        smartHeapError(addressWithError, FALSE);
    }

    // the map heap (US and later: and the battle's map sub-heap)
    addressWithError = checkMapHeap((const MapAllocEntry*)mapalloc_base_ptr, mapalloc_size);
#if !BATTLE_MAP_SUBHEAP
    if (addressWithError != NULL) {
        mapHeapError(addressWithError, ((const MapAllocEntry*)addressWithError)->inuse);
    }
#else
    if (addressWithError != NULL) {
        mapHeapError(addressWithError, ((const MapAllocEntry*)addressWithError)->inuse, FALSE);
    }
    addressWithError = checkMapHeap((const MapAllocEntry*)R_battlemapalloc_base_ptr, R_battlemapalloc_size);
    if (addressWithError != NULL) {
        mapHeapError(addressWithError, ((const MapAllocEntry*)addressWithError)->inuse, TRUE);
    }
#endif
}

void ap_error_DrawMessages(void) {
    if (heapBuffer != NULL) {
        drawHeapBuffer();
    }
    if (npcNameToPtrError.timer > 0) {
        drawCounter(&npcNameToPtrError, "npcNameToPtr error occured x%lu");
    }
    if (animPoseMainError.timer > 0) {
        drawCounter(&animPoseMainError, "animPoseMain error occured x%lu");
    }
    errorTextPosY = AP_ERROR_TEXT_DEFAULT_POS_Y; // for the next frame
}

void ap_error_NpcNameToPtr(NpcEntry* ret) {
    NpcWork* wp = npcGetWorkPtr();

    if (ret >= &wp->entries[wp->total]) {
        // no NPC has the name
        npcNameToPtrError.timer = (u16)sysMsec2Frame(5000);
        npcNameToPtrError.counter++;
    }
}

BOOL ap_error_AnimPoseMain(s32 poseId) {
    if (poseId < 0) {
        animPoseMainError.timer = (u16)sysMsec2Frame(5000);
        animPoseMainError.counter++;
        return FALSE;
    }
    return TRUE;
}
