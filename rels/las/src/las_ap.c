// las (Palace of Shadow): the AP code of this area (was the las subrel's; C since phase 7 of ap/archive/PLAN-mod-port.md).
// C names (ap_las_*) for the area's scripts: rels/las/include/las_ap.h.

#include "las_ap.h"
#include "ap/boss_preview.h"
#include "ap/state.h"
#include "driver/npcdrv.h"
#include "evt/evt_map.h"
#include "evt/evt_npc.h"
#include "evt/evt_snd.h"
#include "manager/evtmgr_cmd.h"
#include <dolphin/mtx.h>

// Gloomtail's replacement needs its own camera unless it is Gloomtail, Hooktail or Bonetail (what the subrel decided
// when the area loaded; the loadouts don't change during play).
static BOOL GloomtailReplaced(void) {
    u8 replacement = ap_state()->bossLoadouts[10].enemyIds[0];
    return ap_settings()->bossRandomizer && replacement != 0x17 && replacement != 0x84 && replacement != 0xab;
}

/** evt_mapobj_flag_onoff(1, on, name, 1) right away, with the script's own arguments put back after. */
static void mapObjHidden(EventEntry* event, s32 on, const char* name) {
    EvtWord* original = event->args;
    EvtWord args[4];

    args[0] = 1;
    args[1] = on;
    args[2] = (EvtWord)name;
    args[3] = 1;
    event->args = args;
    evt_mapobj_flag_onoff(event, TRUE);
    event->args = original;
}

static s32 GloomtailPreviewCamera(EventEntry* event, BOOL isFirstCall) {
    if (isFirstCall) {
        // Vanilla restores the entrance wall for the partner close-up. The replacement's angled shot crosses it
        // again, so hide the wall and foreground arch whenever returning to a replacement boss shot.
        mapObjHidden(event, 1, "S_kesu");
        mapObjHidden(event, 1, "S_archi1");
    }
    return ap_boss_preview_SceneCamera(event, isFirstCall);
}

static s32 RestoreGloomtailPreviewGeometry(EventEntry* event, BOOL isFirstCall) {
    // The native call restores the arch after battle; also restore the wall hidden for the replacement's pre-battle
    // camera.
    if (isFirstCall) {
        mapObjHidden(event, 0, "S_kesu");
    }
    return evt_mapobj_flag_onoff(event, isFirstCall);
}

// Native time=0 walks end only when one frame's step lands within 20 ms of travel of the mark. Steps scale with real
// frame time, so a heavy replacement preview (Smorg) can make every step overshoot that window and the walk never
// ends. Walk for the vanilla travel time instead (a timed move keeps its speed and has no arrival check), then
// finish on the mark.
static s32 ReplacementApproach(EventEntry* event, BOOL isFirstCall, s32 encounter, u8 vanillaEnemy) {
    ApState* st = ap_state();
    EvtWord* original;
    const char* name;
    NpcEntry* npc;
    f32 x;
    f32 z;
    s32 result;

    if (st == NULL || st->apSettings == NULL || !st->apSettings->bossRandomizer ||
        st->bossLoadouts[encounter].enemyIds[0] == vanillaEnemy) {
        return evt_npc_move_position(event, isFirstCall);
    }

    original = event->args;
    name = (const char*)evtGetValue(event, original[0]);
    npc = npcNameToPtr_NoAssert(name);
    x = evtGetFloat(event, original[1]);
    z = evtGetFloat(event, original[2]);
    if (isFirstCall && npc != NULL) {
        // The duration is only read on the first call.
        EvtWord args[6];
        f32 speed;
        Vec delta;
        s32 i;
        for (i = 0; i < 6; ++i) {
            args[i] = original[i];
        }
        speed = evtGetFloat(event, original[4]);
        delta.x = x - npc->position.x;
        delta.y = 0.0f;
        delta.z = z - npc->position.z;
        if (args[3] == 0 && speed > 0.1f) {
            args[3] = (s32)(PSVECMag(&delta) / speed * 1000.0f) + 1;
        }
        event->args = args;
        result = evt_npc_move_position(event, TRUE);
        event->args = original;
    } else {
        result = evt_npc_move_position(event, isFirstCall);
    }

    if (result == EVT_RETURN_DONE && npc != NULL) {
        f32 dx = npc->position.x - x;
        f32 dz = npc->position.z - z;
        if (dx * dx + dz * dz > 1.0f) {
            // Lag or a collision can end the timer off the mark. Finish at the scripted X/Z, retaining floor Y.
            EvtWord positionArgs[4];
            positionArgs[0] = original[0];
            positionArgs[1] = original[1];
            positionArgs[2] = FLOAT(npc->position.y);
            positionArgs[3] = original[2];
            event->args = positionArgs;
            evt_npc_set_position(event, TRUE);
            event->args = original;
        }
    }
    return result;
}

// bonbaba_evt (Gloomtail): the roar before the fight; skipped for a replacement boss
USER_FUNC(ap_las_GloomtailRoar) {
    if (GloomtailReplaced()) {
        return EVT_RETURN_DONE;
    }
    return evt_snd_sfxon_3d_ex(event, isFirstCall);
}

// bonbaba_evt: the boss camera, with the wall and arch hidden for a replacement boss
USER_FUNC(ap_las_GloomtailCamera) {
    if (GloomtailReplaced()) {
        return GloomtailPreviewCamera(event, isFirstCall);
    }
    return ap_boss_preview_SceneCamera(event, isFirstCall);
}

// bonbaba_evt: after the battle, the arch (and for a replacement boss also the wall) comes back
USER_FUNC(ap_las_GloomtailArch) {
    if (GloomtailReplaced()) {
        return RestoreGloomtailPreviewGeometry(event, isFirstCall);
    }
    return evt_mapobj_flag_onoff(event, isFirstCall);
}

// last_evt_3: the Shadow Queen's first phase counts as won (result 1 -> 5)
USER_FUNC(ap_las_sqPhase1BattleResult) {
    s32 ret = evt_npc_get_battle_result(event, isFirstCall);

    if (evtGetValue(event, event->args[0]) == 1) {
        evtSetValue(event, event->args[0], 5);
    }
    return ret;
}

USER_FUNC(ap_las_GrodusDialogue) {
    if (isFirstCall) {
        ap_boss_preview_SetPalaceEncounter(12);
    }
    return ap_boss_preview_SceneDialogue(event, isFirstCall);
}

USER_FUNC(ap_las_BowserReveal) {
    if (isFirstCall) {
        ap_boss_preview_SetPalaceEncounter(11);
    }
    return evt_npc_set_position(event, isFirstCall);
}

USER_FUNC(ap_las_BowserApproach) {
    return ReplacementApproach(event, isFirstCall, 11, 0x90);
}

USER_FUNC(ap_las_SirensApproach) {
    return ReplacementApproach(event, isFirstCall, 9, 0x87);
}

USER_FUNC(ap_las_Queen1Reveal) {
    if (isFirstCall) {
        ap_boss_preview_SetPalaceEncounter(13);
    }
    return evt_npc_set_position(event, isFirstCall);
}

USER_FUNC(ap_las_Queen2Reveal) {
    if (isFirstCall) {
        ap_boss_preview_SetPalaceEncounter(14);
    }
    return evt_npc_set_position(event, isFirstCall);
}

USER_FUNC(ap_las_QueenDefeated) {
    if (isFirstCall) {
        ap_boss_preview_SetPalaceEncounter(-1);
    }
    return evt_npc_set_position(event, isFirstCall);
}
