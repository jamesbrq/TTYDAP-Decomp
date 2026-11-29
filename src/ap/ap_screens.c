// AP: the pause menu's AP screens (include/ap/screens.h; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP
// rel/source/OWR.cpp (WinItemMainHook, WinLogMainHook, trackerHintDisp, trackerScreenDisp, custom_warp_evt,
// confirm_pipe_evt, confirm_save_evt, confirm_travel_evt, handleWarpConfirmResponse, checkValidWarpSequence,
// getWarpUnavailableText, getWarpConfirmText, warpTextBuffer), include/customWarp.h (FastTravelPair) and
// init/OWR.cpp (ApplyMainAssemblyPatches: the marker copy).

#include "ap/screens.h"
#include "ap/save_block.h"
#include "ap/state.h"
#include "ap/tracker.h"
#include "ap/util.h"
#include "countdown.h"
#include "driver/dispdrv.h"
#include "driver/icondrv.h"
#include "driver/msgdrv.h"
#include "driver/seqdrv.h"
#include "driver/swdrv.h"
#include "driver/windowdrv.h"
#include "evt/evt_cmd.h"
#include "evt/evt_lecture.h"
#include "evt/evt_mario.h"
#include "evt/evt_msg.h"
#include "icon_ids.h"
#include "manager/evtmgr.h"
#include "manager/evtmgr_cmd.h"
#include "manager/fontmgr.h"
#include "mario/mario.h"
#include "mario/mario_motion.h"
#include "mario/mario_pouch.h"
#include "pmario_sound.h"
#include "seq/seq_mapchange.h"
#include "system.h"
#include "version.h"
#include "win/win_main.h"
#include <dolphin/gx.h>
#include <dolphin/pad.h>
#include <string.h>

// The game's bodies (win_item.c, win_log.c)
// win_log.c: the hovered marker's help/name tag ("menu_monosiri_<area>"), each marker's area index
extern char main_win_log_name[0x40];
extern u8 win_log_mapGX_arr[MAP_MARKER_COUNT];
// evt_mobj.c (global under AP_MOD): the save block's script
extern EvtWord mobj_save_blk_sysevt[];
// ap_tables.c: the virtual nodes' map prefixes
extern const char ap_marker_prefix_tattle[];
extern const char ap_marker_prefix_cook[];

#define WARP_RETURN_PIPE 0 // mod::custom_warp::WarpType
#define WARP_FAST_TRAVEL 1
#define AREA_VISITED_FLAG 6300 // GSWF(6300 + win_log_mapGX_arr[marker])
#define ICON_FLAGS_2D (ICON_FLAG_2D | ICON_FLAG_FLIP_Y) // the mod's 0x18

static char warpTextBuffer[64];

void ap_screens_InitMarkers(void) {
    APSettings* settings = ap_settings();
    u32 count = MAP_MARKER_VANILLA_COUNT;
    ApMapMarker* m;

    memcpy(ap_map_markers, ap_winLogTubuDt(), sizeof(ApMapMarker) * MAP_MARKER_VANILLA_COUNT);
    if (settings->tattlesanity) {
        m = &ap_map_markers[count++];
        m->x = -58;
        m->y = 2;
        m->big = 1;
        m->type = 0;
        m->progress = 0;
        m->map = ap_marker_prefix_tattle;
    }
    if (settings->cooksanity) {
        m = &ap_map_markers[count++];
        m->x = -22;
        m->y = 2;
        m->big = 1;
        m->type = 0;
        m->progress = 0;
        m->map = ap_marker_prefix_cook;
    }
}

/** Fast travel's arrival point for the hovered marker's area (its dot in tubuDt). */
static void getFastTravelPair(const char** mapName, const char** bero) {
    const ApMapMarker* dots = (const ApMapMarker*)ap_winLogTubuDt();
    const char* prefix = dots[winGetPtr()->log.mapSel].map;

    if (strcmp(prefix, "tik") == 0) {
        *mapName = "tik_01";
        *bero = "dokan_2";
    } else if (strcmp(prefix, "hei") == 0) {
        *mapName = "hei_00";
        *bero = "dokan_2";
    } else if (strcmp(prefix, "nok") == 0) {
        *mapName = "nok_00";
        *bero = "w_bero";
    } else if (strcmp(prefix, "gon") == 0) {
        *mapName = "gon_00";
        *bero = "w_bero";
    } else if (strcmp(prefix, "win") == 0) {
        *mapName = "win_06";
        *bero = "dokan1"; // not a typo
    } else if (strcmp(prefix, "mri") == 0) {
        *mapName = "mri_00";
        *bero = "w_bero";
    } else if (strcmp(prefix, "hou") == 0) {
        *mapName = "win_04";
        *bero = "w_bero";
    } else if (strcmp(prefix, "tou") == 0) {
        *mapName = "tou_01";
        *bero = NULL; // the blimp entrance by default
    } else if (strcmp(prefix, "usu") == 0) {
        *mapName = "usu_00";
        *bero = "dokan_1";
    } else if (strcmp(prefix, "gra") == 0) {
        *mapName = "gra_00";
        *bero = "w_bero";
    } else if (strcmp(prefix, "jin") == 0) {
        *mapName = "gra_06";
        *bero = "sw_bero";
    } else if (strcmp(prefix, "muj") == 0) {
        *mapName = "muj_00";
        *bero = "e_bero";
    } else if (strcmp(prefix, "dou") == 0) {
        *mapName = "muj_05";
        *bero = "w_bero";
    } else if (strcmp(prefix, "eki") == 0) {
        *mapName = "hom_00";
        *bero = "n_bero_1";
    } else if (strcmp(prefix, "rsh") == 0) {
        *mapName = "rsh_01_a";
        *bero = "s_bero";
    } else if (strcmp(prefix, "pik") == 0) {
        *mapName = "pik_00";
        *bero = "n_bero";
    } else if (strcmp(prefix, "sin") == 0) {
        *mapName = "pik_02";
        *bero = "s_bero";
    } else if (strcmp(prefix, "bom") == 0) {
        *mapName = "bom_01";
        *bero = "w_bero";
    } else if (strcmp(prefix, "moo") == 0) {
        *mapName = "moo_00";
        *bero = NULL; // the first landing on the moon uses none too
    } else if (strcmp(prefix, "aji") == 0) {
        *mapName = "aji_19";
        *bero = "w_bero";
    } else if (strcmp(prefix, "las") == 0) {
        *mapName = "las_00";
        *bero = "w_bero";
    } else if (strcmp(prefix, "las_09") == 0) {
        *mapName = "las_09";
        *bero = "w_bero";
    } else {
        *mapName = "gor_01";
        *bero = "s_bero";
    }
}

/** handleWarpConfirmResponse(answer, warp type): on "yes" (0), warps home or to the hovered area. */
static USER_FUNC(handleWarpConfirmResponse) {
    const char* mapName;
    const char* bero;

    (void)isFirstCall;
    if (evtGetValue(event, event->args[0]) == 0) {
        countDownEnd();
        marioChgMot(MARIO_MOTION_STAY);
        // The Glitz Pit's match registration, so it can be made again, and the champion match's flags
        swClear(2388);
        swClear(2383); // match reservation
        swClear(2381); // hallway escort
        // The Pit's floor back to 0
        swByteSet(1321, 0);
        // Stop the music of the areas that set it
        psndBGMOff(513);

        mapName = "gor_01";
        bero = NULL;
        if (evtGetValue(event, event->args[1]) == WARP_FAST_TRAVEL) {
            getFastTravelPair(&mapName, &bero);
        }
        ap_state()->fastTraveling = TRUE;
        seqSetSeq(SEQ_MAP_CHANGE, mapName, bero);
    }
    return EVT_RETURN_DONE;
}

/** checkValidWarpSequence(out): 1 in the scenes that can't be warped out of. */
static USER_FUNC(checkValidWarpSequence) {
    s32 ch2, ch5, ch6;

    (void)isFirstCall;
    ch2 = swByteGet(AP_GSW(13));
    if (7 <= ch2 && ch2 <= 11) {
        evtSetValue(event, event->args[0], 1);
    }
    ch5 = swByteGet(AP_GSW(17));
    if (10 <= ch5 && ch5 <= 18) {
        if (!strcmp(_next_area, "muj") || !strcmp(_next_area, "dou")) {
            evtSetValue(event, event->args[0], 1);
        }
    }
    ch6 = swByteGet(AP_GSW(6));
    if (42 <= ch6 && ch6 <= 43) {
        evtSetValue(event, event->args[0], 1);
    }
    return EVT_RETURN_DONE;
}

/** getWarpUnavailableText(warp type, out text). */
static USER_FUNC(getWarpUnavailableText) {
    const char* text;

    (void)isFirstCall;
    if (evtGetValue(event, event->args[0]) == WARP_RETURN_PIPE) {
#if VERSION == VERSION_JP
        text = "\x83\x8A\x83\x5E\x81\x5B\x83\x93\x83\x70\x83\x43\x83\x76";
#else
        text = "The Return Pipe";
#endif
    } else {
#if VERSION == VERSION_JP
        text = "\x83\x8F\x81\x5B\x83\x76";
#else
        text = "Fast travel";
#endif
    }
#if VERSION == VERSION_JP
    ap_util_snprintf(warpTextBuffer, sizeof(warpTextBuffer),
                     "<system>\n<p>\n%s\x82\xCD\x81\x40\x82\xA2\x82\xDC\n\x82\xC2\x82\xA9\x82\xA6\x82\xDC\x82\xB9\x82\xF1<k>",
                     text);
#else
    ap_util_snprintf(warpTextBuffer, sizeof(warpTextBuffer), "<system>\n<p>\n%s is currently\nunavailable.<k>", text);
#endif
    evtSetValue(event, event->args[1], (EvtWord)&warpTextBuffer[0]);
    return EVT_RETURN_DONE;
}

/** getWarpConfirmText(warp type, out text). */
static USER_FUNC(getWarpConfirmText) {
    const char* locationName;

    (void)isFirstCall;
    if (evtGetValue(event, event->args[0]) == WARP_RETURN_PIPE) {
#if VERSION == VERSION_JP
        ap_util_snprintf(warpTextBuffer, sizeof(warpTextBuffer),
                         "<system>\n<p>\n\x83\x7A\x81\x5B\x83\x80\x82\xD6\x81\x40\x83\x8F\x81\x5B\x83\x76\x82\xB5\x82\xDC\x82\xB7\x82\xA9\x81\x48\n<o>");
#else
        ap_util_snprintf(warpTextBuffer, sizeof(warpTextBuffer), "<system>\n<p>\nWarp home now?\n<o>");
#endif
    } else {
        // The area's name on the journal map (its name tag)
        locationName = msgSearch(main_win_log_name);
#if VERSION == VERSION_JP
        ap_util_snprintf(warpTextBuffer, sizeof(warpTextBuffer),
                         "<system>\n<p>\n%s\x82\xD6\n\x83\x8F\x81\x5B\x83\x76\x82\xB5\x82\xDC\x82\xB7\x82\xA9\x81\x48\n<o>",
                         locationName);
#else
        ap_util_snprintf(warpTextBuffer, sizeof(warpTextBuffer), "<system>\n<p>\nFast travel to\n%s?\n<o>",
                         locationName);
#endif
    }
    evtSetValue(event, event->args[1], (EvtWord)&warpTextBuffer[0]);
    return EVT_RETURN_DONE;
}

// LW(10): the warp type
static EVT_BEGIN(custom_warp_evt)
    CALL(lect_set_systemlevel, 1)
    CALL(evt_mario_key_onoff, 0)
    CALL(checkValidWarpSequence, LW(0))
    IF_INT_EQUAL(LW(0), 1)
        CALL(getWarpUnavailableText, LW(10), LW(0))
        CALL(evt_msg_print, 1, LW(0), 0, 0)
        CALL(evt_mario_key_onoff, 1)
        CALL(lect_set_systemlevel, 0)
        RETURN
    END_IF
    CALL(getWarpConfirmText, LW(10), LW(0))
    CALL(evt_msg_print, 1, LW(0), 0, 0)
#if VERSION == VERSION_JP
    // JP: the select window is as wide as the tag says (the game's JP yes/no: 150); 0 collapses it
    CALL(evt_msg_select, 1, STRING("<select 0 1 150 40>\n\x82\xCD\x81\x40\x82\xA2\n\x82\xA2\x82\xA2\x82\xA6"))
#else
    CALL(evt_msg_select, 1, STRING("<select 0 1 0 40>\nYes\nNo"))
#endif
    CALL(evt_msg_continue)
    IF_INT_EQUAL(LW(0), 0)
        CALL(evt_mario_normalize)
        WAIT_MS(500) // the normalize isn't instant in paper mode
    END_IF
    CALL(handleWarpConfirmResponse, LW(0), LW(10))
    IF_INT_EQUAL(LW(0), 1)
        CALL(evt_mario_key_onoff, 1)
    END_IF
    CALL(lect_set_systemlevel, 0)
    RETURN
EVT_END()

static EVT_BEGIN(confirm_pipe_evt)
    SET_VALUE(LW(10), WARP_RETURN_PIPE)
    CALL_CHILD(custom_warp_evt)
    RETURN
EVT_END()

static EVT_BEGIN(confirm_save_evt)
    CALL(ap_save_block_SetItemSaveActive, 1)
    CALL_CHILD(mobj_save_blk_sysevt)
    CALL(ap_save_block_SetItemSaveActive, 0)
    RETURN
EVT_END()

static EVT_BEGIN(confirm_travel_evt)
    SET_VALUE(LW(10), WARP_FAST_TRAVEL)
    CALL_CHILD(custom_warp_evt)
    RETURN
EVT_END()

/** The scripts start as mobjRunEvent starts mobj_save_blk_sysevt: with evtEntry the selection boxes don't show while
 *  the system level is raised, and some types only run once the pause menu has closed. */
static void runMenuScript(EvtWord* script) {
    evtEntryType(script, 30, 0, 26);
}

BOOL ap_screens_WinItemMain(WindowWork* w, s32* ret) {
    s16 hovered;

    if (w->item.state == 10) {
        if ((w->buttonTrg & PAD_BUTTON_A) && w->item.mode == 1 && marioGetPtr()->characterId == CHARACTER_MARIO) {
            hovered = w->item.skip[w->item.cursor[1]];
            if (hovered == ITEM_GOLDBOB_GUIDE_3_UNUSED) { // the Return Pipe
                runMenuScript(confirm_pipe_evt);
                *ret = -2;
                return TRUE;
            }
            if (hovered == ITEM_TRIPLE_DIP) { // the Save Block key item
                runMenuScript(confirm_save_evt);
                *ret = -2;
                return TRUE;
            }
        }
    }
    return FALSE;
}

// The tracker screen (X on a hovered map node)
static BOOL trackerScreenOpen = FALSE;
static s32 trackerScreenScroll = 0;
static s32 trackerScreenRows = 0;
static BOOL trackerHintShowWarp = FALSE;
static BOOL trackerHintShowList = FALSE;
static char trackerScreenTitle[64];
static s32 trackerScrollHoldFrames = 0;

#define TRACKER_VISIBLE_ROWS 13
static const u32 trackerRowColors[3] = {
    0x9A9A9A00, // AP_LOC_CHECKED: grey
    0x66EE6600, // AP_LOC_AVAILABLE: green
    0xFA807200, // AP_LOC_OUT_OF_LOGIC: red
};

/** Disables fog so the text draws in clean colours (the number prompt's pattern). */
static void fogOff(void) {
    GXColor fogColor;

    fogColor.r = 0x66;
    fogColor.g = 0x06;
    fogColor.b = 0x42;
    fogColor.a = 0x80;
    GXSetFog(GX_FOG_NONE, 0.0f, 0.0f, 0.0f, 0.0f, fogColor);
}

/** A black plate of the given alpha (the mod's u32 colour: alpha only). */
static GXColor plateColor(u8 alpha) {
    GXColor c;

    c.r = 0;
    c.g = 0;
    c.b = 0;
    c.a = alpha;
    return c;
}

static void trackerHintDisp(CameraId cameraId, void* param) {
    static const f32 scale = 0.58f;
    static const f32 iconScale = 0.55f;
    static const f32 iconWidth = 26.0f; // a button icon's footprint in the row
    static const f32 segmentGap = 16.0f;
    static const f32 y = -196.0f;
    const char* warpText = "Warp";
    const char* listText = "Check List";
    f32 warpTextWidth, listTextWidth, width, x;
    Vec iconPos;

    (void)cameraId;
    (void)param;
    fogOff();
    warpTextWidth = (f32)FontGetMessageWidth(warpText) * scale;
    listTextWidth = (f32)FontGetMessageWidth(listText) * scale;

    width = 0.0f;
    if (trackerHintShowWarp) {
        width += iconWidth + warpTextWidth;
    }
    if (trackerHintShowList) {
        width += iconWidth + listTextWidth;
    }
    if (trackerHintShowWarp && trackerHintShowList) {
        width += segmentGap;
    }
    x = -width * 0.5f;
    windowDispGX_Waku_col(x - 8.0f, y + 6.0f, width + 16.0f, 28.0f, 8.0f, 0, plateColor(130));

    if (trackerHintShowWarp) {
        iconPos.x = x + iconWidth * 0.5f - 4.0f;
        iconPos.y = y - 19.0f;
        iconPos.z = 0.0f;
        iconDispGx(&iconPos, ICON_FLAGS_2D, iconScale, ICON_BUTTON_A);
        ap_DrawString(warpText, x + iconWidth, y, 0xFFFFFFFF, scale);
        x += iconWidth + warpTextWidth + segmentGap;
    }
    if (trackerHintShowList) {
        iconPos.x = x + iconWidth * 0.5f - 4.0f;
        iconPos.y = y - 19.0f;
        iconPos.z = 0.0f;
        iconDispGx(&iconPos, ICON_FLAGS_2D, iconScale, ICON_BUTTON_X);
        ap_DrawString(listText, x + iconWidth, y, 0xFFFFFFFF, scale);
    }
}

static void trackerScreenDisp(CameraId cameraId, void* param) {
    static const f32 left = -272.0f;
    static const f32 top = 176.0f;
    static const f32 width = 544.0f;
    static const f32 rowHeight = 21.0f;
    static const f32 rowScale = 0.58f;
    static const f32 footerScale = 0.52f;
    static const f32 legendScale = 0.5f;
    static const f32 legendGap = 14.0f;
    static const char* const legendWords[3] = {"Available", "Out of logic", "Checked"};
    static const u8 legendStatus[3] = {AP_LOC_AVAILABLE, AP_LOC_OUT_OF_LOGIC, AP_LOC_CHECKED};
    const f32 maxRowWidth = width - 24.0f;
    s32 checkedCount = 0;
    s32 availableCount = 0;
    const char* name;
    u8 status;
    char summary[64];
    char footer[96];
    f32 y, scale, rowWidth, footerY, footerWidth, legendTotal, legendX;
    f32 legendWidths[3];
    s32 first, last;
    s32 i;
    Vec bIconPos;

    (void)cameraId;
    (void)param;
    fogOff();
    // A near-opaque black plate over the list
    windowDispGX_Waku_col(left - 8.0f, top + 8.0f, width + 16.0f, 360.0f, 10.0f, 0, plateColor(215));
    ap_DrawString(trackerScreenTitle, left, top - 4.0f, 0xFFFFFFFF, 0.78f);

    // The summary: the live statuses over the whole list
    for (i = 0; i < trackerScreenRows; i++) {
        if (!ap_tracker_GetListRow(i, &name, &status)) {
            break;
        }
        if (status == AP_LOC_CHECKED) {
            checkedCount++;
        } else if (status == AP_LOC_AVAILABLE) {
            availableCount++;
        }
    }
    ap_util_snprintf(summary, sizeof(summary), "Checked: %d/%d    In logic: %d", checkedCount, trackerScreenRows,
                     availableCount);
    ap_DrawString(summary, left, top - 28.0f, 0xFFFFFFFF, 0.55f);

    y = top - 54.0f;
    for (i = 0; i < TRACKER_VISIBLE_ROWS; i++) {
        if (!ap_tracker_GetListRow(trackerScreenScroll + i, &name, &status)) {
            break;
        }
        scale = rowScale;
        rowWidth = (f32)FontGetMessageWidth(name);
        if (rowWidth * scale > maxRowWidth) {
            scale = maxRowWidth / rowWidth;
        }
        ap_DrawString(name, left, y, trackerRowColors[status] | 0xFF, scale);
        y -= rowHeight;
    }

    first = trackerScreenRows == 0 ? 0 : trackerScreenScroll + 1;
    last = trackerScreenScroll + TRACKER_VISIBLE_ROWS;
    if (last > trackerScreenRows) {
        last = trackerScreenRows;
    }
    footerY = top - 56.0f - TRACKER_VISIBLE_ROWS * rowHeight;
    ap_util_snprintf(footer, sizeof(footer), "%d-%d / %d   Up/Down: scroll   L/R: page", first, last,
                     trackerScreenRows);
    ap_DrawString(footer, left, footerY, 0xC8C8C8FF, footerScale);

    // "[B] Close" with the button's sprite
    footerWidth = (f32)FontGetMessageWidth(footer) * footerScale;
    bIconPos.x = left + footerWidth + 24.0f;
    bIconPos.y = footerY - 19.0f;
    bIconPos.z = 0.0f;
    iconDispGx(&bIconPos, ICON_FLAGS_2D, 0.5f, ICON_BUTTON_B);
    ap_DrawString("Close", left + footerWidth + 38.0f, footerY, 0xC8C8C8FF, footerScale);

    // The legend: the status words in their colours, right-aligned on the title line
    legendTotal = 0.0f;
    for (i = 0; i < 3; i++) {
        legendWidths[i] = (f32)FontGetMessageWidth(legendWords[i]) * legendScale;
        legendTotal += legendWidths[i];
    }
    legendTotal += legendGap * 2.0f;
    legendX = left + width - legendTotal;
    for (i = 0; i < 3; i++) {
        ap_DrawString(legendWords[i], legendX, top - 6.0f, trackerRowColors[legendStatus[i]] | 0xFF, legendScale);
        legendX += legendWidths[i] + legendGap;
    }
}

/** The open tracker screen's input: B or X closes it; up/down (held: after 12 frames, every other frame), L/R a
 *  page. */
static void trackerScreenInput(WindowWork* w) {
    u32 pressed = w->buttonTrg;
    s32 maxScroll;
    u32 heldButtons;
    s8 stickY;
    BOOL holdUp, holdDown;
    s32 delta;

    if (pressed & (PAD_BUTTON_B | PAD_BUTTON_X)) {
        trackerScreenOpen = FALSE;
        psndSFXOn((const char*)0x20013);
        return;
    }
    maxScroll = trackerScreenRows > TRACKER_VISIBLE_ROWS ? trackerScreenRows - TRACKER_VISIBLE_ROWS : 0;
    heldButtons = keyGetButton(0);
    stickY = keyGetStickY(0);
    holdUp = (heldButtons & PAD_BUTTON_UP) || stickY > 40;
    holdDown = (heldButtons & PAD_BUTTON_DOWN) || stickY < -40;
    delta = 0;
    if (pressed & PAD_BUTTON_UP) {
        delta--;
    }
    if (pressed & PAD_BUTTON_DOWN) {
        delta++;
    }
    if (holdUp || holdDown) {
        trackerScrollHoldFrames++;
        if (trackerScrollHoldFrames == 1 && !(pressed & (PAD_BUTTON_UP | PAD_BUTTON_DOWN))) {
            delta += holdDown ? 1 : -1;
        }
        if (trackerScrollHoldFrames > 12 && (trackerScrollHoldFrames & 1) == 0) {
            delta += holdDown ? 1 : -1;
        }
    } else {
        trackerScrollHoldFrames = 0;
    }
    if (pressed & PAD_TRIGGER_L) {
        delta -= TRACKER_VISIBLE_ROWS;
    }
    if (pressed & PAD_TRIGGER_R) {
        delta += TRACKER_VISIBLE_ROWS;
    }
    trackerScreenScroll += delta;
    if (trackerScreenScroll > maxScroll) {
        trackerScreenScroll = maxScroll;
    }
    if (trackerScreenScroll < 0) {
        trackerScreenScroll = 0;
    }
    dispEntry(CAMERA_DEBUG_3D, 150.0f, DISP_MODE_ALPHA_TEST, trackerScreenDisp, NULL);
}

BOOL ap_screens_WinLogMain(WindowWork* w, s32* ret) {
    const char* prefix;
    BOOL virtualNode, fastTravel, trackerReady;
    const char* title;

    if (w->log.state == 10) { // the map is open
        if (trackerScreenOpen) {
            trackerScreenInput(w);
            *ret = 0;
            return TRUE;
        }
        if (w->log.mapSel < 0) { // no location selected
            return FALSE;
        }

        // The extended marker table (the 93 dots and the tattle / cook nodes)
        prefix = ap_map_markers[w->log.mapSel].map;
        virtualNode = prefix && (strncmp(prefix, "tattle", 7) == 0 || strncmp(prefix, "cook", 7) == 0);
        fastTravel = ap_settings()->fastTravel != 0 && !virtualNode &&
                     swGet(AREA_VISITED_FLAG + win_log_mapGX_arr[w->log.mapSel]);
        trackerReady = ap_tracker_Ready();
        if (trackerReady || fastTravel) {
            trackerHintShowWarp = fastTravel;
            trackerHintShowList = trackerReady;
            dispEntry(CAMERA_DEBUG_3D, 150.0f, DISP_MODE_ALPHA_TEST, trackerHintDisp, NULL);
        }

        if ((w->buttonTrg & PAD_BUTTON_X) && trackerReady) {
            trackerScreenRows = ap_tracker_BuildNodeList(prefix);
            trackerScreenScroll = 0;
            // The hovered node's name, as the map page shows it
            title = msgSearch(main_win_log_name);
            ap_util_snprintf(trackerScreenTitle, sizeof(trackerScreenTitle), "%s", title ? title : "Checks");
            trackerScreenOpen = TRUE;
            psndSFXOn((const char*)0x20012);
            *ret = 0; // the normal "stay" return (-1: the tab bar takes over, -2: close the menu)
            return TRUE;
        }

        if (!fastTravel) {
            return FALSE;
        }
        if ((w->buttonTrg & PAD_BUTTON_A) && marioGetPtr()->characterId == CHARACTER_MARIO) {
            if (!swGet(AREA_VISITED_FLAG + win_log_mapGX_arr[w->log.mapSel])) {
                psndSFXOn((const char*)0x20013);
                return FALSE;
            }
            runMenuScript(confirm_travel_evt);
            *ret = -2;
            return TRUE;
        }
    } else if (trackerScreenOpen) {
        // The map page closed some other way: the overlay doesn't stay armed
        trackerScreenOpen = FALSE;
    }
    return FALSE;
}
