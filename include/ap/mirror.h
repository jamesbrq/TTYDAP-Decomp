// AP: mirror mode (src/ap/ap_mirror.c, ported from TTYDAP rel/source/MirrorMode.cpp; ap/archive/PLAN-mod-port.md phase 3).
//
// With the seed's mirrorMode setting on (never on the title demo's dmo REL), the world is drawn reflected in x:
// camMain negates the x row of the 3D, effect and background cameras' view matrices, cull modes swap while those
// cameras draw, and inputs that read screen-relative stick x or left/right are reflected so controls match the
// picture. Effects drawn with a hand-built world matrix (stars, numbers, level-up boards) are counter-reflected so
// their faces and text read normally. The game's code calls in here at each of those points.

#pragma once

#include <dolphin/types.h>
#include <dolphin/mtx.h>
#include <dolphin/gx.h>
#include "driver/camdrv.h"

struct EventEntry;
struct ImageEntry;

/** Mirror mode is on and the loaded map REL isn't dmo. */
BOOL ap_mirror_Active(void);

/** The map display-list cull table for the REL being linked (relId): swapped while mirror mode is on, so the
 *  map's recorded display lists cull the mirrored faces. Called by the mod's OSLink hook (OWR.cpp). */
void ap_mirror_SyncCulling(u32 relId);

// --- camera, display, culling ---
void ap_mirror_CamMainEnd(void);                          // camMain: after the view matrices are built
void ap_mirror_DispDrawBegin(CameraId camId);             // dispDraw: around a camera's callbacks
void ap_mirror_DispDrawEnd(void);
GXCullMode ap_mirror_CullMode(GXCullMode mode);           // GXSetCullMode: the mode to set
s32 ap_mirror_KururingBegin(CameraId camId);              // test_kururing_mapdisp: draw the capture mirrored
void ap_mirror_KururingEnd(CameraId camId, s32 begin);    //   (begin: what Begin returned)

// --- inputs ---
/** marioGetStick: reflects the world angle it returned (not forced movement's). */
void ap_mirror_MarioStick(f32* dir);
/** Reflects *stickX for the length of a call that reads it directly; returns what to pass to RestoreStickX.
 *  stickX may be NULL. */
s32 ap_mirror_FlipStickX(s8* stickX);
void ap_mirror_RestoreStickX(s8* stickX, s32 flip);
/** Mario's buffered main stick x (MarioWork wStickDir1), NULL without Mario. */
s8* ap_mirror_MarioStickX(void);
/** keyGetStickX, reflected (area code: gra_05's rock push). */
s32 ap_mirror_KeyGetStickX(s32 padId);
/** BattlePadCheckRepeat with left/right swapped (battle target cursor). */
s32 ap_mirror_BattleTargetRepeat(s32 mask);
/** keyGetDirTrg with left/right swapped (Power Lift's arrows). */
u32 ap_mirror_PowerLiftDirTrigger(u32 chan);
/** yoshi_use's partyUpdateKeyData, then its stick x reflected. */
void ap_mirror_YoshiUpdateKey(void* party);

// --- effects drawn with their own world matrix (counter-reflected) ---
void ap_mirror_EffLoadPosMtx(const f32 mtx[3][4], u32 id);
void ap_mirror_EffAnimPoseDrawMtx(s32 poseId, Mtx matrix, s32 xluMode, f32 rotY, f32 scale);
void ap_mirror_EffConcatReflect(const Mtx a, const Mtx b, Mtx ab);
void ap_mirror_NumberDigitTrans(Mtx m, f32 xT, f32 yT, f32 zT);
/** iconNumberDispGx3D for a number placed in world space (Sweet Treat's totals): its digits counter-reflected. */
void ap_mirror_IconNumberDispGx3D(Mtx mtx, s32 number, BOOL small, GXColor color);
/** A world x offset that should keep its screen direction (dx, or -dx in mirror mode). */
f32 ap_mirror_OffsetX(f32 dx);
void ap_mirror_LvupTexPlane2(Mtx mtx, u32 id, GXColor color, s32 unused);
void ap_mirror_LvupTexPlane(f32 tX, f32 tY, f32 tZ, f32 sX, f32 sY, u32 id, GXColor color, s32 unused);
void ap_mirror_LvupIconNumber(Mtx mtx, s32 number, BOOL small, GXColor color);
void ap_mirror_LvupIconCol(Mtx pos, u16 flags, s32 iconId, GXColor color);
/** btlevtcmd_BtlStageObjSetRotate / GetRotate, after the game's: the level-up spotlight turns mirrored, its script
 *  keeps vanilla angles. */
void ap_mirror_StageObjSetRotate(struct EventEntry* event);
void ap_mirror_StageObjGetRotate(struct EventEntry* event);

// --- captures: gra_00's moon tear and the Glitz Pit jumbotron ---
/** imgDisp, imgDisp_ProjPlane: around the draw (Begin first, End at every exit; the image is the callback's param). */
typedef struct ApMirrorImageDraw {
    f32 savedRow[4]; // the camera's view row 0, negated while the moon tear draws
    BOOL savedMoonDraw;
    BOOL active;     // the image is the moon tear and mirror mode is on
} ApMirrorImageDraw;
void ap_mirror_ImageDrawBegin(ApMirrorImageDraw* save, CameraId camId, void* image);
void ap_mirror_ImageDrawEnd(ApMirrorImageDraw* save, CameraId camId);
s32 ap_mirror_CaptureBegin(struct ImageEntry* entry, s32 id);                       // imgCapture_Prim
void ap_mirror_CaptureEnd(s32 begin);
u16 ap_mirror_TexCopyLeft(u16 left, u16 wd);                                           // GXSetTexCopySrc
void ap_mirror_MoonPaperTexMtx(Mtx mtx1, Mtx mtx2, Mtx mtx3);
void ap_mirror_TouScreenTexMtx(const f32 mtx[][4], u32 id, u32 type);

// --- sound ---
/** calc3D's packed volume/pan word with the stereo pan reflected. */
u32 ap_mirror_Pan(u32 params);
