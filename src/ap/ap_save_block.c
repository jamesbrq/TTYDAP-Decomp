// AP: the item save block (ap/archive/PLAN-mod-port.md phase 1), ported from TTYDAP rel/source/SaveBlock.cpp.
// The map's door interiors are recorded as its doors are set up (door_entry, evt_door_param). An item save
// (the Save Block item; OWR.cpp's script sets SetItemSaveActive around it) made while Mario is inside one is
// written with Mario at that interior's exterior door instead. Live coordinates and ordinary saves are untouched.

#include "ap/save_block.h"
#include "driver/hitdrv.h"
#include "driver/mapdrv.h"
#include "evt/evt_door.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario_hit.h"
#include "mario/mariost.h"
#include <string.h>

// The two door systems keep their definitions in different layouts
typedef struct ApInterior {
    const u32* definition; // the door's definition
    const f32* runtime;    // door_entry's runtime record (NULL for an evt_door_param door)
    const char* group;     // the interior's map object group
} ApInterior;

static ApInterior interiors[64];
static u32 interiorCount;
static BOOL itemSaveActive;

/** The string pointer at byte offset offset of a door definition. */
static const char* nameAt(const u32* definition, u32 offset) {
    return (const char*)definition[offset / 4];
}

static void registerInterior(const u32* definition, const f32* runtime, const char* group) {
    u32 i;

    if (definition == NULL || group == NULL) {
        return;
    }
    for (i = 0; i < interiorCount; i++) {
        if (interiors[i].definition == definition) {
            return;
        }
    }
    if (interiorCount < sizeof(interiors) / sizeof(interiors[0])) {
        interiors[interiorCount].definition = definition;
        interiors[interiorCount].runtime = runtime;
        interiors[interiorCount].group = group;
        interiorCount++;
    }
}

void ap_save_block_ResetMap(void) {
    interiorCount = 0;
    itemSaveActive = FALSE;
}

void ap_save_block_DoorEntry(EventEntry* event) {
    const u32* runtime = (const u32*)evtGetValue(event, event->args[1]);

    if (runtime != NULL) {
        const u32* definition = (const u32*)runtime[0];
        registerInterior(definition, (const f32*)runtime, nameAt(definition, 0x2C));
    }
}

void ap_save_block_DoorParam(EventEntry* event) {
    if (evtGetValue(event, event->args[1]) == 3) {
        const u32* definition = (const u32*)evtGetValue(event, event->args[0]);
        if (definition != NULL) {
            registerInterior(definition, NULL, nameAt(definition, 0x20));
        }
    }
}

/** The exterior approach point of the first recorded interior Mario is in (its map object shown). */
static BOOL getInteriorExit(Vec* position) {
    u32 i;

    for (i = 0; i < interiorCount; i++) {
        const ApInterior* interior = &interiors[i];
        const u32* definition = interior->definition;
        MapObject* object = mapGetMapObj(interior->group);

        // door setup hides the interior (flag 1); entering shows it
        if (object == NULL || (object->flags & 1)) {
            continue;
        }
        if (interior->runtime != NULL) {
            const char* outsideHit = nameAt(definition, 0x10);
            if (outsideHit == NULL) {
                continue;
            }
            hitObjGetPos(outsideHit, position);
            // in_pos is the exterior approach point; out_pos is indoors
            position->x = interior->runtime[1];
            position->z = interior->runtime[3];
        } else {
            Vec inside = {0.0f, 0.0f, 0.0f};
            if (nameAt(definition, 0x10) == NULL) {
                continue;
            }
            // mode 5 gives the exterior approach point, mode 4 the inside one
            door_position_sub(definition[1], nameAt(definition, 0x0C), nameAt(definition, 0x10),
                              nameAt(definition, 0x14), &inside, position, FALSE);
        }
        return TRUE;
    }
    return FALSE;
}

/** Puts position on the floor below it with Mario's ground filter, plus evt_mario_get_pos's foot clearance. */
static void placeFeetOnFloor(Vec* position) {
    HitCheckQuery query;

    memset(&query, 0, sizeof(query));
    query.targetPos = *position;
    query.targetPos.y += 30.0f;
    query.targetDir.y = -1.0f;
    query.targetDistance = 150.0f;
    if (hitCheckVecFilter(&query, chkfilterVec) != NULL && query.hitNormal.y > 0.5f) {
        position->y = query.hitPos.y;
    }
    position->y += 1.0f; // evt_mario_get_pos mode 1 subtracts this
}

USER_FUNC(ap_save_block_SetItemSaveActive) {
    itemSaveActive = evtGetValue(event, event->args[0]) != 0;
    return EVT_RETURN_DONE;
}

void* ap_copySaveWork(void* dst, const void* src, u32 size) {
    Vec exit = {0.0f, 0.0f, 0.0f};

    memcpy(dst, src, size);
    if (itemSaveActive && getInteriorExit(&exit)) {
        placeFeetOnFloor(&exit);
        ((GlobalWork*)dst)->savePlayerPos = exit;
    }
    return dst;
}
