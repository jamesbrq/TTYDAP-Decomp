// AP: the run timer and the run-integrity checks (include/ap/rta.h; ap/archive/PLAN-mod-port.md phase 8c). Ported from TTYDAP
// rel/source/OWR.cpp (readRtcSeconds, inEndingArea, updateSaveFileActive, maintainRunIntegrity, monitorWallClock,
// finalizeWallClock, updateRtaTimer, MarioEntryHook, updatePaperModePersistence, rtaTimerDisp, fnv1a32,
// creditsResultsDisp, DVDMgrOpenHook).

#include "ap/rta.h"
#include "ap/lowmem.h"
#include "ap/state.h"
#include "ap/util.h"
#include "driver/dispdrv.h"
#include "driver/seqdrv.h"
#include "driver/swdrv.h"
#include "mario/mario.h"
#include "mario/mariost.h"
#include <dolphin/exi.h>
#include <dolphin/gx.h>
#include <dolphin/os/OSModule.h>

// The save-persisted values (include/ap/rta.h)
#define RTA_FRAMES (*(u32*)&gp->gSW[1796])
#define RUN_DIRTY (gp->gSW[1696])
#define SEED_STAMP (&gp->gSW[1680])
#define WALL_AT_FINISH (*(u32*)&gp->gSW[1668])
#define WALL_START (*(u32*)&gp->gSW[1672])
#define PAPER_MODE_GSW 1800 // 0 = normal, 1 = boat, 2 = tube, 3 = paper, 4 = plane
#define PIT_FLOOR_GSW 1321

#define GRACE_POLLS 8
#define GRACE_MAX_DRIFT_SECONDS 10
#define MAX_SESSION_SPAN (48 * 3600) // seconds
#define MAX_SINGLE_RAISE (300 * 60)  // frames (5 minutes)

// The title demo's REL id is AP_REL_ID_DMO; the credits' (end) is three after it on every version
#define AP_REL_ID_END (AP_REL_ID_DMO + 3)

// Rom.py stores the seed name XOR'd with this key at AP_SEED_ADDR (mod protocol >= 2) so the seed can't be casually
// read out of RAM mid-run; the client verifies against the same encoding. Keep in sync with SEED_OBFUSCATION_KEY in
// the apworld's Data.py.
static const u8 seedObfuscationKey[16] = {0xA5, 0x1C, 0x7E, 0x33, 0xC9, 0x58, 0xE2, 0x0F,
                                          0x96, 0x41, 0xDB, 0x6A, 0x24, 0xB7, 0x5D, 0xF0};

// True only while a save file is loaded. Latched on the first real in-game frame (ap_checkIfInGame excludes the title
// demo) and released on the logo, title and file-select screens, so map changes, battles and game over keep the run
// going while nothing before a file load ever displays or ticks the timer.
static BOOL saveFileActive = FALSE;
// Set whenever the sequence changes (map loads, battle entry, game over) so the wall-clock monitor knows a frame
// stall was a loading screen rather than a savestate or pause.
static BOOL seqChangedSinceLastPoll = FALSE;
// Set when a file becomes active (a load, or save-and-quit and a reload in the same session): the monitor re-anchors
// instead of treating the time on the title screen as a wall jump.
static BOOL resetWallMonitor = FALSE;
// Armed on the file select: the next marioEntry restores the saved paper mode
static BOOL paperModeRestorePending = FALSE;
// Set when an RTC read fails between polls. The memory card shares EXI channel 0, so failures mean card traffic
// (saving): the resulting stalls aren't savestates, and the first reading after contention gets an extra check.
static BOOL exiBusySinceLastPoll = FALSE;
// Set whenever the game opens a file on the disc. Mid-map loads that never change the sequence (the W/L Emblems
// reloading Mario's model, NPC spawns, area tattles) stall the frame loop like a loading screen.
static BOOL discReadSinceLastPoll = FALSE;
static u32 gracePollsRemaining = 0;

// monitorWallClock's state (statics in the C++ function)
static u32 nextPollFrames = 0;
static u32 lastRtc = 0;
static u32 lastFrames = 0;
static u32 sessionRtc = 0;    // the session's anchor: offline time between sessions must not flow into the timer
static u32 sessionFrames = 0;
// updateRtaTimer's
static SequenceType prevSeq = SEQ_LOGO;
static SequenceType prevNextSeq = SEQ_LOGO;
static s32 prevPitFloor = 0;

/**
 * Reads the RTC seconds counter over EXI (channel 0, device 1, read command 0x20000000). FALSE without touching *out
 * when the bus is busy (memory card traffic): callers retry on a later frame. Dolphin backs this device with the
 * host clock (Custom RTC only shifts its base), so unlike the time base and RAM it doesn't rewind with savestates.
 */
static BOOL readRtcSeconds(u32* out) {
    u32 cmd;
    u32 data;
    BOOL ok;

    if (!EXILock(0, 1, NULL)) {
        return FALSE;
    }
    if (!EXISelect(0, 1, 3)) {
        EXIUnlock(0);
        return FALSE;
    }
    cmd = 0x20000000;
    data = 0;
    ok = EXIImm(0, &cmd, 4, EXI_WRITE, NULL) && EXISync(0) && EXIImm(0, &data, 4, EXI_READ, NULL) && EXISync(0);
    EXIDeselect(0);
    EXIUnlock(0);

    // All-zero / all-one responses are bus glitches (memory cards share channel 0, so contention around saves can
    // slip a corrupt read past the busy checks)
    if (data == 0 || data == 0xFFFFFFFF) {
        ok = FALSE;
    }
    if (ok) {
        *out = data;
    }
    return ok;
}

static u32 absDiff(u32 a, u32 b) {
    return a >= b ? a - b : b - a;
}

static BOOL inEndingArea(void) {
    const OSModuleInfo* rel = (const OSModuleInfo*)gp->relocationBase;

    return rel != NULL && rel->id == AP_REL_ID_END;
}

static void updateSaveFileActive(void) {
    SequenceType seq = seqGetSeq();

    if (seq == SEQ_LOGO || seq == SEQ_TITLE || seq == SEQ_LOAD) {
        saveFileActive = FALSE;
        if (seq == SEQ_LOAD) {
            paperModeRestorePending = TRUE;
        }
    } else if (ap_checkIfInGame() && !saveFileActive) {
        saveFileActive = TRUE;
        resetWallMonitor = TRUE; // (re)entered a file: re-anchor the wall monitor
    }
}

static void maintainRunIntegrity(void) {
    u8* stamp = SEED_STAMP;
    const u8* isoSeed = (const u8*)AP_SEED_ADDR;
    BOOL empty = TRUE;
    BOOL matches = TRUE;
    u32 i;

    for (i = 0; i < 16; i++) {
        if (stamp[i] != 0) {
            empty = FALSE;
        }
        if (stamp[i] != isoSeed[i]) {
            matches = FALSE;
        }
    }
    // The obfuscated seed always has non-zero bytes (ASCII XOR high key bytes), so an all-zero stamp can only mean a
    // file never bound to a seed
    if (empty) {
        for (i = 0; i < 16; i++) {
            stamp[i] = isoSeed[i];
        }
    } else if (!matches) {
        RUN_DIRTY |= AP_RUN_DIRTY_CROSS_SEED_SAVE;
    }
}

/**
 * Once a second: compares how far the RTC advanced with how many frames ran and reconciles the timer up to wall
 * time. Loading screens block the frame loop while the RTC ticks; the reconcile makes that time count, makes
 * emulator pauses cost time and gives a savestate reload its rewound time back. A wall jump outside any sequence
 * change also dirties the run.
 */
static void monitorWallClock(u32 frames) {
    u32 rtc;
    u32 confirm;
    u32* counter;
    s32 rtcDelta, frameSeconds, drift;
    BOOL driftForgiven;
    u32 wallDelta, expected;
    u32* wallStart;
    u32 patchTime;

    if (frames < nextPollFrames) {
        return;
    }
    if (!readRtcSeconds(&rtc)) {
        exiBusySinceLastPoll = TRUE; // memory card traffic on the shared channel
        return;                      // retry next frame
    }
    counter = &RTA_FRAMES;

    if (resetWallMonitor) {
        resetWallMonitor = FALSE;
        lastRtc = 0; // re-anchor below; title-screen time stays off the clock
    }

    // A reading more than an hour from the last is a clock event or a corrupted transfer (contention around saves on
    // real hardware can pass the transfer checks): a second, agreeing read is needed. The first reading after seen
    // contention gets the same, since post-save reads are the ones that come back subtly wrong.
    if (lastRtc != 0) {
        if (absDiff(rtc, lastRtc) > 3600 || exiBusySinceLastPoll) {
            if (!readRtcSeconds(&confirm) || absDiff(confirm, rtc) > 2) {
                exiBusySinceLastPoll = TRUE;
                return; // glitched read: dropped, polled again next frame
            }
        }
    }

    if (lastRtc != 0) {
        // The RTC ticks in whole seconds, so jitter alone can make a ~1 s window read +1; beyond that the wall clock
        // moved while the game didn't. During sequence changes that is the loading screen; elsewhere a savestate
        // load, an emulator pause or clock manipulation.
        rtcDelta = (s32)(rtc - lastRtc);
        frameSeconds = (s32)((frames - lastFrames) / 60);
        drift = rtcDelta - frameSeconds;
        driftForgiven = drift <= GRACE_MAX_DRIFT_SECONDS &&
                        (seqChangedSinceLastPoll || exiBusySinceLastPoll || discReadSinceLastPoll ||
                         gracePollsRemaining != 0);
        if (rtcDelta < -1 || (drift > 1 && !driftForgiven)) {
            RUN_DIRTY |= AP_RUN_DIRTY_WALL_CLOCK_JUMP;
        }

        // Reconcile against the session's anchor (not per-window deltas, so jitter can't accumulate): fewer frames
        // than wall time this session credit the difference. The span and raise limits keep a bad anchor or clock
        // event from exploding the timer: past them it re-anchors instead.
        wallDelta = rtc - sessionRtc; // backward clocks wrap huge
        if (wallDelta > MAX_SESSION_SPAN) {
            sessionRtc = rtc; // anomalous span (wrap/garbage): re-anchor, no credit
            sessionFrames = *counter;
        } else {
            expected = sessionFrames + wallDelta * 60;
            if (*counter < expected) {
                if (expected - *counter > MAX_SINGLE_RAISE) {
                    sessionRtc = rtc; // beyond any load or stall; the jump check above dirtied it if illegitimate
                    sessionFrames = *counter;
                } else {
                    *counter = expected;
                }
            }
        }
    } else {
        // The session's first poll: the anchors poison everything after them if they come from a corrupted transfer,
        // so a second agreeing read is needed
        if (!readRtcSeconds(&confirm) || absDiff(confirm, rtc) > 2) {
            return; // glitched read: try again next frame
        }
        sessionRtc = rtc;
        sessionFrames = *counter;
        wallStart = &WALL_START;
        if (*wallStart == 0) {
            *wallStart = rtc; // first bind: anchor the run's wall clock
        }
    }

    // A clock reading from before the seed was generated is impossible (Custom RTC in the past, host clock
    // rollback). The 2 days cover time zones (the emulated RTC is local time) and the SRAM bias.
    patchTime = ap_settings()->patchTimeGC;
    if (patchTime != 0 && rtc + (2 * 86400) < patchTime) {
        RUN_DIRTY |= AP_RUN_DIRTY_CLOCK_BEFORE_GEN;
    }

    lastRtc = rtc;
    lastFrames = *counter;
    nextPollFrames = *counter + 60;
    if (seqChangedSinceLastPoll) {
        gracePollsRemaining = GRACE_POLLS;
    } else if (gracePollsRemaining != 0) {
        gracePollsRemaining--;
    }
    seqChangedSinceLastPoll = FALSE;
    exiBusySinceLastPoll = FALSE;
    discReadSinceLastPoll = FALSE;
}

/** The elapsed wall time, latched when the ending is reached (the credits and their code can no longer move). */
static void finalizeWallClock(void) {
    u32* finish = &WALL_AT_FINISH;
    u32 start;
    u32 rtc;
    u32 elapsed;

    if (*finish != 0) {
        return;
    }
    start = WALL_START;
    if (start == 0 || !readRtcSeconds(&rtc)) {
        return; // retry next frame
    }
    elapsed = rtc - start;
    *finish = elapsed != 0 ? elapsed : 1;
}

static void updateRtaTimer(void) {
    SequenceType seq, nextSeq;
    s32 pitFloor;

    updateSaveFileActive();
    if (!saveFileActive) {
        return; // logo, title, file select, title demo: no file
    }
    // The seed stamp works even with the timer off; the client's dirty reasons use the same flag either way
    maintainRunIntegrity();
    if (ap_settings()->rtaTimer == 0) {
        return; // the timer is off for this seed
    }

    // Sequence changes, so the monitor can tell loading stalls (map changes, battle entry, game over) from
    // savestates and pauses. The next sequence changes before the current one and the disc stall can fall entirely
    // in between, so both are watched.
    seq = seqGetSeq();
    nextSeq = seqGetNextSeq();
    if (seq != prevSeq || nextSeq != prevNextSeq) {
        seqChangedSinceLastPoll = TRUE;
        prevSeq = seq;
        prevNextSeq = nextSeq;
    }

    // The Pit's Mover adds 2 or 5 to the floor (GSW 1321), then runs ~5 s of jon's evt_raster (a full EFB copy and a
    // 1.2 MB smartAlloc a frame) before its map change: the frame loop slows with no sequence change to forgive the
    // drift, so the jump counts as a load. Normal descents add 1.
    pitFloor = swByteGet(PIT_FLOOR_GSW);
    if (pitFloor > prevPitFloor + 1) {
        seqChangedSinceLastPoll = TRUE;
    }
    prevPitFloor = pitFloor;

    if (inEndingArea()) {
        finalizeWallClock();
        return; // goal reached: the final time stays for the credits
    }
    RTA_FRAMES++;
    monitorWallClock(RTA_FRAMES);
}

void ap_rta_BeforeMarioEntry(void) {
    MarioWork* mario;

    if (!paperModeRestorePending) {
        return;
    }
    paperModeRestorePending = FALSE;
    mario = marioGetPtr();
    if (mario->characterId == CHARACTER_MARIO) {
        switch (swByteGet(PAPER_MODE_GSW)) {
            case 1:
                mario->currMotionId = MARIO_MOTION_SHIP;
                break;
            case 2:
                mario->currMotionId = MARIO_MOTION_ROLL;
                break;
            case 3:
                mario->currMotionId = MARIO_MOTION_SLIT;
                break;
            default:
                break;
        }
    }
}

static void updatePaperModePersistence(void) {
    u16 motion;

    if (!ap_checkIfInGame()) {
        return;
    }
    // Interludes play as Peach or Bowser
    if (marioGetPtr()->characterId != CHARACTER_MARIO) {
        return;
    }
    motion = marioGetPtr()->currMotionId;
    if (motion == MARIO_MOTION_SHIP) {
        swByteSet(PAPER_MODE_GSW, 1);
    } else if (motion == MARIO_MOTION_ROLL) {
        swByteSet(PAPER_MODE_GSW, 2);
    } else if (motion == MARIO_MOTION_SLIT) {
        swByteSet(PAPER_MODE_GSW, 3);
    } else if (motion == MARIO_MOTION_PLANE) {
        swByteSet(PAPER_MODE_GSW, 4);
    } else if (motion == MARIO_MOTION_STAY || motion == MARIO_MOTION_WALK || motion == MARIO_MOTION_DASH ||
               motion == MARIO_MOTION_LAND) {
        swByteSet(PAPER_MODE_GSW, 0);
    }
}

void ap_rta_Update(void) {
    updateRtaTimer();
    updatePaperModePersistence();
}

void ap_rta_OnDiscRead(void) {
    if (ap_state_ptr == NULL) {
        return; // before boot (the mod's hook was set at boot)
    }
    discReadSinceLastPoll = TRUE;
}

/** Disables fog so the text draws in clean colours (the number prompt's pattern). */
static void fogOff(void) {
    GXColor fogColor;

    fogColor.r = 0x66;
    fogColor.g = 0x06;
    fogColor.b = 0x42;
    fogColor.a = 0x80;
    GXSetFog(GX_FOG_NONE, 0.0f, 0.0f, 0.0f, 0.0f, fogColor);
}

typedef struct DirtyLabel {
    u8 bit;
    const char* label;
} DirtyLabel;

static const DirtyLabel dirtyLabels[] = {
    {AP_RUN_DIRTY_CROSS_SEED_SAVE, "wrong seed"},     {AP_RUN_DIRTY_WALL_CLOCK_JUMP, "savestate/pause"},
    {AP_RUN_DIRTY_CLOCK_BEFORE_GEN, "clock"},         {AP_RUN_DIRTY_EXTERNAL_FLAGS, "external flags"},
    {AP_RUN_DIRTY_EXTERNAL_ITEMS, "external items"},
};

/** The always-on timer, bottom left while a file is active; a dirtied run turns it red and names the reasons, so
 *  runners don't find out only at the credits. */
static void rtaTimerDisp(CameraId cameraId, void* param) {
    u32 frames;
    u32 seconds, centis;
    u8 dirtyMask;
    char text[32];
    char reasons[96];
    u32 pos;
    BOOL first;
    u32 i;

    (void)cameraId;
    (void)param;
    fogOff();
    frames = RTA_FRAMES;
    seconds = frames / 60;
    centis = (frames % 60) * 100 / 60;
    dirtyMask = RUN_DIRTY;

    ap_util_snprintf(text, sizeof(text), "%u:%02u:%02u.%02u", seconds / 3600, (seconds / 60) % 60, seconds % 60,
                     centis);
    ap_DrawString(text, -272.0f, -196.0f, dirtyMask != 0 ? 0xFF5050FF : 0xFFFFFFC8, 0.8f);

    if (dirtyMask != 0) {
        pos = ap_util_snprintf(reasons, sizeof(reasons), "Run invalid: ");
        first = TRUE;
        for (i = 0; i < sizeof(dirtyLabels) / sizeof(dirtyLabels[0]); i++) {
            if ((dirtyMask & dirtyLabels[i].bit) == 0) {
                continue;
            }
            if (pos < sizeof(reasons)) {
                pos += ap_util_snprintf(reasons + pos, sizeof(reasons) - pos, "%s%s", first ? "" : ", ",
                                        dirtyLabels[i].label);
            }
            first = FALSE;
        }
        ap_DrawString(reasons, -272.0f, -176.0f, 0xFF5050FF, 0.62f);
    }
}

/** FNV-1a (32-bit) for the credits code. Keep in sync with the apworld's verification.py. */
static u32 fnv1a32(const void* data, u32 len, u32 hash) {
    const u8* p = (const u8*)data;
    u32 i;

    for (i = 0; i < len; i++) {
        hash ^= p[i];
        hash *= 0x01000193u;
    }
    return hash;
}

static u32 cStrLen(const char* s) {
    u32 n = 0;

    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static void creditsResultsDisp(CameraId cameraId, void* param) {
    u32 frames, seconds, centis;
    char seed[17];
    const u8* encoded;
    u8 dirtyMask;
    char dirtyMark[8];
    char timeLine[40];
    char seedLine[40];
    char codeLine[40];
    char scratch[32];
    u32 payloadFrames, payload, mac, mask, whitened;
    u32 i;

    (void)cameraId;
    (void)param;
    fogOff();
    frames = RTA_FRAMES;
    seconds = frames / 60;
    centis = (frames % 60) * 100 / 60;

    // The seed is only ever decoded here, once the run is over, and only onto the stack
    encoded = (const u8*)AP_SEED_ADDR;
    for (i = 0; i < 16; i++) {
        seed[i] = (char)(encoded[i] ^ seedObfuscationKey[i]);
    }
    seed[16] = '\0';

    // A dirtied run shows the reason bits after the time (decoded by verification.py)
    dirtyMask = RUN_DIRTY;
    dirtyMark[0] = '\0';
    if (dirtyMask != 0) {
        ap_util_snprintf(dirtyMark, sizeof(dirtyMark), " *%X", dirtyMask);
    }
    ap_util_snprintf(timeLine, sizeof(timeLine), "Time: %u:%02u:%02u.%02u%s", seconds / 3600, (seconds / 60) % 60,
                     seconds % 60, centis, dirtyMark);
    ap_util_snprintf(seedLine, sizeof(seedLine), "Seed: %s", seed);

    // The code: the frame count and dirty mask are the payload, authenticated by a keyed MAC over "payload|seed",
    // then whitened with a keystream from the MAC, so the code alone carries what verifies a run while similar runs
    // give unrelated codes. Checked by verification.py / the website's race leaderboards.
    payloadFrames = frames > 0xFFFFFF ? 0xFFFFFF : frames; // 6 hex digits, ~77 h cap
    payload = (payloadFrames << 8) | dirtyMask;

    ap_util_snprintf(scratch, sizeof(scratch), "%08X|%s", payload, seed);
    mac = fnv1a32(scratch, cStrLen(scratch), fnv1a32(seedObfuscationKey, sizeof(seedObfuscationKey), 0x811C9DC5u));
    ap_util_snprintf(scratch, sizeof(scratch), "%08X|%s", mac, seed);
    mask = fnv1a32(scratch, cStrLen(scratch), fnv1a32(seedObfuscationKey, sizeof(seedObfuscationKey), 0xCBF29CE4u));
    whitened = payload ^ mask;

    ap_util_snprintf(codeLine, sizeof(codeLine), "Code: %04X-%04X-%04X-%04X", whitened >> 16, whitened & 0xFFFF,
                     mac >> 16, mac & 0xFFFF);

    ap_DrawString(timeLine, -272.0f, -128.0f, 0xFFFFFFFF, 0.9f);
    ap_DrawString(seedLine, -272.0f, -154.0f, 0xFFFFFFFF, 0.9f);
    ap_DrawString(codeLine, -272.0f, -180.0f, 0xFFFFFFFF, 0.9f);
}

void ap_rta_Draw(void) {
    if (!saveFileActive || ap_settings()->rtaTimer == 0) {
        return;
    }
    if (inEndingArea()) {
        if (seqGetSeq() == SEQ_GAME) {
            dispEntry(CAMERA_DEBUG_3D, 160.0f, DISP_MODE_ALPHA_TEST, creditsResultsDisp, NULL);
        }
    } else {
        dispEntry(CAMERA_DEBUG_3D, 160.0f, DISP_MODE_ALPHA_TEST, rtaTimerDisp, NULL);
    }
}
