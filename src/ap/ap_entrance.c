// AP: the entrance randomizer and the area-visit flags (include/ap/entrance.h; ap/archive/PLAN-mod-port.md phase 8c). Ported
// from TTYDAP rel/source/OWR.cpp (getDestination, entranceSequenceUpdate, setFirstVisitSW, kErFirstVisitRooms).

#include "ap/entrance.h"
#include "ap/state.h"
#include "driver/swdrv.h"
#include "mario/mario.h"
#include <string.h>

typedef struct FirstVisitRoom {
    const char* map;
    u16 sw;
} FirstVisitRoom;

// With the entrance randomizer a node's flag only proves you can stand at its fast-travel arrival point, so exactly
// the arrival room (src/ap/ap_screens.c's fast-travel table) sets it. win_04 (the hou node) is handled in code for the
// cutscene guard, rsh_01 in code too (its names carry a phase suffix).
static const FirstVisitRoom erFirstVisitRooms[] = {
    {"gor_01", 6300}, // Rogueport
    {"tik_01", 6301}, // Rogueport Sewers
    {"hei_00", 6302}, // Petal Meadows
    {"nok_00", 6303}, // Petalburg
    {"gon_00", 6304}, // Hooktail's Castle
    {"win_06", 6305}, // Boggly Woods
    {"mri_00", 6306}, // Great Tree
    {"tou_01", 6308}, // Glitzville
    {"usu_00", 6309}, // Twilight Town
    {"gra_00", 6310}, // Twilight Trail
    {"gra_06", 6311}, // Creepy Steeple
    {"muj_00", 6312}, // Keelhaul Key
    {"muj_05", 6313}, // Pirate's Grotto
    {"hom_00", 6314}, // Riverside Station
    {"pik_00", 6315}, // Poshley Heights
    {"pik_02", 6316}, // Poshley Sanctum
    {"bom_01", 6317}, // Fahr Outpost
    {"moo_00", 6318}, // Moon
    {"aji_19", 6319}, // X-Naut Fortress
    {"las_00", 6320}, // Palace of Shadow
    {"las_09", 6322}, // Riddle Tower
};

void ap_entrance_SetFirstVisit(const char* map) {
    u32 i;

    if (ap_settings()->entranceRandomizer != 0) {
        // Flurrie's house (hou node): not during the missing-necklace cutscene (control locked)
        if (strcmp(map, "win_04") == 0) {
            if (!marioCtrlOffChk()) {
                swSet(6307);
            }
            return;
        }
        // Excess Express: the warp arrives in rsh_01, any story phase
        if (strncmp(map, "rsh_01", 6) == 0) {
            swSet(6321);
            return;
        }
        for (i = 0; i < sizeof(erFirstVisitRooms) / sizeof(erFirstVisitRooms[0]); i++) {
            if (strcmp(map, erFirstVisitRooms[i].map) == 0) {
                swSet(erFirstVisitRooms[i].sw);
                return;
            }
        }
        return;
    }

    // Vanilla layout: the original entry-map rules
    if (strncmp(map, "gor", 3) == 0) {
        swSet(6300);
    } else if (strncmp(map, "tik", 3) == 0) {
        swSet(6301);
    } else if (strcmp(map, "hei_00") == 0) {
        swSet(6302);
    } else if (strncmp(map, "nok", 3) == 0) {
        swSet(6303);
    } else if (strncmp(map, "gon", 3) == 0) {
        swSet(6304);
    } else if (strncmp(map, "win", 3) == 0 && strcmp(map, "win_04") != 0 && strcmp(map, "win_05") != 0) {
        swSet(6305);
    } else if (strncmp(map, "mri", 3) == 0) {
        swSet(6306);
    } else if (!marioCtrlOffChk() && strcmp(map, "win_04") == 0) { // the missing-necklace cutscene
        swSet(6307);
    } else if (strncmp(map, "tou", 3) == 0) {
        swSet(6308);
    } else if (strncmp(map, "usu", 3) == 0) {
        swSet(6309);
    } else if (strcmp(map, "gra_00") == 0) {
        swSet(6310);
    } else if (strcmp(map, "gra_06") == 0) {
        swSet(6311);
    } else if (strcmp(map, "muj_05") == 0 || strncmp(map, "dou", 3) == 0) {
        swSet(6313);
    } else if (strncmp(map, "muj", 3) == 0) {
        swSet(6312);
    } else if (strncmp(map, "hom", 3) == 0) {
        swSet(6314);
    } else if (strcmp(map, "pik_00") == 0 || strcmp(map, "pik_01") == 0) {
        swSet(6315);
    } else if (strcmp(map, "pik_02") == 0) {
        swSet(6316);
    } else if (strcmp(map, "bom_01") == 0 || strcmp(map, "bom_02") == 0) {
        swSet(6317);
    } else if (strncmp(map, "moo", 3) == 0) {
        swSet(6318);
    } else if (strncmp(map, "aji", 3) == 0) {
        swSet(6319);
    } else if (strcmp(map, "las_09") == 0) {
        swSet(6322);
    } else if (strncmp(map, "las", 3) == 0) {
        swSet(6320);
    } else if (strncmp(map, "rsh", 3) == 0) {
        swSet(6321);
    }
}

/** A shuffled entrance into a Blooper pipe: its fight counts as done. */
static void entranceSequenceUpdate(const char* destMap, const char* destBero) {
    if (strcmp(destMap, "tik_02") == 0 && strcmp(destBero, "dokan") == 0) {
        swSet(6056); // Blooper fight
    }
    if (strcmp(destMap, "tik_16") == 0 && strcmp(destBero, "dokan_1") == 0) {
        swSet(1345); // Blooper fight
    }
    if (strcmp(destMap, "tik_16") == 0 && strcmp(destBero, "dokan_2") == 0) {
        swSet(1346); // Blooper fight
    }
    if (strcmp(destMap, "tik_17") == 0 && strcmp(destBero, "dokan_1") == 0) {
        swSet(1348); // Blooper fight
    }
    if (strcmp(destMap, "tik_17") == 0 && strcmp(destBero, "dokan_2") == 0) {
        swSet(1349); // Blooper fight
    }
    if (strcmp(destMap, "muj_05") == 0 && strcmp(destBero, "e_bero") == 0) {
        swSet(6056); // Blooper fight
    }
}

BOOL ap_entrance_GetDestination(ApEntranceData* entranceData, u32 count, const char* srcMap, const char* srcBero,
                                const char** outDestMap, const char** outDestBero) {
    ApState* st = ap_state();
    char mapBuf[16];
    const char* mapToCompare;
    const char* searchBero;
    const char* entrySrcBero;
    u32 i;

    if (!srcBero) {
        srcBero = "null";
    }
    if (!entranceData || !srcMap || !outDestMap || !outDestBero || st->fastTraveling || !st->apSettings->inGame) {
        return FALSE;
    }

    // The Excess Express maps match on their first 6 characters
    mapToCompare = srcMap;
    if (strncmp(srcMap, "rsh", 3) == 0 && strlen(srcMap) > 6) {
        strncpy(mapBuf, srcMap, 6);
        mapBuf[6] = '\0';
        mapToCompare = mapBuf;
    }
    // "null" compares as ""
    searchBero = (strcmp(srcBero, "null") == 0) ? "" : srcBero;

    for (i = 0; i < count; ++i) {
        if (strcmp(entranceData[i].srcMap, mapToCompare) != 0) {
            continue;
        }
        entrySrcBero = (strcmp(entranceData[i].srcBero, "null") == 0) ? "" : entranceData[i].srcBero;
        if (strcmp(entrySrcBero, searchBero) != 0) {
            continue;
        }
        *outDestMap = entranceData[i].destMap;
        // "null": no entrance
        if (strcmp(entranceData[i].destBero, "null") == 0) {
            *outDestBero = NULL;
        } else {
            *outDestBero = entranceData[i].destBero;
        }
        entranceSequenceUpdate(*outDestMap, *outDestBero);
        return TRUE;
    }
    return FALSE;
}
