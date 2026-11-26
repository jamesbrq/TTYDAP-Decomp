// Program entry: initialises the game and runs the main loop (game update, draw, frame timing).

#include "main.h"

#include "mario/mariost.h"
#include "sdk/DEMOInit.h"

/**
 * Program entry: initialises the game (marioStInit),
 * then loops forever running one game update (marioStMain) and one draw (marioStDisp) per frame,
 * recording in OS ticks the time from the frame start to the end of the update (gp->deltaGame) and to the end of
 * the render (gp->deltaRender).
 */
#ifdef AP_MOD
// AP PROF: the frame profiler (temporary). ap_prof: this frame's ticks; ap_prof_last: the last frame's.
//   [0..39]   marioStMain subsystems (mariost.c order), [40] the mod's part of marioStMain (hook total - vanilla),
//   [41] marioStMain total, [42] marioStDisp total, [43] DEMOBeforeRender,
//   [48..55]  model draw: [48] _animPoseDrawMtx ticks, [49] calls, [50] materialProc ticks, [51] calls,
//             [52] renderProc ticks, [53] calls, [54] animPoseMainSub in draws ticks, [55] calls,
//   [56] DCFlushRange in draws ticks, [57] dispProc node work (= 48 - 50 - 52 - 54 - 56, set at the snapshot),
//   [64..127] display callbacks: 32 (callback address, ticks) pairs
u32 ap_prof[128];
u32 ap_prof_last[128];
u32 ap_prof_frames;

static void ap_prof_snapshot(void) {
    int i;
    ap_prof[57] = ap_prof[48] - ap_prof[50] - ap_prof[52] - ap_prof[54] - ap_prof[56];
    for (i = 0; i < 128; i++) {
        ap_prof_last[i] = ap_prof[i];
        ap_prof[i] = 0;
    }
    ap_prof_frames++;
}
#endif

int main(void) {
    OSTick base_tick;
#ifdef AP_MOD
    OSTick ap_t;
#endif

    marioStInit();
    marioStMain();
    while (1) {
        base_tick = OSGetTick();
        DEMOBeforeRender();
#ifdef AP_MOD
        ap_prof[43] = OSGetTick() - base_tick;
        ap_t = OSGetTick();
        marioStDisp();
        ap_prof[42] = OSGetTick() - ap_t;
        ap_t = OSGetTick();
        marioStMain();
        ap_prof[41] = OSGetTick() - ap_t;
#else
        marioStDisp();
        marioStMain();
#endif
        gp->deltaGame = OSGetTick() - base_tick;
        DEMODoneRender();
        gp->deltaRender = OSGetTick() - base_tick;
#ifdef AP_MOD
        ap_prof_snapshot();
#endif
    }

    return 0;
}
