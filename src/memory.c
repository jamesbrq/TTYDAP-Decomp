// Memory: the OS heaps, the map heap allocator (_mapAlloc/_mapFree) and the smart heap (smartAlloc) used for loaded files.

#include "version.h"
#include "memory.h"
#include "system.h"
#include <dolphin/os.h>
#include <string.h>
#include "manager/dvdmgr.h"
#if defined(AP_MOD)
#include "ap/rel_buffer.h"
#endif

// MapAllocEntry, the map heap's nodes: memory.h (the AP code checks the list, src/ap/ap_error.c)

//.bss
#if VERSION > VERSION_DEMO_JP
static SmartWork smartWork;
#endif

//.sdata
// {fixed, size}: a fixed heap (1) has its size in KiB, the others (0) get size percent of the arena left over
static s32 size_table[HEAP_COUNT][2] = {
#if VERSION <= VERSION_DEMO_JP
    {1, 0x3784},
#elif defined(AP_MOD)
    // AP: 24 MB console layout, from measurements at 24 MB (Cortez in Gus's gor_02 fight, the largest boss
    // models in the map heap's worst boss fight): default 509 KiB free at its peak, map 441 KiB free in
    // battle, smart heap 1354 KiB not in live use in battle.
    // The default heap holds the area-REL buffer (gp->mapAlloc), sized from the build: 6791 KiB besides it
    // (7282 KiB with the 416 KiB buffer when measured, less the mod's 75 KiB entrance table, now allocated
    // only with the entrance randomizer at the seed's size). Since then the animation heap grew 320 KiB for 24
    // ghosts (animdrv.c), paid for by the mri/tou splits (the REL buffer 312 -> 231 KiB, a smaller
    // AP_REL_BUFFER_KIB), 95 KiB more heap and 144 KiB of its free space (459 KiB at its measured low, so ~315
    // now): 6967 KiB besides the buffer.
    // AP JP: 256 KiB more, the battle heap it no longer has (BATTLE_MAP_SUBHEAP). JP has ~126 KiB less free here than
    // US (its larger font), and a battle's unit packs load whole into this heap: measured, the largest free
    // block was 167-179 KiB in the field (129 in the Pit) and 87 in the Shadow Queen's fight, short of two big boss
    // packs (Doopliss 77 KiB, the Shadow Queen 74) in one battle. The smart heap keeps ~7535 KiB (vanilla JP 7685).
#if VERSION == VERSION_JP
    {1, 6967 + 256 + AP_REL_BUFFER_KIB},
#else
    {1, 6967 + AP_REL_BUFFER_KIB},
#endif
#else
    {1, 0x1C84}, // 0x721000, 7300 KiB (7.13 MiB)
#endif
#if defined(AP_MOD)
    // AP: vanilla's size again. It was larger for the mod's message tables, which stayed in it (and a boss's
    // messages loaded mid-battle split the space bmapUnLoad needs to copy the field map back after the battle);
    // those are in the default heap now (msgdrv.c msgLoad), so the fields need what vanilla's do: gor_01, the
    // largest map files on the disc, 3427 KiB measured with the tables, about 3411 without (vanilla 3411).
    // These numbers and the 441 KiB free in battle above are from the US build (the only AP build then), with
    // its 400 KiB battle sub-heap (BattleWork inside) carved out. AP JP has no fixed battle heap either: its
    // battles carve 256 KiB (battleMapAlloc) and put BattleWork (100 KiB) beside it, 44 KiB less than US in the
    // same fight, but vanilla JP's gor_01 needs 15 KiB more of this heap than US's (3426 KiB).
    // The carve goes back before bmapUnLoad copies the field map back, so it doesn't compete with that.
    {1, 0xD90},  // 0x364000, 3472 KiB
#else
    {1, 0xD90},  // 0x364000, 3472 KiB (3.39 MiB)
#endif
    {1, 0xE0},   // 0x38000, 224 KiB
    {1, 0x80},   // 0x20000, 128 KiB
#if !BATTLE_MAP_SUBHEAP
    {1, 0x100},  // 0x40000, 256 KiB: the battle heap (AP JP has none: battleMapAlloc carves it from the map heap)
#endif
    {0, 0x64}    // the smart heap: 100 % of what is left
};

//.sbss
OSHeapHandle heapHandle[HEAP_COUNT];
void* heapStart[HEAP_COUNT];
void* heapEnd[HEAP_COUNT];

#if BATTLE_MAP_SUBHEAP
// uninitialized .sbss is laid out in reverse definition order
u32 mapalloc_size;
u32 R_battlemapalloc_size;
BOOL g_bFirstSmartAlloc;
void* R_battlemapalloc_base_ptr;
void* mapalloc_base_ptr;

// US and later map heap: callers pass the heap base; battle maps get their own sub-heap
#define MAPBASE_PARAM void* base_,
#define MAPBASE ((MapAllocEntry*)base_)
#else
#if VERSION <= VERSION_DEMO_JP
static SmartWork smartWork;
#endif
void* mapalloc_base_ptr;
u32 mapalloc_size;
BOOL g_bFirstSmartAlloc;
static u16 count;
#define MAPBASE_PARAM
#define MAPBASE mapalloc_base_ptr
#endif

//.sdata
static SmartWork* wp = &smartWork;

#if VERSION <= VERSION_DEMO_JP
// early demos: the smart heap is a fixed 7 MiB block taken from the default heap
#define SMART_HEAP_SIZE 0x700000
#else
#define SMART_HEAP_SIZE ((u8*)heapEnd[HEAP_SMART] - (u8*)heapStart[HEAP_SMART] - 32)
#endif

// local prototypes
void smartGarbage(void);

/**
 * Carves the OS arena into the game's heaps from size_table:
 * fixed-size heaps (size in KiB) first, then the rest shared out by percentage (the last heap takes 100%).
 * Creates each OS heap and clears it, which also sets up the map heap allocator. Called once at boot.
 */
void memInit(void) {
    void* arenaLo;
    void* arenaHi;
    u32 restSize;
    int i;
    int size;
    u8* cursor;

    arenaLo = OSGetArenaLo();
    arenaHi = OSGetArenaHi();
    arenaLo = OSInitAlloc(arenaLo, arenaHi, HEAP_COUNT);
    OSSetArenaLo(arenaLo);
    arenaLo = (void*)OSRoundUp32B(arenaLo);
    arenaHi = (void*)OSRoundDown32B(arenaHi);
    cursor = arenaLo;
#if defined(AP_MOD)
    // AP: the heaps start zeroed, as in Dolphin (RAM cleared at boot). On a console the loader (Nintendont, the
    // system menu) leaves its own data in RAM, and code that reads memory it never wrote then sees that data where
    // Dolphin sees zeros: punidrv's pose matrices (puniEntry; the shadow of each of the 210 poses drawn with garbage,
    // a GPU hang a frame in the Great Tree) lay on such memory once the AP heap layout moved the EXT heap.
    memset(arenaLo, 0, (u8*)arenaHi - (u8*)arenaLo);
    DCFlushRange(arenaLo, (u8*)arenaHi - (u8*)arenaLo);
#endif

    for (i = 0; i < HEAP_COUNT; i++) {
        if (size_table[i][0] == 1) {
            heapStart[i] = cursor;
            size = size_table[i][1] << 10;
            heapEnd[i] = cursor + size;
            cursor += size;
        }
    }

    restSize = (u8*)arenaHi - cursor;
    for (i = 0; i < HEAP_COUNT; i++) {
        if (size_table[i][0] == 0) {
            size = (size_table[i][1] * (u64)restSize) / 100Ull;
            heapStart[i] = cursor;
            size -= (size & 0x1F);
            heapEnd[i] = cursor + size;
            cursor += size;
        }
    }
    for (i = 0; i < HEAP_COUNT; i++) {
        heapHandle[i] = OSCreateHeap(heapStart[i], heapEnd[i]);
    }
    OSSetArenaLo(arenaHi);
    for (i = 0; i < HEAP_COUNT; i++) {
        memClear(i);
    }
}

/**
 * Throws away everything in a heap by destroying and recreating it;
 * for HEAP_MALLOC also resets the map heap allocator.
 */
void memClear(HEAP_TYPE heap) {
    OSDestroyHeap(heapHandle[heap]);
    OSCreateHeap(heapStart[heap], heapEnd[heap]);
    if (heap == HEAP_MALLOC) {
        _mapAllocInit();
    }
}

/**
 * Allocates size bytes from one of the game heaps, zeroed and flushed from the data cache;
 * NULL when the heap is full.
 */
void* __memAlloc(HEAP_TYPE heap, u32 size) {
    void* ptr;

    ptr = OSAllocFromHeap(heapHandle[heap], size);
    if (ptr) {
        memset(ptr, 0, size);
        DCFlushRange(ptr, size);
    }
    return ptr;
}

/** __memAlloc under its debug name. */
// __memAllocDBG and __memFreeDBG: original names and sizes (0x68, 0x30) from the JP demo map (UNUSED there: nothing
// calls them); the map lists each right after the function whose size it has, so each has that function's body.
// Parameters the bodies do not read (a debug build would pass more) are not known.
void* __memAllocDBG(HEAP_TYPE heap, u32 size) {
    void* ptr;

    ptr = OSAllocFromHeap(heapHandle[heap], size);
    if (ptr) {
        memset(ptr, 0, size);
        DCFlushRange(ptr, size);
    }
    return ptr;
}

/** Returns a block from __memAlloc to its heap. */
void __memFree(HEAP_TYPE heap, void* ptr) {
    OSFreeToHeap(heapHandle[heap], ptr);
}

/** __memFree under its debug name. */
// Original name and size from the JP demo map (see __memAllocDBG).
void __memFreeDBG(HEAP_TYPE heap, void* ptr) {
    OSFreeToHeap(heapHandle[heap], ptr);
}

/**
 * Turns the whole HEAP_MALLOC heap into one free map heap block for _mapAlloc.
 * JP and the early demos also reset the allocation id counter.
 */
// Original name and size (0xa0) from the JP demo map (UNUSED there: every call is inlined).
void _mapAllocInit(void) {
// the declaration order differs per version (it sets which callee-saved register holds each)
#if BATTLE_MAP_SUBHEAP
    u32 size;
    MapAllocEntry* entry;
    u32 total;

    size = (u8*)heapEnd[HEAP_MALLOC] - (u8*)heapStart[HEAP_MALLOC] - sizeof(MapAllocEntry);
    mapalloc_size = size;
#else
    MapAllocEntry* entry;
    u32 size;

    size = (u8*)heapEnd[1] - (u8*)heapStart[1] - sizeof(MapAllocEntry);
#endif
    entry = OSAllocFromHeap(heapHandle[HEAP_MALLOC], size);
    if (entry) {
        memset(entry, 0, size);
        DCFlushRange(entry, size);
    }
#if BATTLE_MAP_SUBHEAP
    total = mapalloc_size;
    mapalloc_base_ptr = entry;
    entry->next = NULL;
    entry->size = total - sizeof(MapAllocEntry);
    entry->inuse = 0;
#else
    entry->next = NULL;
    entry->size = size - sizeof(MapAllocEntry);
    entry->inuse = 0;
    mapalloc_base_ptr = entry;
    mapalloc_size = size;
    count = 0;
#endif
}

#if BATTLE_MAP_SUBHEAP
// The battle sub-heap's size. US: 0x64000 (400 KiB), which also holds BattleWork (0x19098, 100 KiB). AP JP:
// 0x40000, the size of JP's battle heap, which held the same allocations (BattleAlloc, the battle stage); JP's
// BattleWork stays in the map heap proper as in vanilla JP (battle.c BattleInit), so carving it in as well would
// cost the same map heap space.
#if VERSION >= VERSION_US
#define BATTLE_MAP_SUBHEAP_SIZE 0x64000
#else
#define BATTLE_MAP_SUBHEAP_SIZE 0x40000
#endif

/**
 * US and later (and AP JP): carves a BATTLE_MAP_SUBHEAP_SIZE-byte sub-heap out of the map heap for the battle's own
 * map allocations (battle.c allocates from it). Called when a battle starts (seq_battle); replaces JP's fixed battle
 * heap. Descriptive name (not in the symbol maps).
 */
void battleMapAlloc(void) {
    MapAllocEntry* entry;
    u32 size;

    R_battlemapalloc_size = BATTLE_MAP_SUBHEAP_SIZE;
    entry = (_mapAlloc)(mapalloc_base_ptr, BATTLE_MAP_SUBHEAP_SIZE);
    size = R_battlemapalloc_size;
    R_battlemapalloc_base_ptr = entry;
    entry->next = NULL;
    entry->size = size - sizeof(MapAllocEntry);
    entry->inuse = 0;
}

/**
 * US and later (and AP JP): returns the battle map sub-heap to the map heap when the battle ends (seq_battle).
 * Descriptive name (not in the symbol maps).
 */
void battleMapFree(void) {
    void (_mapFree)(void* base, void* alloc);

    (_mapFree)(mapalloc_base_ptr, R_battlemapalloc_base_ptr);
    R_battlemapalloc_base_ptr = NULL;
}
#endif

void* (_mapAlloc)(MAPBASE_PARAM u32 size) {
    MapAllocEntry* restEntry;
    MapAllocEntry* entry;
    MapAllocEntry* oldNext; // next of the chosen block before the split
    MapAllocEntry* bestEntry; // smallest free block that fits
    void* usableData; // returned to the caller (after the header)
    u32 usableSize; // request rounded up to 32 bytes, without the header
    u32 bestSize; // size of bestEntry, 0 while none fits
    u32 fullSize; // usableSize plus the header

    usableSize = OSRoundUp32B(size);
    if (!usableSize) {
        return NULL;
    }
    entry = MAPBASE;
    fullSize = usableSize + sizeof(MapAllocEntry);
    bestSize = 0;
    oldNext = NULL;
    while (1) {
        if (!entry->inuse && entry->size >= fullSize) {
            if (bestSize > entry->size || !bestSize) {
                oldNext = entry->next;
                bestEntry = entry;
                bestSize = entry->size;
            }
        }
        if (!entry->next) {
            break;
        }
        entry = entry->next;
    }
    if (bestSize) {
        usableData = (void*)(bestEntry + 1);

        bestEntry->next = (void*)((u8*)bestEntry + fullSize);
        bestEntry->size = usableSize;
        bestEntry->inuse = 1;
#if !BATTLE_MAP_SUBHEAP
        bestEntry->currId = count++;
#endif

        restEntry = bestEntry->next;
        restEntry->next = oldNext;
        restEntry->size = bestSize - fullSize;
        restEntry->inuse = 0;
#if !BATTLE_MAP_SUBHEAP
        restEntry->currId = 0;
#endif

        memset(usableData, 0, usableSize);
        DCFlushRange(usableData, usableSize);
        return usableData;
    } else {
        return NULL;
    }
}

void* (_mapAllocTail)(MAPBASE_PARAM u32 size) {
    MapAllocEntry* usedEntry;
    MapAllocEntry* entry;
    MapAllocEntry* tailEntry; // next of freeEntry before the split
    void* result;
    MapAllocEntry* freeEntry; // last free block that fits; the allocation is cut from its end
    u32 freeSize; // size of freeEntry, 0 while none fits
    u32 fullSize; // usableSize plus the header
    u32 usableSize; // request rounded up to 32 bytes, without the header

    usableSize = OSRoundUp32B(size);
    if (!usableSize) {
        return NULL;
    }
    entry = MAPBASE;
    fullSize = usableSize + sizeof(MapAllocEntry);
    freeSize = 0;
    tailEntry = NULL;
    while (1) {
        if (!entry->inuse && entry->size >= fullSize) {
            tailEntry = entry->next;
            freeEntry = entry;
            freeSize = entry->size;
        }
        if (!entry->next) {
            break;
        }
        entry = entry->next;
    }
    if (freeSize) {
        memset(freeEntry, 0, fullSize);
        DCFlushRange(freeEntry, fullSize);

        freeEntry->next = (MapAllocEntry*)(((u8*)freeEntry + freeSize) - fullSize);
        freeEntry->size = freeSize - fullSize;
        freeEntry->inuse = 0;
#if !BATTLE_MAP_SUBHEAP
        freeEntry->currId = 0;
#endif

        usedEntry = freeEntry->next;
        usedEntry->next = tailEntry;
        result = (void*)(usedEntry + 1);
        usedEntry->size = usableSize;
        usedEntry->inuse = 1;
#if !BATTLE_MAP_SUBHEAP
        usedEntry->currId = count++;
#endif

        memset(result, 0, usableSize);
        DCFlushRange(result, usableSize);
        return result;
    } else {
        return NULL;
    }
}

void (_mapFree)(MAPBASE_PARAM void* alloc) {
    MapAllocEntry* loopEntry;
    MapAllocEntry* nextEntry;
    u32 newSize;
    MapAllocEntry* entry;

    if (!alloc) {
        return;
    }
    entry = (MapAllocEntry*)alloc - 1;
    if (!entry->inuse) {
        return;
    }
    nextEntry = entry->next;
    newSize = entry->size;
    if (nextEntry && !nextEntry->inuse) {
        newSize += nextEntry->size + sizeof(MapAllocEntry);
        nextEntry = nextEntry->next;
    }
    loopEntry = MAPBASE;
    while (1) {
        if (loopEntry->next == entry) {
            if (!loopEntry->inuse) {
                newSize += loopEntry->size + sizeof(MapAllocEntry);
                entry = loopEntry;
            }
            break;
        }
        if (loopEntry > entry || !loopEntry->next) {
            break;
        }
        loopEntry = loopEntry->next;
    }
    entry->next = nextEntry;
    entry->size = newSize;
    entry->inuse = 0;
}

/**
 * Allocates a fixed 7 MiB block from the default heap in the early demos, or the dedicated smart heap minus 32 bytes in JP and later,
 * and resets its 0x800 block descriptors: all free, nothing allocated.
 * The first smartAlloc after this also frees group 3.
 */
void smartInit(void) {
    smartEntry* e;
    u32 size;
    void* ptr;
    int i;

    size = SMART_HEAP_SIZE;
    ptr = OSAllocFromHeap(heapHandle[SMART_ALLOC_HEAP], size);
    if (ptr) {
        memset(ptr, 0, size);
        DCFlushRange(ptr, size);
    }
    wp->ptr = ptr;
    wp->allocHead = NULL;
    wp->allocTail = NULL;
    wp->bytesLeft = SMART_HEAP_SIZE;
    memset(wp->ptr, 0, SMART_HEAP_SIZE);
    memset(wp->work, 0, sizeof(wp->work));
    e = wp->work;
    for (i = 0; i < (s32)(sizeof(wp->work) / sizeof(wp->work[0])); i++, e++) {
        e->next = e + 1;
        e->prev = e - 1;
    }
    wp->head = &wp->work[0];
    wp->head->prev = NULL;
    wp->tail = &wp->work[sizeof(wp->work) / sizeof(wp->work[0]) - 1];
    wp->tail->next = NULL;
    wp->waitsync = 0;
    g_bFirstSmartAlloc = FALSE;
}

/**
 * Empties the smart heap again without reallocating it.
 * Used by the crash screen (JP and later) to get memory for the ROM font; nothing calls it in the early demos
 * (JP demo map: UNUSED, 0x150).
 */
void smartReInit(void) {
    smartEntry* e;
    int i;

    wp->allocHead = NULL;
    wp->allocTail = NULL;
    wp->bytesLeft = SMART_HEAP_SIZE;
    memset(wp->ptr, 0, SMART_HEAP_SIZE);
    memset(wp->work, 0, sizeof(wp->work));
    e = wp->work;
    for (i = 0; i < (s32)(sizeof(wp->work) / sizeof(wp->work[0])); i++, e++) {
        e->next = e + 1;
        e->prev = e - 1;
    }
    wp->head = &wp->work[0];
    wp->head->prev = NULL;
    wp->tail = &wp->work[sizeof(wp->work) / sizeof(wp->work[0]) - 1];
    wp->tail->next = NULL;
    g_bFirstSmartAlloc = FALSE;
}

/**
 * Frees the smart heap blocks of group type; group 4 blocks are demoted to group 3 instead of freed.
 * A group 3 request also demotes the remaining group 4 blocks.
 * Called with group 1 on map changes (and by the demo movie), group 2 when a battle starts and ends.
 */
void smartAutoFree(s32 allocType) {
    smartEntry* entry;
    smartEntry* next;

    for (entry = wp->allocHead; entry; entry = next) {
        next = entry->next;
        if (entry->type == (u16)allocType) {
            smartFree(entry);
        }
    }
    if (allocType == 3) {
        for (entry = wp->allocHead; entry; entry = next) {
            s32 entryType = entry->type;

            next = entry->next;
            if (entryType == SMART_GROUP_TEMP_KEEP) {
                smartFree(entry);
            }
        }
    }
}

/**
 * Frees a smart heap block, giving its bytes to the block before it (or back to the start of the heap)
 * and returning the descriptor to the free list.
 * A group 4 block is only demoted to group 3, so it lives until the next group 3 free.
 * The memory is compacted later by smartGarbage.
 */
void smartFree(smartEntry* entry) {
    u32 total;

    if (entry->type == SMART_GROUP_TEMP_KEEP) {
        entry->type = SMART_GROUP_TEMP;
        return;
    }
    if (!entry->prev) {
        wp->allocHead = entry->next;
        if (wp->allocHead) {
            wp->allocHead->prev = NULL;
        }
    } else {
        entry->prev->next = entry->next;
    }
    if (!entry->next) {
        wp->allocTail = entry->prev;
        if (wp->allocTail) {
            wp->allocTail->next = NULL;
        }
    } else {
        entry->next->prev = entry->prev;
    }
    total = entry->size + entry->spaceAfter;
    if (entry->prev) {
        entry->prev->spaceAfter += total;
    } else {
        wp->bytesLeft += total;
    }
    if (!wp->head) {
        wp->head = entry;
        entry->prev = NULL;
    } else {
        wp->tail->next = entry;
        entry->prev = wp->tail;
    }
    entry->inUse = 0;
    entry->next = NULL;
    entry->size = 0;
    entry->spaceAfter = 0;
    entry->file = NULL;
    wp->tail = entry;
    wp->waitsync++;
}

/**
 * AP: puts a record smartAlloc took back on the free list when the allocation fails (the game leaks it: after
 * enough failures there's no record left and smartAlloc reads through NULL). Ported from the mod's
 * SmartHeap.cpp (SmartReturnFailedRecord).
 */
static void ap_smartReturnFailedRecord(smartEntry* entry) {
    entry->inUse = 0;
    entry->size = 0;
    entry->spaceAfter = 0;
    entry->address = NULL;
    entry->file = NULL;
    entry->type = 0;
    entry->next = NULL;
    entry->prev = wp->tail;
    if (entry->prev) {
        entry->prev->next = entry;
    } else {
        wp->head = entry;
    }
    wp->tail = entry;
}

/**
 * Allocates size bytes (rounded to 32) in the smart heap, tagged with the auto-free group type.
 * Tries the free space at the start and after each block;
 * failing that, compacts the heap (smartGarbage),
 * first plainly and then after the file manager drops unused files, and returns NULL if it still does not fit.
 * Blocks can move during compaction, so callers keep the entry, not the address.
 */
smartEntry* smartAlloc(u32 size, u8 type) {
    void smartAutoFree(s32 allocType);
    smartEntry* prevEntry;
    smartEntry* entry;
    int i;
    u32 sz = size;

    if (!g_bFirstSmartAlloc) {
        g_bFirstSmartAlloc = TRUE;
        smartAutoFree(SMART_GROUP_TEMP);
    }

    if (wp->waitsync) {
        sysWaitDrawSync();
        wp->waitsync = 0;
    }

#ifdef AP_MOD
    // AP: no free record left (all 2048 in use): free the temporary blocks and the unused cached files first, as
    // the code below only does once it is short of bytes, and it would read wp->head through NULL here. Ported
    // from the mod's SmartHeap.cpp (Allocate).
    if (wp->head == NULL) {
        smartAutoFree(3);
        _fileGarbage(0);
        if (wp->head == NULL) {
            OSPanic(__FILE__, __LINE__, "AP: the smart heap has no free allocation record");
        }
    }
#endif
    entry = wp->head;

    if (!entry->prev) {
        wp->head = entry->next;
        if (wp->head) {
            wp->head->prev = NULL;
        }
    } else {
        entry->prev->next = entry->next;
    }

    if (!entry->next) {
        wp->tail = entry->prev;
        if (wp->tail) {
            wp->tail->next = NULL;
        }
    } else {
        entry->next->prev = entry->prev;
    }

    if (sz & 31) {
        sz += 32 - (sz & 31);
    }

    entry->inUse = 1;
    entry->type = type;
    entry->size = sz;
    entry->file = NULL;
    if (wp->bytesLeft >= sz) {
        entry->address = wp->ptr;
        entry->spaceAfter = wp->bytesLeft - sz;
        entry->next = wp->allocHead;
        entry->prev = NULL;
        wp->bytesLeft = 0;
        if (wp->allocHead) {
            wp->allocHead->prev = entry;
        }
        wp->allocHead = entry;
        if (!entry->next) {
            entry->spaceAfter = SMART_HEAP_SIZE + (u8*)wp->ptr - (u8*)entry->address - entry->size;
            wp->allocTail = entry;
        }
        return entry;
    } else {
        for (prevEntry = wp->allocHead; prevEntry; prevEntry = prevEntry->next) {
            if (prevEntry->spaceAfter >= sz) {
                entry->address = (u8*)prevEntry->address + prevEntry->size;
                entry->spaceAfter = prevEntry->spaceAfter - sz;
                entry->next = prevEntry->next;
                entry->prev = prevEntry;
                prevEntry->spaceAfter = 0;
                if (prevEntry->next) {
                    prevEntry->next->prev = entry;
                } else {
                    wp->allocTail = entry;
                }
                prevEntry->next = entry;
                return entry;
            }
        }
        for (i = 0; i < 3; i++) {
            switch (i) {
                case 0:
                    break;
                case 1:
                    _fileGarbage(1);
                    break;
                case 2:
                    _fileGarbage(0);
                    break;
            }
            smartGarbage();

            // BUG: no NULL check: when no block is left in use allocTail is NULL and is read through here (the
            // bytesLeft path above is not retried).
            prevEntry = wp->allocTail;
            if (prevEntry->spaceAfter >= sz) {
                entry->address = (u8*)prevEntry->address + prevEntry->size;
                entry->spaceAfter = prevEntry->spaceAfter - sz;
                entry->next = prevEntry->next;
                entry->prev = prevEntry;
                prevEntry->spaceAfter = 0;
                if (prevEntry->next) {
                    prevEntry->next->prev = entry;
                } else {
                    wp->allocTail = entry;
                }
                prevEntry->next = entry;
                return entry;
            }
        }
        ap_smartReturnFailedRecord(entry); // AP: the record goes back on the free list
        return NULL;
    }
}

/**
 * Compacts the smart heap by moving blocks toward its start and updating the free gaps.
 * File-backed blocks move through fileGarbageMoveMem; other blocks use memmove.
 * A block with file state 3 and a DVD entry is skipped unless called from dvdmgr_thread.
 * Waits for the GPU first, since textures may be in use.
 */
void smartGarbage(void) {
    u8* addr;
    u8* ptr;
    smartEntry* entry;
    smartEntry* prev;

    sysWaitDrawSync();
    if (wp->allocHead) {
        wp->bytesLeft = 0;
    } else {
        wp->bytesLeft = SMART_HEAP_SIZE;
    }
    prev = NULL;
    ptr = wp->ptr;
    for (entry = wp->allocHead; entry; prev = entry, entry = entry->next) {
        addr = entry->address;
        if (addr != ptr) {
            if (entry->file) {
                if (entry->file->state == FILE_STATE_PRELOADED && entry->file->entry && OSGetCurrentThread() != &dvdmgr_thread) {
                    if (prev) {
                        prev->spaceAfter = addr - ptr;
                    } else {
                        wp->bytesLeft = addr - ptr;
                    }
                    ptr = (u8*)entry->address + entry->size;
                    entry->spaceAfter = 0;
                    continue;
                }
                fileGarbageMoveMem(ptr, entry->file);
            } else {
                memmove(ptr, addr, entry->size);
                entry->address = ptr;
            }
        }
        entry->spaceAfter = 0;
        ptr = (u8*)entry->address + entry->size;
    }
    entry = wp->allocTail;
    if (entry) {
        entry->spaceAfter = SMART_HEAP_SIZE + (u8*)wp->ptr - (u8*)entry->address - entry->size;
    }
    DCFlushRange(wp->ptr, SMART_HEAP_SIZE);
}

/**
 * Points a texture object at its smart heap image again (the data may have moved during compaction)
 * and returns it; passing NULL leaves the object unchanged.
 */
GXTexObj* smartTexObj(GXTexObj* obj, void** image_ptr) {
    if (image_ptr) {
        GXInitTexObjData(obj, *image_ptr);
    }
    return obj;
}

/** The smart heap's work. */
// Original name and size (0x8) from the JP demo map (UNUSED there: nothing calls it); returns the unit's work
// pointer, like animGetPtr.
SmartWork* smartGetWorkPtr(void) {
    return wp;
}
