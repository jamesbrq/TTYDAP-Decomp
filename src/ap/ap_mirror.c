// AP: mirror mode (include/ap/mirror.h; ap/archive/PLAN-mod-port.md phase 3). Ported from TTYDAP
// rel/source/MirrorMode.cpp: its 17 hooks are now calls from the game's functions into here.

#include "ap/mirror.h"
#include "ap/state.h"
#include "battle/battle.h"
#include "battle/battle_disp.h"
#include "battle/battle_pad.h"
#include "battle/battle_stage_object.h"
#include "driver/animdrv.h"
#include "driver/icondrv.h"
#include "driver/imgdrv.h"
#include "driver/mapdrv.h"
#include "manager/evtmgr.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario.h"
#include "mario/mariost.h"
#include "party.h"
#include "seq/seq_mapchange.h"
#include "system.h"
#include <dolphin/os/OSModule.h>
#include <string.h>

// the title demo's REL (dmo), never mirrored: JP and PAL have dig.rel before it
#define AP_REL_DMO VERSION_PICK(5, 4)
#if VERSION == VERSION_EU
#undef AP_REL_DMO
#define AP_REL_DMO 5
#endif

#define AP_EVT_NO_CHANGE ((EvtWord)-250000000) // btlevtcmd_BtlStageObjSetRotate: leave the axis
#define AP_NOT_FLIPPED 0x100                   // FlipStickX: nothing to restore

static BOOL cullNoSwapOnce;  // the next cull mode set is a counter-reflected effect's: keep it
static s32 cullNoSwapScope;  // the same for a whole animdrv draw
static u8 curDispCam = 0xFF; // camera dispDraw is drawing; 0xFF outside (e.g. display lists at map load)
static BOOL moonCapture;
static BOOL moonDraw;

static BOOL settingOn(void) {
    return ap_state() != NULL && ap_state()->apSettings != NULL && ap_state()->apSettings->mirrorMode;
}

BOOL ap_mirror_Active(void) {
    const OSModuleInfo* rel;

    if (!settingOn()) {
        return FALSE;
    }
    rel = (const OSModuleInfo*)gp->relocationBase;
    return rel == NULL || rel->id != AP_REL_DMO;
}

static BOOL mirroredCamera(u32 id) {
    // the 3D camera, both 3D effect cameras and the background (bgdrv draws through camera 3's view);
    // the image and shadow cameras stay unmirrored
    return id == CAMERA_3D || id == CAMERA_3D_EFFECTA || id == CAMERA_3D_EFFECTB || id == CAMERA_BACKGROUND;
}

static void negateRow0(f32* row) {
    row[0] = -row[0];
    row[1] = -row[1];
    row[2] = -row[2];
    row[3] = -row[3];
}

static s8 reflectStick(s8 x) {
    return x == -128 ? 127 : (s8)-x;
}

void ap_mirror_SyncCulling(u32 relId) {
    mapSetMirroredCulling(settingOn() && relId != AP_REL_DMO);
}

void ap_mirror_CamMainEnd(void) {
    BOOL on = ap_mirror_Active();
    u32 id;

    mapSetMirroredCulling(on);
    if (!on) {
        return;
    }
    for (id = 0; id < CAMERA_MAX; id++) {
        f32(*view)[4];
        f32 det;

        if (!mirroredCamera(id)) {
            continue;
        }
        view = camGetPtr((CameraId)id)->view;
        det = view[0][0] * (view[1][1] * view[2][2] - view[1][2] * view[2][1]) -
              view[0][1] * (view[1][0] * view[2][2] - view[1][2] * view[2][0]) +
              view[0][2] * (view[1][0] * view[2][1] - view[1][1] * view[2][0]);
        if (det <= 0.0f) {
            continue; // already reflected
        }
        negateRow0(view[0]);
        // the bgdrv backdrop is in [0, 608] screen coordinates: its mirror axis is x = 304
        if (id == CAMERA_BACKGROUND) {
            view[0][3] += 608.0f;
        }
    }
}

void ap_mirror_DispDrawBegin(CameraId camId) {
    curDispCam = (u8)camId;
    cullNoSwapOnce = FALSE; // never leak the latch across cameras
}

void ap_mirror_DispDrawEnd(void) {
    curDispCam = 0xFF;
    cullNoSwapOnce = FALSE;
}

GXCullMode ap_mirror_CullMode(GXCullMode mode) {
    if (!ap_mirror_Active() || !(mirroredCamera(curDispCam) || moonDraw)) {
        return mode;
    }
    if (cullNoSwapOnce || cullNoSwapScope > 0) {
        cullNoSwapOnce = FALSE;
        return mode;
    }
    if (mode == GX_CULL_FRONT) {
        return GX_CULL_BACK;
    }
    if (mode == GX_CULL_BACK) {
        return GX_CULL_FRONT;
    }
    return mode;
}

s32 ap_mirror_KururingBegin(CameraId camId) {
    s32 saved = curDispCam;

    if (!ap_mirror_Active()) {
        return -1;
    }
    negateRow0(camGetPtr(camId)->view[0]);
    curDispCam = CAMERA_3D;
    return saved;
}

void ap_mirror_KururingEnd(CameraId camId, s32 begin) {
    if (begin < 0) {
        return;
    }
    curDispCam = (u8)begin;
    // the capture's own view for the rest of kururing_capture (which restores the camera anyway)
    negateRow0(camGetPtr(camId)->view[0]);
}

void ap_mirror_MarioStick(f32* dir) {
    MarioWork* mario;
    f32 mirrored;

    if (!ap_mirror_Active()) {
        return;
    }
    mario = marioGetPtr();
    // forced movement returns a world angle with no stick or camera part
    if (mario->flags & MARIO_FLAG_FORCED_MOVEMENT) {
        return;
    }
    mirrored = 2.0f * mario->targetYaw - *dir;
    while (mirrored < 0.0f) {
        mirrored += 360.0f;
    }
    while (mirrored >= 360.0f) {
        mirrored -= 360.0f;
    }
    *dir = mirrored;
}

s32 ap_mirror_FlipStickX(s8* stickX) {
    s8 saved;

    if (stickX == NULL || !ap_mirror_Active()) {
        return AP_NOT_FLIPPED;
    }
    saved = *stickX;
    *stickX = reflectStick(saved);
    return saved;
}

void ap_mirror_RestoreStickX(s8* stickX, s32 flip) {
    if (flip != AP_NOT_FLIPPED) {
        *stickX = (s8)flip;
    }
}

s8* ap_mirror_MarioStickX(void) {
    MarioWork* mario = marioGetPtr();

    return mario != NULL ? &mario->wStickDir1 : NULL;
}

s32 ap_mirror_KeyGetStickX(s32 padId) {
    s8 x = keyGetStickX((u32)padId);

    return ap_mirror_Active() ? reflectStick(x) : x;
}

// battle directions are bits 18/19 (left/right)
static u32 swapBattleLeftRight(u32 mask) {
    return (mask & ~0xC0000) | ((mask & 0x40000) << 1) | ((mask & 0x80000) >> 1);
}

s32 ap_mirror_BattleTargetRepeat(s32 mask) {
    if (!ap_mirror_Active()) {
        return BattlePadCheckRepeat(mask);
    }
    return (s32)swapBattleLeftRight((u32)BattlePadCheckRepeat((s32)swapBattleLeftRight((u32)mask)));
}

u32 ap_mirror_PowerLiftDirTrigger(u32 chan) {
    u32 dirs = keyGetDirTrg(chan);

    // system directions are bits 14/15
    if (!ap_mirror_Active()) {
        return dirs;
    }
    return (dirs & ~0xC000) | ((dirs & 0x4000) << 1) | ((dirs & 0x8000) >> 1);
}

void ap_mirror_YoshiUpdateKey(void* party) {
    // yoshi_use refreshes its buffered input itself: reflect the fresh data at that call
    partyUpdateKeyData((PartyEntry*)party);
    if (party != NULL && ap_mirror_Active()) {
        PartyEntry* p = (PartyEntry*)party;
        p->stickX = reflectStick(p->stickX);
    }
}

static void reflectColumn0(const f32 in[3][4], f32 out[3][4]) {
    s32 r;

    for (r = 0; r < 3; r++) {
        out[r][0] = -in[r][0];
        out[r][1] = in[r][1];
        out[r][2] = in[r][2];
        out[r][3] = in[r][3];
    }
}

void ap_mirror_EffLoadPosMtx(const f32 mtx[3][4], u32 id) {
    Mtx m;

    if (!ap_mirror_Active()) {
        GXLoadPosMtxImm(mtx, id);
        return;
    }
    reflectColumn0(mtx, m);
    GXLoadPosMtxImm(m, id);
    cullNoSwapOnce = TRUE;
}

void ap_mirror_EffAnimPoseDrawMtx(s32 poseId, Mtx matrix, s32 xluMode, f32 rotY, f32 scale) {
    Mtx m;

    if (!ap_mirror_Active()) {
        animPoseDrawMtx(poseId, matrix, xluMode, rotY, scale);
        return;
    }
    reflectColumn0(matrix, m);
    cullNoSwapScope++;
    animPoseDrawMtx(poseId, m, xluMode, rotY, scale);
    cullNoSwapScope--;
}

void ap_mirror_EffConcatReflect(const Mtx a, const Mtx b, Mtx ab) {
    PSMTXConcat(a, b, ab);
    if (!ap_mirror_Active()) {
        return;
    }
    ab[0][0] = -ab[0][0];
    ab[1][0] = -ab[1][0];
    ab[2][0] = -ab[2][0];
    cullNoSwapOnce = TRUE;
}

void ap_mirror_NumberDigitTrans(Mtx m, f32 xT, f32 yT, f32 zT) {
    // effNumberGX lays the digits out before the effect's world matrix: reflect the spacing too
    PSMTXTrans(m, ap_mirror_Active() ? -xT : xT, yT, zT);
}

void ap_mirror_IconNumberDispGx3D(Mtx mtx, s32 number, BOOL small, GXColor color) {
    Mtx m;

    if (!ap_mirror_Active()) {
        iconNumberDispGx3D(mtx, number, small, color);
        return;
    }
    // the number's own x reversed (digit faces and order), its world position kept
    reflectColumn0(mtx, m);
    cullNoSwapScope++; // one draw per digit
    iconNumberDispGx3D(m, number, small, color);
    cullNoSwapScope--;
}

f32 ap_mirror_OffsetX(f32 dx) {
    return ap_mirror_Active() ? -dx : dx;
}

/** A copy of mtx reflected about the battle centre (row 0 negated), for the level-up board draws. */
static BOOL reflectedRow0(const Mtx mtx, Mtx out) {
    if (!ap_mirror_Active()) {
        return FALSE;
    }
    PSMTXCopy(mtx, out);
    negateRow0(out[0]);
    cullNoSwapOnce = TRUE;
    return TRUE;
}

void ap_mirror_LvupTexPlane2(Mtx mtx, u32 id, GXColor color, s32 unused) {
    Mtx m;

    btlDispTexPlane2(reflectedRow0(mtx, m) ? m : mtx, id, color, unused);
}

void ap_mirror_LvupTexPlane(f32 tX, f32 tY, f32 tZ, f32 sX, f32 sY, u32 id, GXColor color, s32 unused) {
    // built as Trans * Scale inside: x -> -x, and the face mirrored by sX -> -sX
    if (ap_mirror_Active()) {
        tX = -tX;
        sX = -sX;
        cullNoSwapOnce = TRUE;
    }
    btlDispTexPlane(tX, tY, tZ, sX, sY, id, color, unused);
}

void ap_mirror_LvupIconNumber(Mtx mtx, s32 number, BOOL small, GXColor color) {
    Mtx m;

    iconNumberDispGx3D(reflectedRow0(mtx, m) ? m : mtx, number, small, color);
}

void ap_mirror_LvupIconCol(Mtx pos, u16 flags, s32 iconId, GXColor color) {
    Mtx m;

    iconDispGxCol(reflectedRow0(pos, m) ? m : pos, flags, iconId, color);
}

static BOOL isSpotlight(EventEntry* event) {
    const char* name = (const char*)evtGetValue(event, event->args[0]);

    return name != NULL && strcmp(name, "spotlight") == 0;
}

void ap_mirror_StageObjSetRotate(EventEntry* event) {
    BOOL setY;
    BOOL setZ;
    s32 i;

    if (!ap_mirror_Active() || _battleWorkPointer == NULL || !isSpotlight(event)) {
        return;
    }
    setY = event->args[2] != AP_EVT_NO_CHANGE;
    setZ = event->args[3] != AP_EVT_NO_CHANGE;
    if (!setY && !setZ) {
        return;
    }
    for (i = 0; i < 32; i++) {
        BattleStageObject* obj = &_battleWorkPointer->stageObjects[i];
        if (obj->id <= 0 || obj->data->name == NULL || strcmp(obj->data->name, "spotlight") != 0) {
            continue;
        }
        if (setY) {
            obj->rotation.y = -obj->rotation.y;
        }
        if (setZ) {
            obj->rotation.z = -obj->rotation.z;
        }
        break;
    }
}

void ap_mirror_StageObjGetRotate(EventEntry* event) {
    if (!ap_mirror_Active() || !isSpotlight(event)) {
        return;
    }
    evtSetFloat(event, event->args[2], -evtGetFloat(event, event->args[2]));
    evtSetFloat(event, event->args[3], -evtGetFloat(event, event->args[3]));
}

static BOOL isMoonImage(const ImageEntry* image) {
    // the image name is used by other effects too: also match the moon tear's fixed place (capture rectangles
    // aren't set before the first copy, so they can't identify its first capture)
    return ap_mirror_Active() && image != NULL && strcmp(_next_map, "gra_00") == 0 && strcmp(image->name, "img") == 0 &&
           image->offsetX == -460.0f && image->offsetY == -261.0f;
}

void ap_mirror_ImageDrawBegin(ApMirrorImageDraw* save, CameraId camId, void* image) {
    f32* view;

    save->active = isMoonImage((const ImageEntry*)image);
    if (!save->active) {
        return;
    }
    view = camGetPtr(camId)->view[0];
    memcpy(save->savedRow, view, sizeof(save->savedRow));
    negateRow0(view);
    save->savedMoonDraw = moonDraw;
    moonDraw = TRUE;
}

void ap_mirror_ImageDrawEnd(ApMirrorImageDraw* save, CameraId camId) {
    if (!save->active) {
        return;
    }
    moonDraw = save->savedMoonDraw;
    memcpy(camGetPtr(camId)->view[0], save->savedRow, sizeof(save->savedRow));
}

s32 ap_mirror_CaptureBegin(ImageEntry* entry, s32 id) {
    s32 saved = moonCapture;

    moonCapture = id == 0 && isMoonImage(entry);
    return saved;
}

void ap_mirror_CaptureEnd(s32 begin) {
    moonCapture = begin;
}

u16 ap_mirror_TexCopyLeft(u16 left, u16 wd) {
    // the image keeps native coordinates for its UVs; only the framebuffer region GX copies moves
    if (moonCapture && left + wd <= 608) {
        return (u16)(608 - left - wd);
    }
    return left;
}

void ap_mirror_MoonPaperTexMtx(Mtx mtx1, Mtx mtx2, Mtx mtx3) {
    Mtx copies[3];
    f32(*inputs[3])[4];
    s32 i;
    s32 j;

    if (!moonDraw) {
        animSetPaperTexMtx(mtx1, mtx2, mtx3);
        return;
    }
    inputs[0] = mtx1;
    inputs[1] = mtx2;
    inputs[2] = mtx3;
    for (i = 0; i < 3; i++) {
        if (inputs[i] == NULL) {
            continue;
        }
        PSMTXCopy(inputs[i], copies[i]);
        // the framebuffer is already mirrored: reverse U within the crop so the reflected paper mesh doesn't
        // reverse its captured pixels
        for (j = 0; j < 3; j++) {
            copies[i][0][j] = -copies[i][0][j];
        }
        copies[i][0][3] = 1.0f - copies[i][0][3];
        inputs[i] = copies[i];
    }
    animSetPaperTexMtx(inputs[0], inputs[1], inputs[2]);
}

void ap_mirror_TouScreenTexMtx(const f32 mtx[][4], u32 id, u32 type) {
    // tou_gamen_screen_tev maps the jumbotron's texcoord through GX_TEXMTX0 onto screen_capture's full-EFB copy,
    // already mirrored and then reflected again by the camera: reverse U about the capture centre
    f32 m[3][4];
    s32 j;

    if (!ap_mirror_Active()) {
        GXLoadTexMtxImm(mtx, id, (GXTexMtxType)type);
        return;
    }
    memcpy(m, mtx, sizeof(m));
    for (j = 0; j < 3; j++) {
        m[0][j] = -m[0][j];
    }
    m[0][3] = 1.0f - m[0][3];
    GXLoadTexMtxImm(m, id, (GXTexMtxType)type);
}

u32 ap_mirror_Pan(u32 params) {
    u32 pan;

    // volume, stereo pan, surround pan, padding: reflect the stereo pan only
    if (!ap_mirror_Active()) {
        return params;
    }
    pan = (params >> 16) & 0xFF;
    return (params & ~0x00FF0000) | ((127 - pan) << 16);
}
