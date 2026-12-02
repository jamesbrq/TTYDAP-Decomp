// AP: the frame profiler (include/ap/prof.h).

#include "ap/prof.h"
#include "ap/util.h"
#include "driver/camdrv.h"
#include "driver/mapdrv.h"
#include "manager/fontmgr.h"
#include "mario/mariost.h"
#include "sdk/DEMOInit.h"
#include "system.h"
#include <dolphin/os.h>
#include <dolphin/os/OSModule.h>
#include <dolphin/pad.h>
#include <dolphin/vi.h>
#include <string.h>

extern char __GXErrorMessage[]; // GXInit.c (the hang watchdog's diagnosis)
extern u32 anim_ext_tex_size;   // animdrv.c

#define SEG_MAX 160                   // runs of callbacks timed in a frame (then the last run takes the rest)
#define TOKEN_BASE 0xF000             // the profiler's draw-sync tokens: TOKEN_BASE + index (sysGetToken counts
#define TOKEN_COUNT (SEG_MAX + 4)     // up from 0, two a frame: it reaches these after 8 minutes, for 3 seconds)
#define FN_MAX 64                     // distinct callbacks summed over a window
#define WINDOW 60                     // frames averaged
#define ROWS 8                        // callbacks shown

// Token indices: 0 the frame's start, 1.. the runs' starts, then the copy's start and end
#define TOK_BEGIN 0

typedef struct {
    DispCallback fn;
    u32 gpu;    // ticks over the window
    u32 cpu;
    u32 metric; // the selected counter's count
    u32 runs;
} FnSum;

static const struct {
    GXPerf1 id;
    const char* name;
    BOOL reqCounter; // counted in CP counter 2 (the request metrics) rather than 3
} metrics[] = {
    // "off" first: the hang watchdog's diagnosis (__DEMODiagnoseHang) reads CP counters 2 and 3, which the others take
    {GX_PERF1_NONE, "off", FALSE},
    {GX_PERF1_TX_MEMSTALL, "TX_MEMSTALL", FALSE}, {GX_PERF1_TC_MISS, "TC_MISS", FALSE},
    {GX_PERF1_TX_IDLE, "TX_IDLE", FALSE},         {GX_PERF1_TEXELS, "TEXELS/4", FALSE},
    {GX_PERF1_TX_REGS, "TX_REGS", FALSE},         {GX_PERF1_VC_ALL_STALLS, "VC_ALL_STALLS", FALSE},
    {GX_PERF1_VERTICES, "VERTICES", FALSE},       {GX_PERF1_CLOCKS, "CLOCKS", FALSE},
    {GX_PERF1_CP_ALL_REQ, "CP_ALL_REQ", TRUE},    {GX_PERF1_CALL_REQ, "CALL_REQ", TRUE},
};
#define METRIC_COUNT (s32)(sizeof(metrics) / sizeof(metrics[0]))

static BOOL shown;
static BOOL active;    // timing this frame (set at FrameBegin, so a frame is timed whole or not at all)
static s32 metricIdx;
static s32 metricSet = -1; // the GP's perf1 selection now

// The frame being timed
static volatile OSTick tokTick[TOKEN_COUNT];
static volatile u32 tokMetric[TOKEN_COUNT];
static volatile u32 tokSeen; // tokens the interrupt took this frame
// The PE keeps only the last token: two passed before the interrupt is taken are one interrupt, with the second's
// value. A token not seen gets the next seen one's time (its run's time goes to the run before it).
static volatile u8 tokHit[TOKEN_COUNT];
static DispCallback segFn[SEG_MAX];
static OSTick segCpu[SEG_MAX];
static OSTick segCpuStart;
static s32 segN;
static s32 tokCopyBegin, tokCopyEnd;
static OSTick frameCpuBegin, frameCopyTick;
static u32 lastRetrace;
static BOOL lastRetraceValid;
static u32 frameOverflow;
static GXDrawSyncCallback prevSyncCallback;

// The window being summed
static FnSum sums[FN_MAX];
static s32 sumN;
static s32 winFrames;
static u32 winRetraces;
static u32 winLost, winTokens;
static u32 winHitches, winHitchMax, totalHitches, totalHitchMax;
static u32 winCpu, winGpu, winGpuMax, winWait, winCopy, winMetric, winOverflow, winBadFrames;
static u32 winMem[10];

// The window shown
static struct {
    s32 frames;
    u32 retraces;
    u32 cpuUs, gpuUs, gpuMaxUs, waitUs, copyUs, metric, overflow, badFrames, lostPct;
    u32 ovlCpuUs, ovlGpuUs;
    u32 hitches, hitchMax;
    u32 mem[10];
    s32 metricIdx;
    s32 rows;
    FnSum row[ROWS];
} shownWin;

// Always counted
static u32 hangCount, watermarkCount;
static char hangMap[16];
static u8 hangStatus[5];
static char hangMessage[64];
// Where the GPU stopped: the callback run after the last token it passed (the profiler shown), per callback, named
// at the hang (an area REL's callback against the REL then loaded, not the one loaded when the overlay draws)
#define HANG_FNS 4
static struct {
    char name[20];
    u32 count;
} hangAt[HANG_FNS];
static s32 hangAtN;
static s32 hangLast = -1;
static u32 extCount, extBytes;
static u16 extMaxW, extMaxH, extRaw[4], extRawW, extRawH;

static u32 ticksToUs(u32 ticks) {
    return (u32)OSTicksToMicroseconds((u64)ticks);
}

static u32 readCpCounter(s32 reg) {
    volatile u16* cp = (volatile u16*)0xCC000000;
    u32 hi, lo, hi2;

    do {
        hi = cp[reg + 1];
        lo = cp[reg];
        hi2 = cp[reg + 1];
    } while (hi != hi2);
    return (hi << 16) | lo;
}

static void syncCallback(u16 token) {
    u32 index = (u32)token - TOKEN_BASE;

    if (index < TOKEN_COUNT) {
        tokTick[index] = OSGetTick();
        tokMetric[index] = readCpCounter(metrics[metricSet < 0 ? 0 : metricSet].reqCounter ? 36 : 38);
        tokHit[index] = 1;
        tokSeen++;
    }
    if (prevSyncCallback != NULL) {
        prevSyncCallback(token);
    }
}

static void token(s32 index) {
    GXSetDrawSync((u16)(TOKEN_BASE + index));
}

void ap_prof_FrameBegin(void) {
    active = shown && !__mapdrv_make_dl;
    if (!active) {
        if (metricSet >= 0) {
            GXSetGPMetric(GX_PERF0_NONE, GX_PERF1_NONE); // perf0 is the hang watchdog's (DEMOSetGPHangMetric)
            DEMOSetGPHangMetric(GX_TRUE);                // and its counter setup again
            metricSet = -1;
            GXSetDrawSyncCallback(prevSyncCallback);
            prevSyncCallback = NULL;
        }
        return;
    }
    if (metricSet < 0) {
        prevSyncCallback = GXSetDrawSyncCallback(syncCallback);
    }
    if (metricSet != metricIdx) {
        if (metrics[metricIdx].id == GX_PERF1_NONE) {
            GXSetGPMetric(GX_PERF0_NONE, GX_PERF1_NONE);
            DEMOSetGPHangMetric(GX_TRUE); // the watchdog's counters for its diagnosis
        } else {
            GXSetGPMetric(GX_PERF0_NONE, metrics[metricIdx].id);
        }
        metricSet = metricIdx;
    }
    GXClearMemMetric();
    segN = 0;
    tokSeen = 0;
    memset((void*)tokHit, 0, sizeof(tokHit));
    tokCopyBegin = tokCopyEnd = -1;
    {
        u32 r = VIGetRetraceCount();

        if (lastRetraceValid) {
            u32 d = r - lastRetrace;

            winRetraces += d; // the retraces from the previous timed frame's start to this one's
            if (d > 1) { // a hitch: the frame took more than one refresh
                winHitches++;
                totalHitches++;
                if (d > winHitchMax) {
                    winHitchMax = d;
                }
                if (d > totalHitchMax) {
                    totalHitchMax = d;
                }
            }
        }
        lastRetrace = r;
        lastRetraceValid = TRUE;
    }
    frameOverflow = GXGetOverflowCount();
    frameCpuBegin = OSGetTick();
    token(TOK_BEGIN);
}

static void closeSeg(OSTick now) {
    if (segN > 0) {
        segCpu[segN - 1] += now - segCpuStart;
    }
}

static void openSeg(DispCallback fn) {
    OSTick now = OSGetTick();

    if (segN > 0 && segFn[segN - 1] == fn) {
        return; // the same callback again: one run
    }
    if (segN >= SEG_MAX) {
        return; // the last run takes the rest
    }
    closeSeg(now);
    segFn[segN] = fn;
    segCpu[segN] = 0;
    segN++;
    token(segN);
    segCpuStart = OSGetTick();
}

void ap_prof_DispCallback(DispCallback callback) {
    if (active && !__mapdrv_make_dl) {
        openSeg(callback);
    }
}

void ap_prof_DispEnd(void) {
    if (active && !__mapdrv_make_dl) {
        openSeg(NULL); // what the frame draws between the cameras' callbacks
    }
}

void ap_prof_FrameCopyBegin(void) {
    if (!active) {
        return;
    }
    closeSeg(OSGetTick());
    frameCopyTick = OSGetTick();
    tokCopyBegin = segN + 1;
    token(tokCopyBegin);
}

void ap_prof_FrameCopyEnd(void) {
    if (!active) {
        return;
    }
    tokCopyEnd = segN + 2;
    token(tokCopyEnd);
}

static FnSum* findSum(DispCallback fn) {
    s32 i;

    for (i = 0; i < sumN; i++) {
        if (sums[i].fn == fn) {
            return &sums[i];
        }
    }
    if (sumN >= FN_MAX) {
        return NULL;
    }
    memset(&sums[sumN], 0, sizeof(FnSum));
    sums[sumN].fn = fn;
    return &sums[sumN++];
}

static void draw(CameraId cameraId, void* param);

static void publish(void) {
    s32 i, j, n;
    FnSum t;

    shownWin.ovlCpuUs = shownWin.ovlGpuUs = 0;
    for (i = 0; i < sumN; i++) {
        if (sums[i].fn == draw) { // the overlay's own time, apart
            shownWin.ovlCpuUs = ticksToUs(sums[i].cpu / winFrames);
            shownWin.ovlGpuUs = ticksToUs(sums[i].gpu / winFrames);
            winCpu -= sums[i].cpu;
            winGpu -= sums[i].gpu;
            sums[i] = sums[--sumN];
            break;
        }
    }
    shownWin.hitches = winHitches;
    shownWin.hitchMax = winHitchMax;
    winHitches = winHitchMax = 0;
    shownWin.frames = winFrames;
    shownWin.retraces = winRetraces;
    shownWin.cpuUs = ticksToUs(winCpu / winFrames);
    shownWin.gpuUs = ticksToUs(winGpu / winFrames);
    shownWin.gpuMaxUs = ticksToUs(winGpuMax);
    shownWin.waitUs = ticksToUs(winWait / winFrames);
    shownWin.copyUs = ticksToUs(winCopy / winFrames);
    shownWin.metric = winMetric / winFrames;
    shownWin.overflow = winOverflow;
    shownWin.badFrames = winBadFrames;
    shownWin.lostPct = winLost * 100 / (winTokens != 0 ? winTokens : 1);
    for (i = 0; i < 10; i++) {
        shownWin.mem[i] = winMem[i] / winFrames;
    }
    shownWin.metricIdx = metricSet;
    // The callbacks by GPU time, largest first
    for (i = 1; i < sumN; i++) {
        t = sums[i];
        for (j = i; j > 0 && sums[j - 1].gpu < t.gpu; j--) {
            sums[j] = sums[j - 1];
        }
        sums[j] = t;
    }
    n = sumN < ROWS ? sumN : ROWS;
    for (i = 0; i < n; i++) {
        shownWin.row[i] = sums[i];
        shownWin.row[i].gpu = ticksToUs(sums[i].gpu / winFrames);
        shownWin.row[i].cpu = ticksToUs(sums[i].cpu / winFrames);
        shownWin.row[i].metric = sums[i].metric / winFrames;
        shownWin.row[i].runs = sums[i].runs / winFrames;
    }
    shownWin.rows = n;

    sumN = 0;
    winFrames = 0;
    winLost = winTokens = 0;
    winRetraces = winCpu = winGpu = winGpuMax = winWait = winCopy = winMetric = winOverflow = winBadFrames = 0;
    memset(winMem, 0, sizeof(winMem));
}

void ap_prof_FrameDone(BOOL hung) {
    OSTick now = OSGetTick();
    u32 mem[10];
    u32 gpu;
    s32 i;
    FnSum* s;

    if (hung) {
        hangCount++;
        strncpy(hangMap, ap_GetCurrentMap() != NULL ? ap_GetCurrentMap() : "?", sizeof(hangMap) - 1);
        strncpy(hangMessage, __GXErrorMessage, sizeof(hangMessage) - 1);
        for (i = 0; hangMessage[i] != '\0'; i++) {
            if (hangMessage[i] == '\n') {
                hangMessage[i] = '\0';
                break;
            }
        }
        if (metricSet >= 0) { // DEMOReInit ran GXInit again: the callback and the counter set again next frame
            GXSetDrawSyncCallback(prevSyncCallback);
            prevSyncCallback = NULL;
            metricSet = -1;
        }
        lastRetraceValid = FALSE;
    }
    if (!active) {
        return;
    }
    active = FALSE;
    if (hung || tokCopyEnd < 0) {
        winBadFrames++;
        return;
    }
    {
        OSTick next = now;
        u32 nextMetric = readCpCounter(metrics[metricSet < 0 ? 0 : metricSet].reqCounter ? 36 : 38);

        for (i = tokCopyEnd; i >= 0; i--) {
            if (tokHit[i]) {
                next = tokTick[i];
                nextMetric = tokMetric[i];
            } else {
                tokTick[i] = next;
                tokMetric[i] = nextMetric;
                winLost++;
            }
        }
    }
    GXReadMemMetric(&mem[0], &mem[1], &mem[2], &mem[3], &mem[4], &mem[5], &mem[6], &mem[7], &mem[8], &mem[9]);
    for (i = 0; i < 10; i++) {
        winMem[i] += mem[i];
    }
    gpu = tokTick[tokCopyEnd] - tokTick[TOK_BEGIN];
    winGpu += gpu;
    if (gpu > winGpuMax) {
        winGpuMax = gpu;
    }
    winCpu += frameCopyTick - frameCpuBegin;
    winWait += now - frameCopyTick;
    winCopy += tokTick[tokCopyEnd] - tokTick[tokCopyBegin];
    winMetric += tokMetric[tokCopyEnd] - tokMetric[TOK_BEGIN];
    winOverflow += GXGetOverflowCount() - frameOverflow;
    for (i = 0; i < segN; i++) {
        s = findSum(segFn[i]);
        if (s != NULL) {
            s->gpu += tokTick[i + 2] - tokTick[i + 1]; // run i starts at token i + 1; the next run (or the copy) ends it
            s->cpu += segCpu[i];
            s->metric += tokMetric[i + 2] - tokMetric[i + 1];
            s->runs++;
        }
    }
    winTokens += tokCopyEnd + 1;
    winFrames++;
    if (winFrames >= WINDOW) {
        publish();
    }
}

static void fnName(char* out, s32 max, DispCallback fn);

void ap_prof_HangDetected(void) {
    GXBool b[5];
    char name[20];
    s32 last = -1;
    s32 i;

    GXGetGPStatus(&b[0], &b[1], &b[2], &b[3], &b[4]); // before DEMOReInit resets the GP
    for (i = 0; i < 5; i++) {
        hangStatus[i] = b[i];
    }
    if (!active) {
        return;
    }
    for (i = TOKEN_COUNT - 1; i >= 0; i--) {
        if (tokHit[i]) {
            last = i;
            break;
        }
    }
    // Token k (1..segN) starts run k - 1; the GPU hung after the last one it passed, in that run or a later one not
    // yet marked (the next token wasn't reached)
    if (last <= 0) {
        ap_util_snprintf(name, sizeof(name), "(start)");
    } else if (last > segN) {
        ap_util_snprintf(name, sizeof(name), "(copy)");
    } else {
        fnName(name, sizeof(name), segFn[last - 1]);
    }
    for (i = 0; i < hangAtN; i++) {
        if (strcmp(hangAt[i].name, name) == 0) {
            break;
        }
    }
    if (i == hangAtN) {
        if (hangAtN == HANG_FNS) {
            i = HANG_FNS - 1; // the table is full: the last slot takes it
        } else {
            hangAtN++;
        }
        strcpy(hangAt[i].name, name);
        hangAt[i].count = 0;
    }
    hangAt[i].count++;
    hangLast = i;
}

void ap_prof_WatermarkHang(void) {
    watermarkCount++;
}

void ap_prof_ExtTexture(u16 rawLeft, u16 rawTop, u16 rawRight, u16 rawBottom, u16 w, u16 h) {
    if (anim_ext_tex_size == 0) { // a new set (puniMakeTexture and extdrv start from 0)
        extCount = extBytes = 0;
        extMaxW = extMaxH = 0;
        extRawW = extRawH = 0;
    }
    extCount++;
    extBytes += GXGetTexBufferSize(w, h, GX_TF_RGB5A3, GX_FALSE, 0);
    if (w > extMaxW) {
        extMaxW = w;
    }
    if (h > extMaxH) {
        extMaxH = h;
    }
    if ((u32)w * h > (u32)extRawW * extRawH) {
        extRawW = w;
        extRawH = h;
        extRaw[0] = rawLeft;
        extRaw[1] = rawTop;
        extRaw[2] = rawRight;
        extRaw[3] = rawBottom;
    }
}

/** fn as "R<section>+<offset>" inside the area REL (its map file gives the name), else its DOL address. */
static void fnName(char* out, s32 max, DispCallback fn) {
    const OSModuleInfo* rel = (const OSModuleInfo*)gp->relocationBase;
    const OSSectionInfo* si;
    u32 a = (u32)fn;
    u32 i, start;

    if (fn == NULL) {
        ap_util_snprintf(out, max, "(other)");
        return;
    }
    if (rel != NULL) {
        si = (const OSSectionInfo*)rel->sectionInfoOffset;
        for (i = 0; i < rel->numSections; i++) {
            start = si[i].offset & ~1;
            if (start != 0 && a >= start && a < start + si[i].size) {
                ap_util_snprintf(out, max, "R%d.%d+%X", rel->id, i, a - start);
                return;
            }
        }
    }
    ap_util_snprintf(out, max, "%08X", a);
}

static void line(f32* y, const char* text, u32 color) {
    GXColor c;

    c.r = (u8)(color >> 24);
    c.g = (u8)(color >> 16);
    c.b = (u8)(color >> 8);
    c.a = (u8)color;
    FontDrawColor(c);
    FontDrawString(-265.0f, *y, text); // inside the TV-safe area
    *y -= 14.0f;
}

/** The overlay: plain text without the outline (the font's edge pass doubles the glyphs) in few, short lines, and
 *  its own time shown apart (it is left out of the table and the frame's numbers). */
static void draw(CameraId cameraId, void* param) {
    char buf[96];
    char name[20];
    f32 y = 190.0f;
    s32 i;
    u32 fps10;
    const char* map = ap_GetCurrentMap();
    (void)cameraId;
    (void)param;

    FontDrawStart();
    FontDrawEdgeOff();
    FontDrawScale(0.45f);
    fps10 = shownWin.retraces != 0 ? (u32)shownWin.frames * 600 / shownWin.retraces : 0;
    ap_util_snprintf(buf, sizeof(buf), "%s %d.%dfps CPU %d GPU %d max %d wait %d ovl %d/%d", map != NULL ? map : "?",
                     fps10 / 10, fps10 % 10, shownWin.cpuUs, shownWin.gpuUs, shownWin.gpuMaxUs, shownWin.waitUs,
                     shownWin.ovlCpuUs, shownWin.ovlGpuUs);
    line(&y, buf, 0xFFFF80FF);
    ap_util_snprintf(buf, sizeof(buf), "hitch %d max %d (all %d max %d) hang %d wm %d %s %d%d%d%d%d %s",
                     shownWin.hitches, shownWin.hitchMax, totalHitches, totalHitchMax, hangCount, watermarkCount,
                     hangMap, hangStatus[0], hangStatus[1], hangStatus[2], hangStatus[3], hangStatus[4], hangMessage);
    line(&y, buf, hangCount != 0 || watermarkCount != 0 || shownWin.hitches != 0 ? 0xFF6060FF : 0xFFFFFFFF);
    if (hangAtN != 0) {
        s32 len = 0;

        len += ap_util_snprintf(buf, sizeof(buf), "hung in:");
        for (i = 0; i < hangAtN && len < (s32)sizeof(buf) - 24; i++) {
            len += ap_util_snprintf(buf + len, sizeof(buf) - len, " %s%s x%d", i == hangLast ? "*" : "",
                                    hangAt[i].name, hangAt[i].count);
        }
        line(&y, buf, 0xFF6060FF);
    }
    ap_util_snprintf(buf, sizeof(buf), "ext %d %dK max %dx%d big %dx%d %d,%d-%d,%d fifo %d copy %d lost %d%%", extCount,
                     extBytes / 1024, extMaxW, extMaxH, extRawW, extRawH, extRaw[0], extRaw[1], extRaw[2], extRaw[3],
                     shownWin.overflow, shownWin.copyUs, shownWin.lostPct);
    line(&y, buf, 0xFFFFFFFF);
    ap_util_snprintf(buf, sizeof(buf), "mem cp%d tc%d cr%d cw%d vi%d pe%d", shownWin.mem[0], shownWin.mem[1],
                     shownWin.mem[2], shownWin.mem[3], shownWin.mem[6], shownWin.mem[7]);
    line(&y, buf, 0xFFFFFFFF);
    ap_util_snprintf(buf, sizeof(buf), "%s %d: fn gpu cpu runs n",
                     shownWin.metricIdx >= 0 ? metrics[shownWin.metricIdx].name : "-", shownWin.metric);
    line(&y, buf, 0x80FFFFFF);
    for (i = 0; i < shownWin.rows; i++) {
        fnName(name, sizeof(name), shownWin.row[i].fn);
        ap_util_snprintf(buf, sizeof(buf), "%s %d %d %d %d", name, shownWin.row[i].gpu, shownWin.row[i].cpu,
                         shownWin.row[i].runs, shownWin.row[i].metric);
        line(&y, buf, 0xFFFFFFFF);
    }
}

void ap_prof_Update(void) {
    u32 held = keyGetButton(0);
    u32 trg = keyGetButtonTrg(0);

    if ((held & (PAD_TRIGGER_L | PAD_TRIGGER_R)) == (PAD_TRIGGER_L | PAD_TRIGGER_R)) {
        if (trg & PAD_TRIGGER_Z) {
            shown = !shown;
            lastRetraceValid = FALSE;
            winRetraces = 0;
            sumN = 0;
            winFrames = 0;
            shownWin.frames = 0;
            shownWin.rows = 0;
        }
        // The next GP counter. While one is selected the hang watchdog's diagnosis is unreliable (it reads the same
        // CP counters); "off", the first, keeps it valid
        if (shown && (trg & PAD_BUTTON_X)) {
            metricIdx = (metricIdx + 1) % METRIC_COUNT;
            sumN = 0;
            winFrames = 0;
            winRetraces = 0;
            lastRetraceValid = FALSE;
        }
    }
    if (shown) {
        dispEntry(CAMERA_DEBUG_3D, 300.0f, DISP_MODE_ALPHA_TEST, draw, NULL);
    }
}
