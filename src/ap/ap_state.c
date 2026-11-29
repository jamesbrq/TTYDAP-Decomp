// AP: the mod's shared state (include/ap/state.h; ap/archive/PLAN-mod-port.md): ported from the C++ mod's
// StateManager.cpp (the constructor, Init, LoadEntranceData, LoadEnemyData, LoadBossData).

#include "ap/state.h"
#include "memory.h"
#include <dolphin/dvd.h>
#include <string.h>

#define DVD_READ_SIZE 32

ApState* ap_state_ptr = NULL;

/** Reads a whole file from the disc into a temporary default-heap buffer (32-byte rounded); NULL if it can't. */
static u8* readFile(const char* path, u32* size) {
    DVDFileInfo fileInfo;
    u32 alignedSize;
    u8* buffer;
    s32 result;

    if (!DVDOpen(path, &fileInfo)) {
        return NULL;
    }
    *size = fileInfo.length;
    alignedSize = (*size + DVD_READ_SIZE - 1) & ~(DVD_READ_SIZE - 1);
    buffer = (u8*)__memAlloc(HEAP_DEFAULT, alignedSize);
    if (buffer == NULL) {
        DVDClose(&fileInfo);
        return NULL;
    }
    result = DVDReadPrio(&fileInfo, buffer, (s32)alignedSize, 0, 0);
    DVDClose(&fileInfo);
    if (result <= 0) {
        __memFree(HEAP_DEFAULT, buffer);
        return NULL;
    }
    return buffer;
}

/** Copies the NUL-terminated string at *ptr into dst (AP_NAME_LEN, cut and terminated) and moves *ptr past it;
 *  FALSE if it runs to end. */
static BOOL readName(char* dst, const char** ptr, const char* end) {
    u32 len = strlen(*ptr);
    u32 copyLen;

    if (*ptr + len >= end) {
        return FALSE;
    }
    copyLen = len < AP_NAME_LEN ? len + 1 : AP_NAME_LEN;
    memcpy(dst, *ptr, copyLen);
    if (len >= AP_NAME_LEN) {
        dst[AP_NAME_LEN - 1] = '\0';
    }
    *ptr += len + 1;
    return TRUE;
}

/** warp.txt, the entrance randomizer's entrances (four strings each); the number loaded. */
static u32 loadEntranceData(ApState* st) {
    u32 size;
    u8* buffer;
    const char* ptr;
    const char* end;
    const char* p;
    u32 strings;
    u32 capacity;
    u32 entriesLoaded;
    ApEntranceData* e;

    st->entranceData = NULL;
    if (st->apSettings == NULL || st->apSettings->entranceRandomizer == 0) {
        return 0;
    }
    buffer = readFile("/msg/US/warp.txt", &size);
    if (buffer == NULL) {
        return 0;
    }
    // count the strings, then allocate exactly that many entries (a fixed 600-entry table took 75 KiB of the
    // default heap in every seed)
    ptr = (const char*)buffer;
    end = ptr + size;
    strings = 0;
    for (p = ptr; p < end; p++) {
        if (*p == ' ' && p > ptr && p[-1] != ' ') {
            strings++;
        }
    }
    capacity = strings / 4;
    st->entranceData =
        capacity ? (ApEntranceData*)__memAlloc(HEAP_DEFAULT, capacity * sizeof(ApEntranceData)) : NULL;
    entriesLoaded = 0;
    while (ptr < end && entriesLoaded < capacity && st->entranceData != NULL) {
        e = &st->entranceData[entriesLoaded];
        if (!readName(e->srcMap, &ptr, end) || !readName(e->srcBero, &ptr, end) ||
            !readName(e->destMap, &ptr, end)) {
            break;
        }
        // the train's maps are their "_a" variants
        if (strncmp(e->destMap, "rsh", 3) == 0) {
            strcat(e->destMap, "_a");
        }
        if (!readName(e->destBero, &ptr, end)) {
            break;
        }
        entriesLoaded++;
    }
    __memFree(HEAP_DEFAULT, buffer);
    return entriesLoaded;
}

/** enemies.bin, the enemy randomizer's battle groups; the number loaded (0 keeps every vanilla group). */
static u32 loadEnemyData(ApState* st) {
    u32 size;
    u8* buffer;
    const u8* ptr;
    const u8* end;
    u16 numEntries;
    BOOL valid;
    u16 i;
    u8 j;
    u8 count;
    u16 source;

    // zero counts keep the vanilla groups if loading or validation fails
    memset(st->enemyLoadouts, 0, sizeof(st->enemyLoadouts));
    buffer = readFile("/mod/enemies.bin", &size);
    if (buffer == NULL) {
        return 0;
    }
    if (size < 2) {
        __memFree(HEAP_DEFAULT, buffer);
        return 0;
    }
    ptr = buffer;
    end = buffer + size;
    numEntries = (u16)((ptr[0] << 8) | ptr[1]);
    ptr += 2;

    // validate the whole indexed table before publishing any loadout
    valid = numEntries == AP_NUM_BATTLE_GROUPS;
    for (i = 0; valid && i < numEntries; i++) {
        if (ptr >= end) {
            valid = FALSE;
            break;
        }
        count = *ptr++;
        if (count < 1 || count > 5 || end - ptr < count) {
            valid = FALSE;
            break;
        }
        ptr += count;
    }
    if (!valid) {
        __memFree(HEAP_DEFAULT, buffer);
        return 0;
    }

    ptr = buffer + 2;
    for (i = 0; i < numEntries; i++) {
        count = *ptr++;
        st->enemyLoadouts[i].enemyCount = count;
        st->enemyLoadouts[i].scalingSource = i; // older files keep per-formation scaling
        for (j = 0; j < count; j++) {
            st->enemyLoadouts[i].enemyIds[j] = *ptr++;
        }
    }

    // singular formations: optionally one big-endian source index per group
    if (end - ptr >= 4 && memcmp(ptr, "EFM1", 4) == 0) {
        ptr += 4;
        valid = end - ptr >= AP_NUM_BATTLE_GROUPS * 2;
        for (i = 0; valid && i < numEntries; i++) {
            source = (u16)((ptr[0] << 8) | ptr[1]);
            ptr += 2;
            if (source >= numEntries || st->enemyLoadouts[source].enemyCount != st->enemyLoadouts[i].enemyCount ||
                memcmp(st->enemyLoadouts[source].enemyIds, st->enemyLoadouts[i].enemyIds,
                       st->enemyLoadouts[i].enemyCount) != 0) {
                valid = FALSE;
            } else {
                st->enemyLoadouts[i].scalingSource = source;
            }
        }
        // sources must be canonical formations, not chains or cycles
        for (i = 0; valid && i < numEntries; i++) {
            source = st->enemyLoadouts[i].scalingSource;
            if (st->enemyLoadouts[source].scalingSource != source) {
                valid = FALSE;
            }
        }
        if (!valid) {
            memset(st->enemyLoadouts, 0, sizeof(st->enemyLoadouts));
            __memFree(HEAP_DEFAULT, buffer);
            return 0;
        }
    }

    __memFree(HEAP_DEFAULT, buffer);
    return numEntries;
}

/** bosses.bin, the boss randomizer's groups; the number in the file. */
static u32 loadBossData(ApState* st) {
    u32 size;
    u8* buffer;
    const u8* ptr;
    u16 numEntries;
    u16 i;
    u8 j;
    u8 enemyCount;

    buffer = readFile("/mod/bosses.bin", &size);
    if (buffer == NULL) {
        return 0;
    }
    ptr = buffer;
    numEntries = (u16)((ptr[0] << 8) | ptr[1]);
    ptr += 2;
    for (i = 0; i < numEntries && i < AP_NUM_BOSS_GROUPS; i++) {
        enemyCount = *ptr++;
        st->bossLoadouts[i].enemyCount = enemyCount;
        for (j = 0; j < 5; j++) {
            st->bossLoadouts[i].enemyIds[j] = 0;
            st->bossLoadouts[i].originalKinds[j] = NULL;
        }
        for (j = 0; j < enemyCount; j++) {
            st->bossLoadouts[i].enemyIds[j] = *ptr++;
        }
    }
    __memFree(HEAP_DEFAULT, buffer);
    return numEntries;
}

void ap_state_Init(void) {
    ApState* st;

    if (ap_state_ptr != NULL) {
        return;
    }
    // the default heap
    st = (ApState*)__memAlloc(HEAP_DEFAULT, sizeof(ApState));
    memset(st, 0, sizeof(ApState));
    ap_state_ptr = st;

    st->apSettings = (APSettings*)AP_SETTINGS_ADDR;
    st->tattleItems = (u16*)AP_TATTLE_ITEMS_ADDR;
    st->maniacItems = (u16*)AP_MANIAC_ITEMS_ADDR;
    *(u32*)AP_RECV_RING_ADDR = 0; // the received-flag ring's head and tail

    loadEnemyData(st);
    loadBossData(st);
    st->entranceDataCount = loadEntranceData(st);
}

/** The state, or NULL before ap_state_Init (boot, before ap_boot). */
ApState* ap_state(void) {
    return ap_state_ptr;
}

/** The seed's settings (Rom.py's block at AP_SETTINGS_ADDR). */
APSettings* ap_settings(void) {
    return (APSettings*)AP_SETTINGS_ADDR;
}
