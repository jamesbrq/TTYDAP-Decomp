// AP: the Crystal Stars as AP items (include/ap/starstone.h; ap/archive/PLAN-mod-port.md phase 7). Ported from TTYDAP
// rel/source/AP/main.cpp (main_evt_sub_starstone_evt, starstone_* scripts, handleIntermissionSkip,
// itemHandleStarstone, powerupBlkStarstoneRotation and the starstone natives).

#include "ap/starstone.h"
#include "ap/area_api.h"
#include "ap/state.h"
#include "driver/effdrv.h"
#include "driver/icondrv.h"
#include "driver/itemdrv.h"
#include "driver/swdrv.h"
#include "eff/eff_starstone.h"
#include "evt/evt_bero.h"
#include "evt/evt_cam.h"
#include "evt/evt_eff.h"
#include "evt/evt_item.h"
#include "evt/evt_lecture.h"
#include "evt/evt_mario.h"
#include "evt/evt_memcard.h"
#include "evt/evt_party.h"
#include "evt/evt_snd.h"
#include "evt/evt_sub.h"
#include "manager/evtmgr.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario.h"
#include "mario/mario_cam.h"
#include "mario/mario_motion.h"
#include "mario/mario_pouch.h"
#include "party/party_motion.h"
#include "pmario_sound.h"
#include "seq/seq_mapchange.h"
#include <string.h>

USER_FUNC(stone_ry); // evt_sub.c (AP: global)
USER_FUNC(stone_bg); // evt_sub.c (AP: global)

static USER_FUNC(handleIntermissionSkip);
static USER_FUNC(starstoneParamInit);
static USER_FUNC(starstoneParamClean);
static USER_FUNC(marioGetRot);
static USER_FUNC(getStarstoneName);
static USER_FUNC(pouchStarstoneItem);
static USER_FUNC(setIconRenderPriority);
static USER_FUNC(starstoneRunItemEvent);
static USER_FUNC(starstoneCheckGoalComplete);

EVT_BEGIN(ap_starstone_save_evt)
    CALL(handleIntermissionSkip, LW(1), LW(2), LW(3), LF(8))
    IF_INT_EQUAL(LW(1), 1)
        CALL(evt_mario_init_camid)
        CALL(evt_party_init_camid, 0)
        CALL(evt_mario_key_onoff, 1)
        CALL(evt_bero_mapchange, LW(2), LW(3))
        RETURN
    END_IF
    SET_VALUE(LF(10), 0)
#if VERSION >= VERSION_US
    CALL_CHILD(evt_memcard_save_wrapper) // the mod's unk_evt_803bac3c
#else
    CALL_CHILD(evt_memcard_save) // JP has no evt_memcard_save_wrapper (US+: this and a 1 s wait)
#endif
    CALL(evt_mario_init_camid)
    CALL(evt_party_init_camid, 0)
    SET_VALUE(LW(1), 0)
    RETURN
EVT_END()

static EVT_BEGIN(starstone_item_evt)
    CALL(starstoneParamInit, LW(0), LW(1))
    CALL(marioGetRot, LW(2))
    CALL(stone_ry, LW(1), LW(2))
    SET_VALUE(GSWF(6119), 1)
    CALL(evt_snd_bgmoff_f, 512, 2000)
    CALL(evt_snd_bgmoff, 513)
    CALL(evt_snd_envoff_f, 512, 2000)
    CALL_CHILD(evt_sub_starstone)
    RETURN
EVT_END()

EVT_BEGIN(ap_starstone_end_evt)
    CALL(evt_snd_bgmoff, 513)
    SET_VALUE(GSW(1725), 0)
    IF_INT_NOT_EQUAL(GSWF(6119), 1)
        CALL(evt_snd_bgmon, 288, 0)
        CALL(evt_snd_bgmon, 512, STRING("BGM_EVT_STAGE_CLEAR1"))
        RETURN
    END_IF
    CALL(starstoneParamClean)
    CALL(evt_item_delete, LW(7))
    CALL(evt_eff_softdelete, STRING("sub_hikari"))
    CALL(evt_eff_delete, STRING("sub_bg"))
    CALL(evt_mario_set_pose, STRING("M_S_1"))
    CALL(evt_cam3d_evt_off, 500, 11)
    CALL(evt_party_run, 0)
    CALL(lect_set_systemlevel, 0)
    CALL(evt_mario_key_onoff, 1)
    CALL(starstoneRunItemEvent)
    CALL(starstoneCheckGoalComplete)
    RETURN
EVT_END()

EVT_BEGIN(ap_starstone_cam_z)
    CALL(marioGetRot, LW(10))
    DIVIDE_FLOAT(LW(10), 90) // the mod's DIVF(LW(10), 90.0f): the same word
    SWITCH(LW(10))
        CASE_EQUAL(0)
            SET_VALUE(LW(11), 0)
            SET_VALUE(LW(12), 397)
        CASE_EQUAL(1)
            SET_VALUE(LW(11), -397)
            SET_VALUE(LW(12), 0)
        CASE_EQUAL(2)
            SET_VALUE(LW(11), 0)
            SET_VALUE(LW(12), -397)
        CASE_EQUAL(3)
            SET_VALUE(LW(11), 397)
            SET_VALUE(LW(12), 0)
        CASE_DEFAULT
            SET_VALUE(LW(11), 0)
            SET_VALUE(LW(12), 397)
    END_SWITCH
    SET_VALUE(GSW(1725), LW(10))
    CALL(evt_cam3d_evt_set_rel, LW(11), 50, LW(12), 0, 70, 25, 2000, 11)
    RETURN
EVT_END()

EVT_BEGIN(ap_starstone_eff_z)
    SWITCH(LW(10))
        CASE_EQUAL(0)
            ADD(LW(2), -10)
        CASE_EQUAL(1)
            ADD(LW(0), 10)
        CASE_EQUAL(2)
            ADD(LW(2), 10)
        CASE_EQUAL(3)
            ADD(LW(0), -10)
        CASE_DEFAULT
            ADD(LW(2), -10)
    END_SWITCH
    RETURN
EVT_END()

static EVT_BEGIN(starstone_rotation_evt)
    CALL(getStarstoneName, LW(1))
    CALL(marioGetRot, LW(2))
    CALL(stone_ry, LW(1), LW(2))
    RETURN
EVT_END()

EVT_BEGIN(ap_starstone_interpolate_angle)
    SET_FLOAT_VALUE(LW(9), LW(3))
    CALL(marioGetRot, LW(11))
    SET_VALUE(LW(12), 3600)
    SUBTRACT(LW(12), LW(11))
    RETURN
EVT_END()

EVT_BEGIN(ap_starstone_item_handler)
    CALL(evt_mario_key_onoff, 0)
    CALL(evt_party_stop, 0)
    CALL(pouchStarstoneItem, LW(2), LW(1), LW(0))
    RETURN
EVT_END()

EVT_BEGIN(ap_starstone_item_z)
    CALL(stone_bg, LW(7))
    CALL(setIconRenderPriority, LW(7))
    RETURN
EVT_END()

/** The Crystal Stars Mario holds. */
static u8 crystalStarCount(void) {
    u8 count = 0;
    s32 i;

    for (i = 114; i <= 120; i++) {
        if (pouchCheckItem(i) > 0) {
            count++;
        }
    }
    return count;
}

/**
 * USER_FUNC(handleIntermissionSkip, out, map, bero, LF(8)): LW(1) 1 and the map change to make when the star ends
 * the run (the crystal-star goal: end_00) or skips Peach's and Bowser's intermission (the setting: the chapter's
 * progress set past it, on to the map after it); 0 to save and go on as vanilla. Not for the Doopliss scene
 * (args[3] 1).
 */
static USER_FUNC(handleIntermissionSkip) {
    ApState* st = ap_state();
    APSettings* settings = ap_settings();
    u8 count;

    (void)isFirstCall;
    st->starItemPtr = NULL;
    st->starstoneName = NULL;
    st->starstoneFunctionPtr = NULL;

    count = crystalStarCount();
    if (settings->goal == 2 && count >= settings->goalStars && swGet(6120) == 0 &&
        evtGetValue(event, event->args[3]) != 1) {
        swSet(6120);
        evtSetValue(event, event->args[1], (EvtWord)"end_00");
        evtSetValue(event, event->args[2], 0);
        evtSetValue(event, event->args[0], 1);
        return EVT_RETURN_DONE;
    }

    if (!settings->intermissions || evtGetValue(event, event->args[3]) == 1) {
        evtSetValue(event, event->args[0], 0);
        return EVT_RETURN_DONE;
    }

    if (!strcmp(_next_area, "gon")) {
        swByteSet(1711, 17);
        evtSetValue(event, event->args[1], (EvtWord)"gon_10");
        evtSetValue(event, event->args[2], (EvtWord)"w_bero");
    } else if (!strcmp(_next_area, "mri")) {
        swByteSet(1713, 20);
        evtSetValue(event, event->args[1], (EvtWord)"mri_00");
        evtSetValue(event, event->args[2], (EvtWord)"ne_bero");
    } else if (!strcmp(_next_area, "tou")) {
        swByteSet(1703, 31);
        evtSetValue(event, event->args[1], (EvtWord)"tou_01");
        evtSetValue(event, event->args[2], (EvtWord)"a_door_mon");
        if (ap_tou_ranking_reset != NULL) { // main.dol can't import tou: tou registers it while loaded (area_api.c)
            ap_tou_ranking_reset();
        }
        swSet(2500);
    } else if (!strcmp(_next_area, "jin")) {
        swByteSet(1715, 17);
        evtSetValue(event, event->args[1], (EvtWord)"jin_00");
        evtSetValue(event, event->args[2], (EvtWord)"n_bero_2");
    } else if (!strcmp(_next_area, "muj")) {
        swByteSet(1717, 29);
        if (swByteGet(1705) < 7) {
            swByteSet(1705, 11);
        }
        evtSetValue(event, event->args[1], (EvtWord)"muj_01");
        evtSetValue(event, event->args[2], (EvtWord)"n_bero_02");
    } else if (!strcmp(_next_area, "pik")) {
        swByteSet(1706, 53);
        evtSetValue(event, event->args[1], (EvtWord)"pik_03");
        evtSetValue(event, event->args[2], (EvtWord)"next");
    } else if (!strcmp(_next_area, "aji")) {
        swByteSet(1707, 21);
        evtSetValue(event, event->args[1], (EvtWord)"aji_18");
        evtSetValue(event, event->args[2], (EvtWord)"e_bero");
    }

    evtSetValue(event, event->args[0], 1);
    return EVT_RETURN_DONE;
}

s32 ap_starstone_ItemHandle(ItemEntry* item) {
    ApState* st = ap_state();

    if (item == NULL) {
        return 0;
    }
    if (st->starItemPtr == item) {
        return 1;
    }
    if (item->itemId < 114 || item->itemId > 120) {
        return 0;
    }
    st->starItemPtr = item;
    evtEntryType(starstone_item_evt, 30, 0, 26);
    marioChgMot(MARIO_MOTION_STAY);
    return 1;
}

/** USER_FUNC(starstoneParamInit, star, name): the picked-up star's number (1..7) and item name. */
static USER_FUNC(starstoneParamInit) {
    ItemEntry* item = (ItemEntry*)ap_state()->starItemPtr;

    (void)isFirstCall;
    if (item == NULL) {
        return EVT_RETURN_BLOCK;
    }
    evtSetValue(event, event->args[0], item->itemId - 113);
    evtSetValue(event, event->args[1], (EvtWord)item->name);
    return EVT_RETURN_DONE;
}

/** USER_FUNC(starstoneParamClean): the star's shine sound off, its collected flag set and the item deleted; keeps
 *  its pickup script for starstoneRunItemEvent. */
static USER_FUNC(starstoneParamClean) {
    ApState* st = ap_state();
    ItemEntry* item = (ItemEntry*)st->starItemPtr;
    EffectEntry* eff = item->effect;

    (void)event;
    (void)isFirstCall;
    if (eff != NULL) {
        EffStarStoneWork* effWork = (EffStarStoneWork*)eff->userdata;
        if (effWork != NULL) {
            if (effWork->flags & STAR_STONE_FLAG_SHINE_SFX_ON) {
                psndSFXOff(effWork->sfx);
                effWork->flags &= (u16)~STAR_STONE_FLAG_SHINE_SFX_ON;
            }
        }
    }

    // Set GSWF flag
    if (item->collectFlag >= 0) {
        swSet(item->collectFlag);
    }

    // Set state to 9 (deletion state)
    item->mode = 9;
    item->subState = 0;
    marioSetCamId(CAMERA_3D);

    st->starstoneFunctionPtr = item->evtCode;
    st->starItemPtr = NULL;
    return EVT_RETURN_DONE;
}

/** USER_FUNC(marioGetRot, out): Mario's move direction + 1 (degrees, float). */
static USER_FUNC(marioGetRot) {
    (void)isFirstCall;
    evtSetFloat(event, event->args[0], marioGetPtr()->moveDirection + 1.0f);
    return EVT_RETURN_DONE;
}

void ap_starstone_PowerupBlkRotation(const char* itemName, s32 itemId) {
    if (itemId < 114 || itemId > 120) {
        return;
    }
    ap_state()->starstoneName = itemName;
    evtEntry(starstone_rotation_evt, 0, 0);
}

static USER_FUNC(getStarstoneName) {
    (void)isFirstCall;
    evtSetValue(event, event->args[0], (EvtWord)ap_state()->starstoneName);
    return EVT_RETURN_DONE;
}

/** USER_FUNC(pouchStarstoneItem, label, name, star): the star (or the AP item in its place) into the pouch unless
 *  star is -1; the label evt_sub_starstone continues at. */
static USER_FUNC(pouchStarstoneItem) {
    ApState* st = ap_state();
    s32 itemId;

    (void)isFirstCall;
    if (st->starItemPtr == NULL) {
        st->starItemPtr = itemNameToPtr((char*)evtGetValue(event, event->args[1]));
    }
    itemId = ((ItemEntry*)st->starItemPtr)->itemId;
    if (evtGetValue(event, event->args[2]) != -1) {
        pouchGetItem(itemId);
    }
    // evt_sub_starstone continues at its LABEL(90), past the star switch (evt_sub.c)
    evtSetValue(event, event->args[0], 90);
    return EVT_RETURN_DONE;
}

/** USER_FUNC(setIconRenderPriority, name): the star's icon drawn by the 3D effect camera (in front of the
 *  stage-clear background). */
static USER_FUNC(setIconRenderPriority) {
    IconEntry* icon = iconNameToPtr((const char*)evtGetValue(event, event->args[0]));

    (void)isFirstCall;
    if (icon != NULL) {
        icon->uflags |= ICON_FLAG_CAM_EFFECT_A; // the mod's 0x100
    }
    return EVT_RETURN_DONE;
}

static USER_FUNC(starstoneRunItemEvent) {
    ApState* st = ap_state();

    (void)event;
    (void)isFirstCall;
    if (st->starstoneFunctionPtr == NULL) {
        return EVT_RETURN_DONE;
    }
    evtEntry(st->starstoneFunctionPtr, 0, 0);
    st->starstoneFunctionPtr = NULL;
    return EVT_RETURN_DONE;
}

static USER_FUNC(starstoneCheckGoalComplete) {
    u8 count;

    (void)event;
    (void)isFirstCall;
    count = crystalStarCount();
    if (ap_settings()->goal == 2 && count >= ap_settings()->goalStars && swGet(6120) == 0) {
        // Let the caller finish its pickup/chest event before the goal transition.
        swSet(6121);
    }
    return EVT_RETURN_DONE;
}
