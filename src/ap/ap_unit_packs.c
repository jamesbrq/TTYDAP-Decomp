// AP: battle units loaded per battle from unit packs (ap/archive/PLAN-mod-port.md phase 2; include/ap/unit_packs.h).
// Ported from TTYDAP rel/source/unit_packs.cpp and rel_shrink.cpp (PistonMiner's MakeRelFixed).

#include "ap/unit_packs.h"
#include "ap/boss_script.h"
#include "battle/battle_unit.h"
#include "driver/npcdrv.h"
#include "memory.h"
#include <dolphin/dvd.h>
#include <dolphin/os.h>
#include <dolphin/os/OSModule.h>
#include <stdio.h>
#include <string.h>

BOOL OSLink_vanilla(OSModuleInfo* newModule, void* bss); // OSLink.c: the game's OSLink, without the per-area reset
void ap_OSShrinkHeapBlock(int heap, void* ptr, u32 newSize); // OSAlloc.c

/** A stub unit: what field code reads from a group's units (vanilla: level, base coins, run rate; the AP code:
 *  type, HP, size, part 1's model and standing pose). */
typedef struct ApUnitStub {
    BattleUnitKind kind; // first, so a BattleUnitKind* to a stub is an ApUnitStub*
    BattleUnitKindPart part;
    PoseTableEntry poses[2];
} ApUnitStub;

// The stubs, one per unit and area variant, under the fixed names the area RELs' battle groups point at
#define AP_UNIT_STUB(name) ApUnitStub name;
#include "ap_generated/ap_unit_stubs.inc"
#undef AP_UNIT_STUB

/** Field data per stub (a unit, or one area's variant of it; the pinned copy before its variants). */
typedef struct ApUnitInfo {
    u8 id;
    u8 pack;
    u8 unitType;
    u8 level;
    s16 maxHp;
    u8 baseCoin;
    u8 runRate;
    s16 width;
    s16 height;
    const char* model;
    const char* idle;
    u16 defenseRow; // first row of stubDefense
    u8 parts;       // the unit's part count (rows of stubDefense)
} ApUnitInfo;

static const ApUnitInfo units[] = {
#include "ap_generated/ap_unit_info.inc"
};
#define AP_UNIT_COUNT ((s32)(sizeof(units) / sizeof(units[0])))

// Each part's defense (normal, fire, ice, explosion, electric): stat scaling gives a randomized unit the defense
// of the one it replaces, which is a stub outside battles
static s8 stubDefense[][5] = {
#include "ap_generated/ap_unit_defense.inc"
};

// the same list again from its own file (the build's -once includes a file only once)
static ApUnitStub* const stubs[] = {
#define AP_UNIT_STUB_PTR(name) &name,
#include "ap_generated/ap_unit_stub_ptrs.inc"
#undef AP_UNIT_STUB_PTR
};

// What a pack's _prolog returns (ap/tools/unit_packs.py)
typedef struct ApPackEntry {
    s32 id; // unit id, or AP_EXTRA_BASE + ApUnitExtra
    u8* kind;
    s32 offset; // extras: the symbol's offset from the unit
} ApPackEntry;
typedef struct ApPackTable {
    u32 magic; // AP_PACK_MAGIC
    s32 count;
    ApPackEntry entries[1]; // count entries
} ApPackTable;
#define AP_PACK_MAGIC 0x41505531 // "APU1"
#define AP_EXTRA_BASE 0x100

typedef struct ApLoadedPack {
    s32 pack;
    OSModuleHeader* rel;
    u8* bss;
    ApPackTable* table;
} ApLoadedPack;
#define AP_MAX_LOADED 12 // 5 enemies and their families, with room to spare
static ApLoadedPack loaded[AP_MAX_LOADED];
static s32 loadedCount;

// Group slots battle start pointed at real units, to restore afterwards
typedef struct ApUnitSwap {
    BattleUnitSetup* setup;
    BattleUnitKind* stub;
} ApUnitSwap;
#define AP_MAX_SWAPS 16
static ApUnitSwap swaps[AP_MAX_SWAPS];
static s32 swapCount;

static s32 indexOf(u8 id) {
    s32 i;

    for (i = 0; i < AP_UNIT_COUNT; i++) {
        if (units[i].id == id) {
            return i;
        }
    }
    return -1;
}

static void buildStub(s32 index) {
    ApUnitStub* s = stubs[index];
    const ApUnitInfo* u = &units[index];

    memset(s, 0, sizeof(*s));
    s->kind.unitType = u->unitType;
    s->kind.maxHp = u->maxHp;
    s->kind.level = u->level;
    s->kind.baseCoin = u->baseCoin;
    s->kind.runRate = u->runRate;
    s->kind.width = u->width;
    s->kind.height = u->height;
    s->kind.numParts = 1;
    s->kind.parts = &s->part;
    s->part.partNum = 1;
    s->part.modelName = u->model;
    s->part.defense = u->parts ? (BattleUnitDefense*)stubDefense[u->defenseRow] : NULL;
    s->part.poseTable = s->poses;
    if (u->idle != NULL) {
        s->poses[0].poseType = 28;
        s->poses[0].poseName = u->idle;
    }
}

static s32 stubIndex(const BattleUnitKind* kind) {
    s32 i;

    for (i = 0; i < AP_UNIT_COUNT; i++) {
        if (&stubs[i]->kind == kind) {
            return i;
        }
    }
    return -1;
}

static const ApLoadedPack* findLoaded(s32 pack) {
    s32 i;

    for (i = 0; i < loadedCount; i++) {
        if (loaded[i].pack == pack) {
            return &loaded[i];
        }
    }
    return NULL;
}

/** Patches a unit gets as soon as its pack is loaded. */
static void onPackLoaded(const ApPackTable* table) {
    s32 i;

    for (i = 0; i < table->count; i++) {
        const ApPackEntry* e = &table->entries[i];
        if (e->id == 0x06) { // boss_kanbu1: Lord Crump without his tutorial
            TutorialCrumpPatches((BattleUnitKind*)e->kind);
        }
        if (e->id == 0x4F) { // faker_mario: Doopliss without Vivian's comeback
            FakerMarioPatches(0);
        }
    }
}

/**
 * Drops a linked REL's import table entries for itself and main.dol (always the last ones, and all a pack has)
 * and gives the memory past its fixed part back to the heap. PistonMiner's MakeRelFixed.
 */
static void makeRelFixed(int heap, OSModuleHeader* rel) {
    const OSImportInfo* imports = (const OSImportInfo*)rel->impOffset;
    s32 count = (s32)((rel->impSize + sizeof(OSImportInfo) - 1) / sizeof(OSImportInfo));
    s32 i;

    for (i = 0; i < count; i++) {
        if (imports[i].id == 0 || imports[i].id == rel->info.id) {
            rel->impSize = i * sizeof(OSImportInfo);
            ap_OSShrinkHeapBlock(heap, rel, rel->fixSize - (u32)rel);
            return;
        }
    }
}

static const ApLoadedPack* loadPack(s32 pack) {
    const ApLoadedPack* found = findLoaded(pack);
    char path[32];
    DVDFileInfo file;
    OSModuleHeader* rel;
    u8* bss;
    ApPackTable* table;
    u32 size;
    s32 read;

    if (found != NULL) {
        return found;
    }
    if (loadedCount >= AP_MAX_LOADED) {
        OSReport("UNIT PACK %d: no free slot\n", (int)pack);
        return NULL;
    }
    sprintf(path, "/mod/units/pack%03d.rel", (int)pack);
    if (!DVDOpen(path, &file)) {
        OSReport("UNIT PACK %d: open failed\n", (int)pack);
        return NULL;
    }
    size = (file.length + 31) & ~31;
    rel = (OSModuleHeader*)__memAlloc(HEAP_DEFAULT, size);
    if (rel == NULL) {
        OSReport("UNIT PACK %d: alloc %u failed\n", (int)pack, size);
        DVDClose(&file);
        return NULL;
    }
    read = DVDReadPrio(&file, rel, (s32)size, 0, 0);
    DVDClose(&file);
    if (read <= 0) {
        OSReport("UNIT PACK %d: read failed (%d)\n", (int)pack, (int)read);
        __memFree(HEAP_DEFAULT, rel);
        return NULL;
    }
    bss = (u8*)__memAlloc(HEAP_DEFAULT, rel->bssSize ? rel->bssSize : 1);
    if (bss == NULL || !OSLink_vanilla(&rel->info, bss)) {
        OSReport("UNIT PACK %d: %s failed\n", (int)pack, bss == NULL ? "bss alloc" : "link");
        if (bss != NULL) {
            OSUnlink(&rel->info);
            __memFree(HEAP_DEFAULT, bss);
        }
        __memFree(HEAP_DEFAULT, rel);
        return NULL;
    }
    // packs import only main.dol: every relocation is applied now, so the tables can go
    makeRelFixed(HEAP_DEFAULT, rel);

    table = ((ApPackTable * (*)(void)) rel->prolog)();
    if (table == NULL || table->magic != AP_PACK_MAGIC) {
        OSReport("UNIT PACK %d: bad table\n", (int)pack);
        OSUnlink(&rel->info);
        __memFree(HEAP_DEFAULT, bss);
        __memFree(HEAP_DEFAULT, rel);
        return NULL;
    }
    loaded[loadedCount].pack = pack;
    loaded[loadedCount].rel = rel;
    loaded[loadedCount].bss = bss;
    loaded[loadedCount].table = table;
    found = &loaded[loadedCount++];
    onPackLoaded(table); // after it's listed, so GetExtra finds its symbols
    return found;
}

static void* lookupIn(const ApLoadedPack* pack, s32 id) {
    const ApPackTable* t = pack->table;
    s32 j;

    for (j = 0; j < t->count; j++) {
        if (t->entries[j].id == id) {
            return t->entries[j].kind + t->entries[j].offset;
        }
    }
    return NULL;
}

static void* lookup(s32 id) {
    s32 i;

    for (i = 0; i < loadedCount; i++) {
        void* found = lookupIn(&loaded[i], id);
        if (found != NULL) {
            return found;
        }
    }
    return NULL;
}

BattleUnitKind* ap_unit_packs_GetKind(u8 id) {
    BattleUnitKind* kind = (BattleUnitKind*)lookup(id);
    s32 index;

    if (kind != NULL) {
        return kind;
    }
    index = indexOf(id);
    return index >= 0 ? &stubs[index]->kind : NULL;
}

void* ap_unit_packs_GetExtra(s32 extra) {
    return lookup(AP_EXTRA_BASE + extra);
}

void ap_unit_packs_InitStubs(void) {
    s32 i;

    for (i = 0; i < AP_UNIT_COUNT; i++) {
        buildStub(i);
    }
}

s32 ap_unit_packs_PartCount(const BattleUnitKind* kind) {
    s32 index = stubIndex(kind);

    return index >= 0 ? units[index].parts : kind->numParts;
}

s8* ap_unit_packs_PartDefense(const BattleUnitKind* kind, s32 part) {
    s32 index = stubIndex(kind);

    if (index < 0) {
        return (s8*)kind->parts[part].defense;
    }
    return part < units[index].parts ? stubDefense[units[index].defenseRow + part] : NULL;
}

void ap_unit_packs_OnBattleInit(void* fieldBattleInfo) {
    FieldBattleInfo* info = (FieldBattleInfo*)fieldBattleInfo;
    BattleGroupSetup* group;
    s32 i;

    group = (info != NULL && info->setup != NULL) ? info->setup->groupSetup : NULL;
    if (group == NULL || group->enemyData == NULL) {
        return;
    }
    for (i = 0; i < group->numEnemies; i++) {
        BattleUnitSetup* unit = &group->enemyData[i];
        s32 index = stubIndex(unit->unitKindParams);
        const ApLoadedPack* pack;
        BattleUnitKind* real;

        if (index < 0) {
            continue; // not a stub (a unit an area still links, e.g. the tutorials')
        }
        pack = loadPack(units[index].pack);
        if (pack == NULL) {
            continue;
        }
        // that stub's own pack: an area variant and the pinned copy share the id
        real = (BattleUnitKind*)lookupIn(pack, units[index].id);
        if (real == NULL || swapCount >= AP_MAX_SWAPS) {
            continue;
        }
        swaps[swapCount].setup = unit;
        swaps[swapCount].stub = unit->unitKindParams;
        swapCount++;
        unit->unitKindParams = real;
    }
}

void ap_unit_packs_OnBattleEnd(void) {
    s32 i;

    for (i = 0; i < swapCount; i++) {
        swaps[i].setup->unitKindParams = swaps[i].stub;
    }
    swapCount = 0;
    for (i = loadedCount - 1; i >= 0; i--) {
        OSUnlink(&loaded[i].rel->info);
        __memFree(HEAP_DEFAULT, loaded[i].bss);
        __memFree(HEAP_DEFAULT, loaded[i].rel);
    }
    loadedCount = 0;
}
