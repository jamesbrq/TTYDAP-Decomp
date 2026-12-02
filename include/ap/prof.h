// AP: the frame profiler (src/ap/ap_prof.c), for slowdowns Dolphin can't show: it times the GPU on the console.
//
// Hold L and R and press Z to show or hide it; hold L and R and press X for the next texture-unit counter.
// While it is shown, a draw-sync token goes into the GX FIFO before each run of display callbacks (dispDraw) and
// the token interrupt notes the time and the selected GP counter as the GPU passes it, so each callback gets its
// real GPU time beside its CPU time. Averages over 60 frames. Off, it costs nothing but the hang counters, which
// always count (the SDK's GP hang watchdog, DEMOInit.c, resets GX and carries on after 5 frames without the GPU
// finishing a frame: lag and broken frames without a crash).

#pragma once

#include <dolphin/types.h>
#include <dolphin/gx.h>
#include "driver/dispdrv.h"

/** Once a frame (ap_main_StMain): the button combos and the overlay's dispEntry. */
void ap_prof_Update(void);

/** DEMOBeforeRender: the frame's GX work starts. */
void ap_prof_FrameBegin(void);
/** __NoHangDoneRender, before and after GXCopyDisp: the frame's draws are all sent. */
void ap_prof_FrameCopyBegin(void);
void ap_prof_FrameCopyEnd(void);
/** __NoHangDoneRender, the GPU done with the frame (or not: hung, GX reset). */
void ap_prof_FrameDone(BOOL hung);
/** __NoHangDoneRender, the frame's wait timed out: the GP's status and where it stopped, before DEMOReInit. */
void ap_prof_HangDetected(void);
/** __NoHangRetraceCallback: the FIFO stayed over its high watermark for the watchdog's frames. */
void ap_prof_WatermarkHang(void);

/** dispDraw, before each display callback and at the end of each camera. */
void ap_prof_DispCallback(DispCallback callback);
void ap_prof_DispEnd(void);

/** animPoseDisp_MakeExtTexture: a texture made from the bounding box (raw, then the rectangle copied). */
void ap_prof_ExtTexture(u16 rawLeft, u16 rawTop, u16 rawRight, u16 rawBottom, u16 w, u16 h);
