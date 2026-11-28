// AP: multiplayer ghosts (include/ap/ghosts.h; ap/PLAN-mod-port.md phase 6). Ported from TTYDAP
// rel/source/GhostPeers.cpp: its animPoseAutoRelease hook is now a call from animPoseAutoRelease.

#include "ap/ghosts.h"
#include "ap/boss_preview.h"
#include "ap/state.h"
#include "driver/animdrv.h"
#include "driver/camdrv.h"
#include "driver/mapdrv.h"
#include "driver/npcdrv.h"
#include "driver/seqdrv.h"
#include "manager/fontmgr.h"
#include "mario/mario.h"
#include "mario/mario_motion.h"
#include "mario/mariost.h"
#include "memory.h"
#include "mot/mot_plane.h"
#include "mot/mot_ship.h"
#include "pmario_sound.h"
#include "system.h"
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <string.h>

void ap_vanilla_animPoseAutoRelease(s32 type); // animdrv.c
// animdrv.c: the recolour of a pose's model draws, set to the ghosts' colours by ap_ghosts_Init
extern const ApTevRecolor* (*ap_hook_animPoseRecolor)(s32 poseId, s32 texId, const AnimationPoseData* data);
// fontmgr.c: white vertices instead of the rainbow hue for text that doesn't read them
extern BOOL ap_font_no_vertex_color;

// Profiling of the ghosts' per-frame CPU (OS ticks, 40.5 MHz), read from outside (scratchpad ghost_frames.py):
// [0] UpdateAll, [1] DrawAll, [2] DrawNameTagsAll (last frame), [3] recolour-hook calls and [4] its ticks (last
// frame), [5]/[6] the running ones, [7] frames
volatile u32 ap_ghost_prof[8];

ApGhostState* ap_ghost_state = NULL;

// PeerSlot.flags2 (the peer's MarioWork.dispFlags): the pose the peer draws
#define FLAGS2_EFFECTS 0x10000000 // MARIO_DISP_FLAG_EVT_POSE: e_mario
#define FLAGS2_REAR 0x80000000    // a_mario_r

// How long the freeze is kept after the client's watchdog counter stops advancing. Generous: the client's game
// thread can stall for a second or more on a blocking lobby request, and lapsing the freeze mid-hide-phase would be
// worse than a slightly late recovery.
#define FREEZE_WATCHDOG_FRAMES 300 // ~5 s

static const char defaultHitPoseName[] = "M_N_7";
// 1.25 (not 1.0) and 30 (not 15): hide and seek's seekers land hits without near-pixel-perfect alignment
#define DEFAULT_HIT_REACH_SCALE 1.25f
#define DEFAULT_HIT_PEER_WIDTH 30.0f
// Hits are rejected when the peer is further above or below than this (no hits through a floor)
#define DEFAULT_HIT_VERTICAL_TOLERANCE 80.0f
#define DEFAULT_MAX_RENDERED_PEERS 24

// Body model AGB names per emblem (marioGetColor): none (Mario), L (Luigi), W (Wario), both (Waluigi). Columns:
// forward, rear, effects (mario.c's triplets)
static const char* const agbSets[4][3] = {
    {"a_mario", "a_mario_r", "e_mario"},
    {"a_mario_l", "a_mario_lr", "e_mario_l"},
    {"a_mario_w", "a_mario_wr", "e_mario_w"},
    {"a_mario_wl", "a_mario_wlr", "e_mario_wl"},
};
#define POSE_GROUP 2

// A ghost's emblem is drawn on Mario's own model (agbSets[0]) by recolouring its textures at draw time (mapdrv.c
// ApTevRecolor, through ap_hook_animPoseRecolor), not by loading the emblem's own set: those are the same rig with
// hue-shifted textures, 1.8 MB of smart heap per colour, and a fourth colour in a busy room failed to load and
// crashed the game. A rule blends toward a target by mask (condA - condB - floor) x 4; the target is the texture's
// channels (R, G, B), or konst colour 2/3 times one channel (KONST2/3: any RGB, shading kept). Channels 0 red,
// 1 green, 2 blue; floor/amount GXTevKAlphaSel fractions (0 = 1, 4 = 1/2, 6 = 1/4). Red (cap, shirt) is R over G by
// more than 1/4 (skin, R - G <= 1/4, stays); blue (overalls) is B over R by more than 1/4.
AP_STATIC_ASSERT(tev_recolor_size, sizeof(ApTevRecolor) == 36);
#define QUARTER 6
#define HALF 4
#define KONST2 0x12
#define KONST3 0x13
#define EMBLEM_COUNT 6
static const ApTevRecolor emblemRecolor[EMBLEM_COUNT] = {
    {0, 0, {0, 0}, {{0, 0, 0, 0}, {0, 0, 0, 0}}, {{0}}},                    // 0 Mario
    {1, 0, {0, 0}, {{0, 0, 0, 0}, {0, 0, 0, 0}}, {{0, 1, {1, 0, 2}, 0, QUARTER, 0}}}, // 1 L: red -> green
    {2, 0, {0, 0}, {{0, 0, 0, 0}, {0, 0, 0, 0}}, {{0, 1, {0, 0, 2}, 0, QUARTER, 0},   // 2 W: red -> yellow
                                                  {2, 0, {2, 1, 2}, 0, QUARTER, 0}}}, //      blue -> purple
    {2, 0, {0, 0}, {{0, 0, 0, 0}, {0, 0, 0, 0}}, {{0, 1, {0, 1, 0}, 0, QUARTER, 0},   // 3 WL: red -> purple
                                                  {2, 0, {2, 1, 2}, 0, QUARTER, 0}}}, //       blue -> purple
    {1, 0, {0, 0}, {{0, 0, 0, 0}, {0, 0, 0, 0}}, {{0, 1, {0, 0, 0}, 0, QUARTER, 0}}}, // 4 white (test)
    {1, 0, {0, 0}, {{0, 0, 0, 0}, {0, 0, 0, 0}}, {{0, 1, {0, 0, 0}, HALF, QUARTER, 0}}}, // 5 pink (test)
};

// A Mario's own colours (key: hat RGB, pants RGB, flags 1 hat / 2 pants): the cap and shirt become the hat colour
// times their red channel, the overalls the pants colour times their blue channel
typedef struct ColorRecolor {
    ApTevRecolor recolor;
    u8 key[7];
} ColorRecolor;

static void setRule(ApTevRecolorRule* rule, u8 condA, u8 condB, u8 target0, u8 target1) {
    rule->condA = condA;
    rule->condB = condB;
    rule->target[0] = target0;
    rule->target[1] = target1;
    rule->target[2] = 0;
    rule->amount = 0;
    rule->floor = QUARTER;
    rule->pad = 0;
}

static const ApTevRecolor* buildColors(ColorRecolor* c, const u8 key[7]) {
    if (!(key[6] & 3)) {
        return NULL;
    }
    if (memcmp(key, c->key, sizeof(c->key)) != 0 || c->recolor.count == 0) {
        memcpy(c->key, key, sizeof(c->key));
        memset(&c->recolor, 0, sizeof(c->recolor));
        c->recolor.konst[0].r = key[0];
        c->recolor.konst[0].g = key[1];
        c->recolor.konst[0].b = key[2];
        c->recolor.konst[0].a = 255;
        c->recolor.konst[1].r = key[3];
        c->recolor.konst[1].g = key[4];
        c->recolor.konst[1].b = key[5];
        c->recolor.konst[1].a = 255;
        if (key[6] & 1) {
            setRule(&c->recolor.rules[c->recolor.count++], 0, 1, KONST2, 0);
        }
        if (key[6] & 2) {
            setRule(&c->recolor.rules[c->recolor.count++], 2, 0, KONST3, 2);
        }
    }
    return &c->recolor;
}

// The local Mario's colours (APSettings marioHatColor/marioPantsColor)
static ColorRecolor playerColors;

static const ApTevRecolor* playerRecolor(void) {
    ApState* s = ap_state();
    const APSettings* settings = s != NULL ? s->apSettings : NULL;
    u8 key[7];

    if (settings == NULL) {
        return NULL;
    }
    key[0] = settings->marioHatColor[0];
    key[1] = settings->marioHatColor[1];
    key[2] = settings->marioHatColor[2];
    key[3] = settings->marioPantsColor[0];
    key[4] = settings->marioPantsColor[1];
    key[5] = settings->marioPantsColor[2];
    key[6] = settings->marioColorFlags;
    return buildColors(&playerColors, key);
}

// Each ghost's colours (its PeerSlot hatColor/pantsColor/colorFlags, v3)
static ColorRecolor peerColors[AP_GHOST_MAX_PEERS];
// poseEmblem values from PEER_COLORS up: the ghost slot whose own colours the pose is drawn in
#define PEER_COLORS 64
// The emblem of each pose (animdrv pose id, 256 of them) a ghost holds; -1 none (ap_ghosts_Init)
static s8 poseEmblem[256];
// Ghost slots holding Mario's base set while the local player wears an emblem (the base set loaded for them)
static s32 baseHolders;

static void setPoseEmblem(s32 poseId, s8 emblem) {
    if (poseId >= 0 && poseId < 256) {
        poseEmblem[poseId] = emblem;
    }
}

/** A ghost's paper pose (plane, boat, ...) released: its recolour mark goes with it (the id may be the local
 *  player's next). */
static void releaseGhostPaper(s32 paperPoseId) {
    setPoseEmblem(paperPoseId, -1);
    animPaperPoseRelease(paperPoseId);
}

#define GHOST_SCALE 2.0f

#define NAME_TAG_SCREEN_SCALE_X 280.0f
#define NAME_TAG_SCREEN_SCALE_Y 240.0f
#define NAME_TAG_WORLD_Y_OFFSET 50.0f
#define NAME_TAG_FONT_SCALE 0.5f

#define SFX_QUEUE_MAX 8
#define ACTIVE_LOOPS_PER_SLOT 8
#define BLOCKED_SFX_PER_SLOT 8

/** A looping sound a ghost plays here. */
typedef struct ActiveLoop {
    u16 sfxId;
    s32 channel;
    char animNameAtStart[16];
    u8 inUse;

    char animCandidate[16];
    u8 stableFrames;
    u8 watching;

    // Motion-id latch: animName churns through transition anims in paper modes (plane, tube), so a latch on it
    // never arms for them; motionId is stable for the whole mode, so this catches the mode's end
    u16 motionAtStart;
    u16 motionCandidate;
    u8 motionStableFrames;
    u8 motionWatching;

    // Started by the SFX ring's anim-bound path, not state-sync: the janitor owns it, and state-sync must not reap
    // it for not being in peer.activeLoops (it never is)
    u8 ringManaged;

    // Frames since the start (the janitor): a ring-managed loop too short for the motion latch to arm (0x162 spin
    // flatten) is stopped at RING_LOOP_MAX_FRAMES
    u16 framesAlive;
} ActiveLoop;

/** The game's side of a peer: its poses, the smoothed pose it is drawn at, its sounds. */
typedef struct GhostSlot {
    // Staggered animation: the pose last given animPoseMain, and whether it must run next frame whatever the
    // stagger (a new animation set on it; -1/TRUE after a release)
    s32 lastAnimatedPose;
    u8 animDirty;
    u8 forwardAllocated;
    u8 rearAllocated;
    u8 effectsAllocated;
    s32 forwardPoseId;
    s32 rearPoseId;
    s32 effectsPoseId;

    s8 activePose;

    u8 lastColorIndex;
    s8 costumeHeld;

    char lastAnimForward[16];
    char lastAnimRear[16];
    char lastAnimEffects[16];

    char lastPaperAnim[16];

    s32 paperPoseId;
    char lastPaperAgb[32];

    f32 renderX;
    f32 renderY;
    f32 renderZ;
    f32 renderRotY;

    f32 renderRotX;
    f32 renderRotZ;
    f32 renderPivotX;
    f32 renderPivotY;
    f32 renderPivotZ;

    f32 lastSeenRotY;
    f32 lastSeenRotX;
    f32 lastSeenRotZ;
    f32 velRotY;
    f32 velRotX;
    f32 velRotZ;
    u8 spinTrackingInitY;
    u8 spinTrackingInitX;
    u8 spinTrackingInitZ;

    f32 segStartX, segStartY, segStartZ;
    f32 segTargetX, segTargetY, segTargetZ;
    f32 segStartPivotX, segStartPivotY, segStartPivotZ;
    f32 segTargetPivotX, segTargetPivotY, segTargetPivotZ;
    f32 segStartRotY, segStartRotX, segStartRotZ;
    f32 segDeltaRotY, segDeltaRotX, segDeltaRotZ;
    f32 interpFrames;
    s32 interpFramesSince;
    u16 lastMotionTimer;

    u8 renderInitialized;

    s32 hitFramesRemaining;

    u8 lastConsumedSfxSeq;
    u8 sfxSeqInitialized;

    // Frames before the next one-shot replay: keeps the mixer from stealing a voice from a batch (hammer 0x160 +
    // 0x161 in one publish)
    u8 sfxReplayCooldown;

    // Backoff before retrying a failed animPaperPoseEntry, so a peer whose paper rig can't load here doesn't
    // re-allocate every frame
    u8 paperRetryCooldown;

    // One-shots waiting to be replayed, one per cooldown window. Batched one-shots are copied here and consumed off
    // the wire at once, so a deferred sound survives the wire dropping it (the loopback window is ~6 frames)
    u16 sfxQueue[SFX_QUEUE_MAX];
    u8 sfxQueueHead;
    u8 sfxQueueCount;

    // peer.mapName last seen: a peer's map change drops the queue, so its pre-arrival landing and footsteps don't
    // replay as a "room entered" chorus
    char lastMapName[16];

    ActiveLoop activeLoops[ACTIVE_LOOPS_PER_SLOT];

    u16 blockedSfx[BLOCKED_SFX_PER_SLOT];
} GhostSlot;

// Time-based retargeting: a new snapshot (position, rotation or motionTimer changed) starts a segment from the drawn
// pose to the new target, traversed over the measured inter-arrival interval (clamped). Up to INTERP_EXTRAP_CAP
// extrapolates when a packet is late; past INTERP_STARVE_RESET intervals with no arrival the peer is taken to have
// stopped and the pose snaps to the target.
#define INTERP_MIN_FRAMES 3.0f
#define INTERP_MAX_FRAMES 15.0f
#define INTERP_EXTRAP_CAP 1.25f
#define INTERP_STARVE_RESET 2.0f
#define ARRIVAL_POS_EPS2 0.02f
#define ARRIVAL_ROT_EPS 0.05f

#define ANIM_STABILITY_FRAMES 10

// The cap of ring-managed loops that never arm the motion latch (short looping SEs): ~0.67 s
#define RING_LOOP_MAX_FRAMES 40

// One-shot replays drain one a frame, so same-burst SEs (hammer DON + WOO) stay together, without a same-frame flood
#define SFX_REPLAY_SPACING 1

#define PAPER_RETRY_FRAMES 60

static s32 costumeRefs[4];

static void costumeAcquire(s8 colorIndex) {
    if (colorIndex >= 1 && colorIndex <= 3) {
        ++costumeRefs[colorIndex];
    }
}

static void costumeRelease(s8 colorIndex) {
    if (colorIndex >= 1 && colorIndex <= 3 && costumeRefs[colorIndex] > 0) {
        --costumeRefs[colorIndex];
    }
}

static GhostSlot* slots;
// Staggered ghost animation (ap_ghosts_UpdateAll): frame counter, ghosts drawn last frame and this frame
static u32 ghostFrame;
static s32 drawnGhostsLast;
static s32 drawnGhostsNow;
static BOOL initialized;

#define HIT_GRACE_FRAMES 90
#define HIT_LOCK_DURATION_FRAMES 30    // ~0.5 s
#define HIT_QUEUE_TIMEOUT_FRAMES (60 * 5) // 5 s before giving up
static s32 hitGraceRemaining;
static s32 hitLockRemaining;
static s32 hitQueuedTimeout;
static BOOL hitQueued;
static BOOL hitLockApplied; // a marioKeyOff of ours still to release
static BOOL hitPosePending; // M_N_7 deferred until the forced stay motion has settled
static s32 hitPoseDelay;

// Set around the ghosts' own sound calls, so the local-sound hooks don't publish them
static BOOL inReceiverReplay;

static const ApGhostBlock* getValidBlock(void) {
    const ApGhostBlock* block = &ap_ghost_state->peerBlock;

    if (block->magic != AP_GHOST_MAGIC) {
        return NULL;
    }
    if (block->version != AP_GHOST_VERSION) {
        return NULL;
    }
    return block;
}

static BOOL peerOnLocalMap(const ApGhostPeer* peer) {
    if (gp == NULL) {
        return FALSE;
    }
    return strncmp(peer->mapName, gp->currentMapName, sizeof(peer->mapName)) == 0;
}

// Mario's field sounds (overworld and voice) from pssfxlist. The battle-only ones are left out: a peer can't be in
// this battle, and peers in their own battles would be a murmur of chatter. SFX_TABLE.csv + WHITELIST_NAMES.txt map
// the ids to names.
static const u16 sfxWhitelist[] = {
    0x064, 0x085, 0x087, 0x088, 0x089, 0x08A, 0x08B, 0x08C, 0x08D, 0x08F, 0x091, 0x09D, 0x09E, 0x09F, 0x0A0, 0x0A1,
    0x0A5, 0x0A6, 0x0A7, 0x0A8, 0x0A9, 0x0AB, 0x0AC, 0x0AD, 0x0AE, 0x0AF, 0x0B1, 0x0B2, 0x0B3, 0x0B4, 0x0B5, 0x0B7,
    0x0B9, 0x0BA, 0x0BC, 0x0BE, 0x0BF, 0x0C0, 0x0C2, 0x0C3, 0x0C4, 0x0C5, 0x0C7, 0x0C8, 0x0CA, 0x0CB, 0x0CD, 0x0CE,
    0x0D0, 0x0D1, 0x0D2, 0x0D3, 0x0D4, 0x0D5, 0x0D7, 0x0D8, 0x0D9, 0x0DB, 0x0DC, 0x0DE, 0x0DF, 0x0E1, 0x0E2, 0x0E4,
    0x0E6, 0x0E7, 0x0E8, 0x0E9, 0x0EA, 0x0EC, 0x0ED, 0x0EF, 0x140, 0x141, 0x142, 0x143, 0x144, 0x145, 0x146, 0x147,
    0x148, 0x149, 0x14A, 0x14B, 0x14D, 0x14F, 0x150, 0x151, 0x152, 0x153, 0x154, 0x156, 0x157, 0x158, 0x159, 0x15B,
    0x15C, 0x15D, 0x15E, 0x15F, 0x160, 0x161, 0x162, 0x163, 0x165, 0x166, 0x167, 0x168, 0x169, 0x16B, 0x16D, 0x16F,
    0x170, 0x171, 0x173, 0x174, 0x175, 0x177, 0x178, 0x179, 0x17A, 0x17B, 0x17C, 0x17D, 0x17E, 0x17F, 0x180, 0x181,
    0x182, 0x183, 0x184, 0x185, 0x186, 0x187, 0x188, 0x189, 0x18A, 0x18B, 0x18C, 0x18D, 0x18E, 0x18F, 0x190, 0x191,
    0x192, 0x194, 0x195, 0x196, 0x197, 0x199, 0x19B, 0x19C, 0x19E, 0x19F, 0x1A1, 0x1A2, 0x1A4, 0x1A5, 0x1A6, 0x1A8,
    0x1A9, 0x1AA, 0x1AB, 0x200, 0x3BA, 0x3BB, 0x3BC, 0x3ED, 0x3EF, 0x42A, 0x42B,
    0x42E, // SFX_STG4_WAVE1
    0x5D9, 0x5DA, 0x5F7, 0x5F9, 0x5FA,
    0x686, // SFX_STG5_WAVE1 (Keelhaul Key)
    0x6EF, 0x702, 0x703, 0x704, 0x705, 0x7B5,
    // Water, sea and ship ambience (they go through psndSFXOn; mot_ship doesn't call psndENV*): the boat ride between
    // Rogueport and Keelhaul Key
    0x8D9, 0x8DA, 0x8DB, 0x8DC, // SFX_EVT_GAME_BOAT_*
    0x1013, 0x1014,             // SFX_AMB_SEA1/2
    0x1015, 0x1016,             // SFX_ENV_SHIP1/2
    0x1017,                     // SFX_ENV_SEA_GULL1
    0x1018,                     // SFX_AMB_SHIP_CREAK1
    0x1027, 0x1028,             // SFX_ENV_WATER1/2
    0x1040,                     // SFX_AMB_WATER3
    0x1048, 0x1049,             // SFX_AMB_WATER_WOOD1/2
    0x91F,                      // the boat fold (seen at run time)
};
#define SFX_WHITELIST_LEN ((s32)(sizeof(sfxWhitelist) / sizeof(sfxWhitelist[0])))

static BOOL sfxIsAllowed(s32 sfxId) {
    s32 i;
    u16 id;

    if (sfxId < 0 || sfxId > 0xFFFF) {
        return FALSE;
    }
    id = (u16)sfxId;
    for (i = 0; i < SFX_WHITELIST_LEN; i++) {
        if (sfxWhitelist[i] == id) {
            return TRUE;
        }
    }
    return FALSE;
}

static ActiveLoop* findActiveLoop(GhostSlot* slot, u16 sfxId) {
    s32 i;

    for (i = 0; i < ACTIVE_LOOPS_PER_SLOT; i++) {
        ActiveLoop* e = &slot->activeLoops[i];
        if (e->inUse && e->sfxId == sfxId) {
            return e;
        }
    }
    return NULL;
}

static ActiveLoop* findFreeActiveLoop(GhostSlot* slot) {
    s32 i;

    for (i = 0; i < ACTIVE_LOOPS_PER_SLOT; i++) {
        if (!slot->activeLoops[i].inUse) {
            return &slot->activeLoops[i];
        }
    }
    return NULL;
}

static void clearActiveLoop(ActiveLoop* entry) {
    // Channel 0 is a valid index; only -1 means none
    if (entry->inUse && entry->channel != -1) {
        psndSFXOff(entry->channel);
    }
    entry->inUse = FALSE;
    entry->sfxId = 0;
    entry->channel = 0;
    entry->animNameAtStart[0] = '\0';
    entry->animCandidate[0] = '\0';
    entry->stableFrames = 0;
    entry->watching = FALSE;
    entry->motionAtStart = 0;
    entry->motionCandidate = 0;
    entry->motionStableFrames = 0;
    entry->motionWatching = FALSE;
    entry->ringManaged = FALSE;
    entry->framesAlive = 0;
}

/** Stops all of a slot's loops (slot release, a map change, the peer gone). */
static void stopAllActiveLoops(GhostSlot* slot) {
    s32 i;

    inReceiverReplay = TRUE;
    for (i = 0; i < ACTIVE_LOOPS_PER_SLOT; i++) {
        clearActiveLoop(&slot->activeLoops[i]);
    }
    inReceiverReplay = FALSE;
}

/** A newly started loop's tracking entry. */
static void startActiveLoop(ActiveLoop* e, const ApGhostPeer* peer, u16 sfxId, s32 channel, BOOL ringManaged) {
    e->sfxId = sfxId;
    e->channel = channel;
    e->inUse = TRUE;
    memcpy(e->animCandidate, peer->animName, sizeof(peer->animName));
    e->animCandidate[sizeof(e->animCandidate) - 1] = '\0';
    e->stableFrames = 1;
    e->watching = FALSE;
    e->animNameAtStart[0] = '\0';
    e->motionCandidate = peer->motionId;
    e->motionStableFrames = 1;
    e->motionWatching = FALSE;
    e->motionAtStart = 0;
    e->ringManaged = ringManaged;
    e->framesAlive = 0;
}

static s32 publishedLoops(const ApGhostPeer* peer) {
    return peer->activeLoopCount > AP_GHOST_LOOPS_PER_PEER ? AP_GHOST_LOOPS_PER_PEER : peer->activeLoopCount;
}

static BOOL loopPublished(const ApGhostPeer* peer, s32 published, u16 sfxId) {
    s32 i;

    for (i = 0; i < published; i++) {
        if (peer->activeLoops[i] == sfxId) {
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL isBlockedSfx(const GhostSlot* slot, u16 sfxId);

/** The peer's published loops: stops the ones it dropped, starts the new ones. */
static void syncActiveLoopsFromState(const ApGhostPeer* peer, GhostSlot* slot) {
    const s32 published = publishedLoops(peer);
    s32 i;

    inReceiverReplay = TRUE;
    for (i = 0; i < ACTIVE_LOOPS_PER_SLOT; i++) {
        ActiveLoop* e = &slot->activeLoops[i];
        if (!e->inUse) {
            continue;
        }
        // Ring-managed (anim-bound) entries are the janitor's: never in peer.activeLoops, reaping them here would
        // stop the loop the frame the ring started it
        if (e->ringManaged) {
            continue;
        }
        if (!loopPublished(peer, published, e->sfxId)) {
            clearActiveLoop(e);
        }
    }
    inReceiverReplay = FALSE;

    // Off-map peers get no loops (no position here)
    if (!peerOnLocalMap(peer)) {
        return;
    }

    for (i = 0; i < published; i++) {
        const u16 sfxId = peer->activeLoops[i];
        s32 channel;
        ActiveLoop* e;

        if (sfxId == 0) {
            continue;
        }
        // Against peers on an older mod that didn't filter its loops: no menu sounds (SFX_PRESS_START1 = 8) as
        // arrival jingles
        if (!sfxIsAllowed(sfxId)) {
            continue;
        }
        if (findActiveLoop(slot, sfxId) != NULL) {
            continue;
        }
        if (isBlockedSfx(slot, sfxId)) {
            continue;
        }

        inReceiverReplay = TRUE;
        channel = psndSFXOn_3D((const char*)(u32)sfxId, (Vec*)&peer->position);
        inReceiverReplay = FALSE;

        if (channel == -1) {
            continue;
        }

        e = findFreeActiveLoop(slot);
        if (e == NULL) {
            // Table full: stop it, no orphan
            inReceiverReplay = TRUE;
            psndSFXOff(channel);
            inReceiverReplay = FALSE;
            continue;
        }
        startActiveLoop(e, peer, sfxId, channel, FALSE);
    }
}

static const u16 animBoundLoopSfx[] = {
    0x17B, // mot_roll loop
    0x190, // mot_ship loop
    0x162, // hammer spin-attack flatten: a short looping SE, too brief for 20 Hz state-sync; rides the ring, stopped
           // by the ring loops' cap
    0x15B,
    0x15C,
    0x15D, // hammer windup/swing whoosh: looping per swing, so it re-triggers each swing (state-sync can't see a
           // re-fire) and stops by the cap or the motion janitor
};
#define ANIM_BOUND_LOOP_SFX_LEN ((s32)(sizeof(animBoundLoopSfx) / sizeof(animBoundLoopSfx[0])))

static BOOL isAnimBoundLoop(u16 sfxId) {
    s32 i;

    for (i = 0; i < ANIM_BOUND_LOOP_SFX_LEN; i++) {
        if (animBoundLoopSfx[i] == sfxId) {
            return TRUE;
        }
    }
    return FALSE;
}

// The sounds that really loop and need a stop on the receivers: only these are published as loops. One-shots
// (jump, footsteps, landing) get a channel the engine frees without a psndSFXOff; published as loops, receivers would
// skip their one-shot replay and drop them.
static const u16 loopSfx[] = {
    0x17B,                         // mot_roll tube loop
    0x17F,                         // mot_plane glide loop
    0x190,                         // mot_ship loop (0x18F/0x192 are one-shots)
    0x8D9, 0x8DA, 0x8DB, 0x8DC,    // boat ambience
    0x1013, 0x1014, 0x1015, 0x1016, // sea / ship ambience
    0x1017, 0x1018,                // gull / ship creak
    0x1027, 0x1028, 0x1040, 0x1048, 0x1049, // water ambience
};
#define LOOP_SFX_LEN ((s32)(sizeof(loopSfx) / sizeof(loopSfx[0])))

static BOOL isLoopSfx(u16 sfxId) {
    s32 i;

    for (i = 0; i < LOOP_SFX_LEN; i++) {
        if (loopSfx[i] == sfxId) {
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL isBlockedSfx(const GhostSlot* slot, u16 sfxId) {
    s32 i;

    for (i = 0; i < BLOCKED_SFX_PER_SLOT; i++) {
        if (slot->blockedSfx[i] == sfxId) {
            return TRUE;
        }
    }
    return FALSE;
}

static void addBlockedSfx(GhostSlot* slot, u16 sfxId) {
    s32 i;

    for (i = 0; i < BLOCKED_SFX_PER_SLOT; i++) {
        if (slot->blockedSfx[i] == sfxId) {
            return;
        }
    }
    for (i = 0; i < BLOCKED_SFX_PER_SLOT; i++) {
        if (slot->blockedSfx[i] == 0) {
            slot->blockedSfx[i] = sfxId;
            return;
        }
    }
    // Full (8 slots for 4 anim-bound ids): dropped
}

/** Stops loops whose motion ended (and ring loops past their cap); prunes the blocklist. */
static void runAnimBoundJanitor(const ApGhostPeer* peer, GhostSlot* slot) {
    const s32 published = publishedLoops(peer);
    s32 i;

    // Pass 1: the motion-id latch; a loop stops once the peer leaves the motion it started in. Motion only: an anim
    // anchor armed on the plane/boat fold and then "drifted" to the glide/sail anim, stopping and blocklisting the
    // loop so state-sync never restarted it. Every loop is one sustained sound within one motion.
    inReceiverReplay = TRUE;
    for (i = 0; i < ACTIVE_LOOPS_PER_SLOT; i++) {
        ActiveLoop* e = &slot->activeLoops[i];
        u16 stoppedId;

        if (!e->inUse) {
            continue;
        }

        // Short ring loops (0x162) never arm the latch: bounded by frames
        if (e->ringManaged) {
            if (e->framesAlive < 0xFFFF) {
                ++e->framesAlive;
            }
            if (e->framesAlive >= RING_LOOP_MAX_FRAMES) {
                clearActiveLoop(e);
                continue;
            }
        }

        if (!e->motionWatching) {
            if (e->motionCandidate == peer->motionId) {
                if (e->motionStableFrames < 0xFF) {
                    ++e->motionStableFrames;
                }
                if (e->motionStableFrames >= ANIM_STABILITY_FRAMES) {
                    e->motionAtStart = e->motionCandidate;
                    e->motionWatching = TRUE;
                }
            } else {
                e->motionCandidate = peer->motionId;
                e->motionStableFrames = 1;
            }
            continue; // not armed yet
        }

        if (e->motionAtStart == peer->motionId) {
            continue; // still in the mode
        }

        stoppedId = e->sfxId;
        clearActiveLoop(e);
        if (loopPublished(peer, published, stoppedId)) {
            addBlockedSfx(slot, stoppedId);
        }
    }
    inReceiverReplay = FALSE;

    // Pass 2: unblock the ids the source dropped
    for (i = 0; i < BLOCKED_SFX_PER_SLOT; i++) {
        if (slot->blockedSfx[i] == 0) {
            continue;
        }
        if (!loopPublished(peer, published, slot->blockedSfx[i])) {
            slot->blockedSfx[i] = 0;
        }
    }
}

static s32 currentMaxRenderedPeers(void) {
    u32 v = *(volatile u32*)&ap_ghost_state->maxRenderedPeers;

    // AP_GHOST_MAX_PEERS: the animation heap is sized for that many ghosts
    if (v > (u32)AP_GHOST_MAX_PEERS) {
        v = (u32)AP_GHOST_MAX_PEERS;
    }
    return (s32)v;
}

static BOOL slotMayAllocate(const GhostSlot* slot) {
    const s32 idx = slot - &slots[0];

    return idx >= 0 && idx < currentMaxRenderedPeers();
}

// Mario's images whose red/blue isn't clothing (mouths, open-mouthed, hurt and blushing faces, sweat drops, ...):
// left as drawn. TPL indices by texture file (the images Nintendo's emblem sets never change): a_mario- (the field's
// forward and effects models, battle b_mario, ...) and a_mario_r- (the rear model)
static const u8 forwardKeep[] = {27, 28, 29, 30, 80, 104, 111, 112, 129, 130, 131, 143, 144, 145, 146, 148, 149};
static const u8 rearKeep[] = {41, 78, 92, 93, 94, 95, 117, 118, 119, 120, 122, 123};
// p_hune- (the paper boat): its blue star paper
static const u8 boatKeep[] = {2};

// The base Mario models the player's colours go on: field forward/rear/effects, battle, t_b_mario (also on
// a_mario's textures), the Mario-head iris transition (OFF_TEXTURE0's head image), the plane and the boat
static const char* const playerModels[] = {"a_mario", "a_mario_r", "e_mario", "b_mario", "t_b_mario",
                                           "OFF_f_in_out_mario", "p_hikohki", "p_hune"};
#define PLAYER_MODEL_COUNT ((s32)(sizeof(playerModels) / sizeof(playerModels[0])))

static BOOL keepTexture(const char* texture, s32 texId) {
    const u8* list = NULL;
    u32 n = 0;
    u32 i;

    if (strcmp(texture, "a_mario") == 0) {
        list = forwardKeep;
        n = sizeof(forwardKeep);
    } else if (strcmp(texture, "a_mario_r") == 0) {
        list = rearKeep;
        n = sizeof(rearKeep);
    } else if (strcmp(texture, "p_hune") == 0) {
        list = boatKeep;
        n = sizeof(boatKeep);
    }
    for (i = 0; i < n; i++) {
        if (list[i] == texId) {
            return TRUE;
        }
    }
    return FALSE;
}

static const ApTevRecolor* poseRecolor(s32 poseId, s32 texId, const AnimationPoseData* data) {
    s32 i;
    s32 emblem;

    if (poseId < 0 || poseId >= 256 || data == NULL) {
        return NULL;
    }
    if (keepTexture(data->textureName, texId)) {
        return NULL;
    }
    if (poseEmblem[poseId] >= PEER_COLORS && poseEmblem[poseId] < PEER_COLORS + AP_GHOST_MAX_PEERS) {
        return &peerColors[poseEmblem[poseId] - PEER_COLORS].recolor;
    }
    if (poseEmblem[poseId] >= 0) { // a ghost's pose: its emblem (0 = drawn as it is)
        return poseEmblem[poseId] > 0 && poseEmblem[poseId] < EMBLEM_COUNT ? &emblemRecolor[poseEmblem[poseId]] : NULL;
    }
    // Anything else on a base Mario model is the player's own Mario (field, paper, battle, menus): their emblem's
    // colours if they wear one, else their yaml colours
    for (i = 0; i < PLAYER_MODEL_COUNT; i++) {
        if (strcmp(data->fileName, playerModels[i]) == 0) {
            // An emblem (Mario's own models are loaded for every colour): its colours over the yaml's
            emblem = marioGetColor();
            if (emblem >= 1 && emblem <= 3) {
                return &emblemRecolor[emblem];
            }
            return playerRecolor();
        }
    }
    return NULL;
}

// Images with a non-clothing red on one side (texture file, TPL index, the half the colours go on): the hurt face,
// its open mouth on the left and the cap on the right
typedef struct HalfImage {
    const char* texture;
    u8 texId;
    u8 region;
} HalfImage;
static const HalfImage halfImages[] = {{"a_mario", 107, AP_TEV_REGION_RIGHT}, {"a_mario_r", 81, AP_TEV_REGION_RIGHT}};
#define HALF_IMAGE_COUNT ((s32)(sizeof(halfImages) / sizeof(halfImages[0])))
// The draw's recolour limited to a half (animdrv uses it before the next draw asks)
static ApTevRecolor halfRecolor;

static const ApTevRecolor* ghostRecolorImpl(s32 poseId, s32 texId, const AnimationPoseData* data) {
    const ApTevRecolor* rc = poseRecolor(poseId, texId, data);
    s32 i;

    if (rc == NULL) {
        return NULL;
    }
    for (i = 0; i < HALF_IMAGE_COUNT; i++) {
        const HalfImage* h = &halfImages[i];
        if (h->texId == texId && strcmp(h->texture, data->textureName) == 0) {
            halfRecolor = *rc;
            halfRecolor.region = h->region;
            return &halfRecolor;
        }
    }
    return rc;
}

/** ap_hook_animPoseRecolor: the ghosts' and the player's colours on Mario's models. */
static const ApTevRecolor* ghostRecolor(s32 poseId, s32 texId, const AnimationPoseData* data) {
    const u32 t = OSGetTick();
    const ApTevRecolor* r = ghostRecolorImpl(poseId, texId, data);

    ap_ghost_prof[5] = ap_ghost_prof[5] + 1;
    ap_ghost_prof[6] = ap_ghost_prof[6] + (OSGetTick() - t);
    return r;
}

/** Drops a slot's three body poses (an emblem change, a release). */
static void releaseBodyPoses(GhostSlot* slot) {
    if (slot->forwardAllocated) {
        animPoseRelease(slot->forwardPoseId);
        slot->forwardAllocated = FALSE;
        slot->forwardPoseId = -1;
        slot->lastAnimatedPose = -1;
        slot->animDirty = TRUE;
        slot->lastAnimForward[0] = '\0';
    }
    if (slot->rearAllocated) {
        animPoseRelease(slot->rearPoseId);
        slot->rearAllocated = FALSE;
        slot->rearPoseId = -1;
        slot->lastAnimRear[0] = '\0';
    }
    if (slot->effectsAllocated) {
        animPoseRelease(slot->effectsPoseId);
        slot->effectsAllocated = FALSE;
        slot->effectsPoseId = -1;
        slot->lastAnimEffects[0] = '\0';
    }
}

/** A ghost is always Mario's own model set (the local player's too, whatever the emblem: the decomp loads it for
 *  every colour) in its player's yaml colours. */
static void ensurePosesAllocated(GhostSlot* slot, u8 colorIndex, const ApGhostPeer* peer) {
    const char* agbForward;
    const char* agbRear;
    const char* agbEffects;
    BOOL isSlot0;
    s32 id;
    s8 recolor;
    s32 index;
    u8 key[7];

    if (!slotMayAllocate(slot)) {
        return;
    }

    // The peer's emblem is ignored: Mario's set in the peer's own colours (setPoseEmblem below)
    colorIndex = 0;

    // Emblem changed since these poses were allocated: the three body poses re-allocate from the new set below. The
    // paper pose stays (the paper AGB carries its own colour)
    if (slot->lastColorIndex != colorIndex) {
        releaseBodyPoses(slot);
        slot->lastColorIndex = colorIndex;
    }

    agbForward = agbSets[colorIndex][0];
    agbRear = agbSets[colorIndex][1];
    agbEffects = agbSets[colorIndex][2];

    isSlot0 = slot == &slots[0];

    if (!slot->forwardAllocated) {
        id = animPoseEntry(agbForward, POSE_GROUP);
        if (id >= 0) {
            slot->forwardPoseId = id;
            slot->forwardAllocated = TRUE;
            slot->animDirty = TRUE;
            slot->lastAnimForward[0] = '\0';
            if (isSlot0) {
                animPoseSetAnim(id, "M_S_1", TRUE);
            }
        }
    }
    if (!slot->rearAllocated) {
        id = animPoseEntry(agbRear, POSE_GROUP);
        if (id >= 0) {
            slot->rearPoseId = id;
            slot->rearAllocated = TRUE;
            slot->animDirty = TRUE;
            slot->lastAnimRear[0] = '\0';
            if (isSlot0) {
                animPoseSetAnim(id, "M_S_1R", TRUE);
            }
        }
    }
    if (!slot->effectsAllocated) {
        id = animPoseEntry(agbEffects, POSE_GROUP);
        if (id >= 0) {
            slot->effectsPoseId = id;
            slot->effectsAllocated = TRUE;
            slot->animDirty = TRUE;
            slot->lastAnimEffects[0] = '\0';
        }
    }

    if (slot->forwardAllocated && slot->costumeHeld != (s8)colorIndex) {
        if (slot->costumeHeld == 0) {
            --baseHolders;
        }
        costumeRelease(slot->costumeHeld);
        costumeAcquire((s8)colorIndex);
        slot->costumeHeld = (s8)colorIndex;
        if (slot->costumeHeld == 0) {
            ++baseHolders;
        }
    }
    // The peer's own colours, or Mario as drawn (0: a ghost's pose, so never the local player's colours)
    recolor = 0;
    index = slot - &slots[0];
    if (index >= 0 && index < AP_GHOST_MAX_PEERS) {
        key[0] = peer->hatColor[0];
        key[1] = peer->hatColor[1];
        key[2] = peer->hatColor[2];
        key[3] = peer->pantsColor[0];
        key[4] = peer->pantsColor[1];
        key[5] = peer->pantsColor[2];
        key[6] = peer->colorFlags;
        if (buildColors(&peerColors[index], key)) {
            recolor = (s8)(PEER_COLORS + index);
        }
    }
    if (slot->forwardAllocated) {
        setPoseEmblem(slot->forwardPoseId, recolor);
    }
    if (slot->rearAllocated) {
        setPoseEmblem(slot->rearPoseId, recolor);
    }
    if (slot->effectsAllocated) {
        setPoseEmblem(slot->effectsPoseId, recolor);
    }
    if (slot->paperPoseId >= 0) {
        setPoseEmblem(slot->paperPoseId, recolor);
    }
}

static void releaseSlot(GhostSlot* slot) {
    s32 i;

    setPoseEmblem(slot->forwardPoseId, -1);
    setPoseEmblem(slot->rearPoseId, -1);
    setPoseEmblem(slot->effectsPoseId, -1);
    releaseBodyPoses(slot);
    slot->activePose = 0;
    slot->lastColorIndex = 0;
    if (slot->costumeHeld == 0) {
        --baseHolders;
    }
    costumeRelease(slot->costumeHeld);
    slot->costumeHeld = -1;
    slot->lastPaperAnim[0] = '\0';

    if (slot->paperPoseId >= 0) {
        releaseGhostPaper(slot->paperPoseId);
        slot->paperPoseId = -1;
    }
    slot->lastPaperAgb[0] = '\0';

    slot->renderInitialized = FALSE;

    slot->hitFramesRemaining = 0;

    slot->sfxSeqInitialized = FALSE;
    slot->lastConsumedSfxSeq = 0;
    slot->sfxReplayCooldown = 0;
    slot->paperRetryCooldown = 0;
    slot->sfxQueueHead = 0;
    slot->sfxQueueCount = 0;
    slot->lastMapName[0] = '\0';

    stopAllActiveLoops(slot);
    for (i = 0; i < BLOCKED_SFX_PER_SLOT; i++) {
        slot->blockedSfx[i] = 0;
    }
}

/** Frees all ghost poses (their smart-heap data) and resets the bookkeeping. From animPoseAutoRelease before the
 *  game's group pass, while the pose ids are still valid: they are freed exactly once (the game's pass then skips
 *  them), where only forgetting them leaked the ones its pass didn't cover. */
static void releaseAllGhostPoses(void) {
    s32 i;

    for (i = 0; i < AP_GHOST_MAX_PEERS; i++) {
        GhostSlot* slot = &slots[i];
        if (slot->forwardAllocated) {
            animPoseRelease(slot->forwardPoseId);
        }
        if (slot->rearAllocated) {
            animPoseRelease(slot->rearPoseId);
        }
        if (slot->effectsAllocated) {
            animPoseRelease(slot->effectsPoseId);
        }
        if (slot->paperPoseId >= 0) {
            releaseGhostPaper(slot->paperPoseId);
        }
        setPoseEmblem(slot->forwardPoseId, -1);
        setPoseEmblem(slot->rearPoseId, -1);
        setPoseEmblem(slot->effectsPoseId, -1);
        if (slot->costumeHeld == 0) {
            --baseHolders;
        }
        slot->forwardAllocated = FALSE;
        slot->rearAllocated = FALSE;
        slot->effectsAllocated = FALSE;
        slot->forwardPoseId = -1;
        slot->lastAnimatedPose = -1;
        slot->animDirty = TRUE;
        slot->rearPoseId = -1;
        slot->effectsPoseId = -1;
        slot->paperPoseId = -1;
        slot->activePose = 0;
        slot->lastColorIndex = 0;
        costumeRelease(slot->costumeHeld);
        slot->costumeHeld = -1;
        slot->lastAnimForward[0] = '\0';
        slot->lastAnimRear[0] = '\0';
        slot->lastAnimEffects[0] = '\0';
        slot->lastPaperAnim[0] = '\0';
        slot->lastPaperAgb[0] = '\0';
        slot->paperRetryCooldown = 0;
        slot->renderInitialized = FALSE;
    }
}

static s8 pickPoseIndex(u32 flags2) {
    if (flags2 & FLAGS2_EFFECTS) {
        return 2;
    }
    if (flags2 & FLAGS2_REAR) {
        return 1;
    }
    return 0;
}

#define FAST_SPIN_THRESHOLD_DEG_PER_PUBLISH 90.0f
#define VELOCITY_FILTER_ALPHA 0.4f

static f32 wrapDeg(f32 a) {
    while (a >= 360.0f) {
        a -= 360.0f;
    }
    while (a < 0.0f) {
        a += 360.0f;
    }
    return a;
}

static f32 angAbsDiff(f32 a, f32 b) {
    f32 d = a - b;

    while (d > 180.0f) {
        d -= 360.0f;
    }
    while (d < -180.0f) {
        d += 360.0f;
    }
    return d < 0.0f ? -d : d;
}

/** The filtered angular velocity per publish of one axis, on a new snapshot (lastSeen: the previous target). */
static void updateSpinVel(f32 target, f32* lastSeen, f32* smoothedVel, u8* init) {
    f32 pubDelta;

    if (!*init) {
        *smoothedVel = 0.0f;
        *init = TRUE;
    } else {
        pubDelta = target - *lastSeen;
        while (pubDelta > 180.0f) {
            pubDelta -= 360.0f;
        }
        while (pubDelta < -180.0f) {
            pubDelta += 360.0f;
        }
        *smoothedVel = *smoothedVel * (1.0f - VELOCITY_FILTER_ALPHA) + pubDelta * VELOCITY_FILTER_ALPHA;
    }
    *lastSeen = target;
}

/** The signed angle from fromAng to toAng, the long way round when the spin hint (or a fast-spin velocity) says the
 *  source turned more than 180 degrees a publish. */
static f32 resolveAngularDelta(f32 fromAng, f32 toAng, s8 peerHint, f32 smoothedVel) {
    f32 diff = toAng - fromAng;
    s32 directionSign = 0;

    while (diff > 180.0f) {
        diff -= 360.0f;
    }
    while (diff < -180.0f) {
        diff += 360.0f;
    }

    if (peerHint > 0) {
        directionSign = 1;
    } else if (peerHint < 0) {
        directionSign = -1;
    } else if (smoothedVel > FAST_SPIN_THRESHOLD_DEG_PER_PUBLISH) {
        directionSign = 1;
    } else if (smoothedVel < -FAST_SPIN_THRESHOLD_DEG_PER_PUBLISH) {
        directionSign = -1;
    }

    if (directionSign > 0 && diff < 0.0f) {
        diff += 360.0f;
    } else if (directionSign < 0 && diff > 0.0f) {
        diff -= 360.0f;
    }
    return diff;
}

// Paper rigs that take no paper anim group (animPoseSetPaperAnimGroup's flag off)
static const char* const paperNoGroup[] = {
    "p_roll", "p_plane", "p_hune", "p_jyabara", "p_dokan_x", "p_dokan_y",
};
#define PAPER_NO_GROUP_COUNT ((s32)(sizeof(paperNoGroup) / sizeof(paperNoGroup[0])))

/** A peer's paper rig: loads, swaps or drops its paper pose. */
static void applyPeerPaper(const ApGhostPeer* peer, GhostSlot* slot) {
    const BOOL peerInPaper = peer->paperAgbName[0] != '\0' && peer->paperAnimName[0] != '\0';
    const BOOL slotInPaper = slot->paperPoseId >= 0;
    const BOOL agbChanged = memcmp(slot->lastPaperAgb, peer->paperAgbName, sizeof(peer->paperAgbName)) != 0;
    const BOOL animChanged = memcmp(slot->lastPaperAnim, peer->paperAnimName, sizeof(peer->paperAnimName)) != 0;
    BOOL paperGroup;
    s32 i;

    if (slotInPaper && !peerInPaper) {
        animPoseSetPaperAnimGroup(slot->forwardPoseId, NULL, FALSE);
        releaseGhostPaper(slot->paperPoseId);
        slot->paperPoseId = -1;
        slot->lastPaperAgb[0] = '\0';
        slot->lastPaperAnim[0] = '\0';
    } else if (peerInPaper && (!slotInPaper || agbChanged) && slot->paperRetryCooldown == 0) {
        if (slotInPaper) {
            animPoseSetPaperAnimGroup(slot->forwardPoseId, NULL, FALSE);
            releaseGhostPaper(slot->paperPoseId);
            slot->paperPoseId = -1;
        }

        paperGroup = TRUE;
        for (i = 0; i < PAPER_NO_GROUP_COUNT; i++) {
            if (strcmp(peer->paperAgbName, paperNoGroup[i]) == 0) {
                paperGroup = FALSE;
                break;
            }
        }
        slot->paperPoseId = animPaperPoseEntry(peer->paperAgbName, 2);

        if (slot->paperPoseId >= 0) {
            // The ghost's colours on its plane/boat too (never the local player's)
            setPoseEmblem(slot->paperPoseId, poseEmblem[slot->forwardPoseId & 0xFF]);
            animPoseSetPaperAnimGroup(slot->forwardPoseId, peer->paperAgbName, paperGroup);
            animPoseSetPaperAnim(slot->forwardPoseId, peer->paperAnimName, TRUE);
            memcpy(slot->lastPaperAgb, peer->paperAgbName, sizeof(peer->paperAgbName));
            memcpy(slot->lastPaperAnim, peer->paperAnimName, sizeof(peer->paperAnimName));
        } else {
            slot->paperRetryCooldown = PAPER_RETRY_FRAMES;
        }
    } else if (peerInPaper && slotInPaper && animChanged) {
        animPoseSetPaperAnim(slot->forwardPoseId, peer->paperAnimName, TRUE);
        memcpy(slot->lastPaperAnim, peer->paperAnimName, sizeof(peer->paperAnimName));
    }
}

/** The peer's new one-shot sounds, oldest first, into the slot's replay queue. */
static void queuePeerSfx(const ApGhostPeer* peer, GhostSlot* slot) {
    const s32 n = peer->sfxCount > AP_GHOST_SFX_EVENTS_PER_PEER ? AP_GHOST_SFX_EVENTS_PER_PEER : peer->sfxCount;
    s32 order[AP_GHOST_SFX_EVENTS_PER_PEER];
    s32 m;
    s32 i;
    s32 a;
    s32 b;
    s32 key;
    u8 kd;
    u8 oldest;
    u8 s;
    u8 d;
    u8 newest;
    s32 tail;

    if (!slot->sfxSeqInitialized) {
        // First sight (also after a map change: releaseSlot clears this): the cursor goes just before the oldest
        // event present, so every current event plays. Seeding to the newest dropped the first sound after every
        // room change; sfxEvents holds only the sender's latest publish, so replaying it is right.
        oldest = peer->sfxEvents[0].seq;
        for (i = 1; i < n; i++) {
            s = peer->sfxEvents[i].seq;
            d = (u8)(oldest - s);
            if (d != 0 && d < 128) {
                oldest = s;
            }
        }
        slot->lastConsumedSfxSeq = (u8)(oldest - 1);
        slot->sfxSeqInitialized = TRUE;
    }

    // The new events by ascending seq, consumed off the wire this frame. State-sync loops (in peer.activeLoops) are
    // the diff's; the rest, one-shots and anim-bound starts, go into the queue, which owns the replay timing
    m = 0;
    for (i = 0; i < n; i++) {
        d = (u8)(peer->sfxEvents[i].seq - slot->lastConsumedSfxSeq);
        if (d == 0 || d >= 128) {
            continue;
        }
        order[m++] = i;
    }
    for (a = 1; a < m; a++) {
        key = order[a];
        kd = (u8)(peer->sfxEvents[key].seq - slot->lastConsumedSfxSeq);
        b = a - 1;
        while (b >= 0 && (u8)(peer->sfxEvents[order[b]].seq - slot->lastConsumedSfxSeq) > kd) {
            order[b + 1] = order[b];
            --b;
        }
        order[b + 1] = key;
    }

    newest = slot->lastConsumedSfxSeq;
    for (i = 0; i < m; i++) {
        const ApGhostSfxEvent* ev = &peer->sfxEvents[order[i]];
        newest = ev->seq;

        if (loopPublished(peer, publishedLoops(peer), ev->sfxId)) {
            continue; // the state-sync diff owns this loop
        }
        // The loop path's whitelist: this id came off the wire and goes straight to psndSFXOn_3D, so a modified
        // client could otherwise make everyone play any sound, or an id outside the table
        if (!sfxIsAllowed(ev->sfxId)) {
            continue;
        }
        // Dropped on a full queue
        if (slot->sfxQueueCount < SFX_QUEUE_MAX) {
            tail = (slot->sfxQueueHead + slot->sfxQueueCount) % SFX_QUEUE_MAX;
            slot->sfxQueue[tail] = ev->sfxId;
            ++slot->sfxQueueCount;
        }
    }
    slot->lastConsumedSfxSeq = newest;
}

/** One queued sound of the peer, at most one a cooldown window. Anim-bound ids re-trigger (the previous instance
 *  stopped first, so a held channel can't refuse it) and are tracked for the janitor and the cap; others just
 *  play. */
static void replayPeerSfx(const ApGhostPeer* peer, GhostSlot* slot) {
    const u16 qid = slot->sfxQueue[slot->sfxQueueHead];
    ActiveLoop* old;
    ActiveLoop* e;
    s32 channel;

    slot->sfxQueueHead = (u8)((slot->sfxQueueHead + 1) % SFX_QUEUE_MAX);
    --slot->sfxQueueCount;

    inReceiverReplay = TRUE;
    if (isAnimBoundLoop(qid)) {
        if (!isBlockedSfx(slot, qid)) {
            old = findActiveLoop(slot, qid);
            if (old != NULL) {
                clearActiveLoop(old);
            }
            channel = psndSFXOn_3D((const char*)(u32)qid, (Vec*)&peer->position);
            if (channel != -1) {
                e = findFreeActiveLoop(slot);
                if (e != NULL) {
                    startActiveLoop(e, peer, qid, channel, TRUE);
                } else {
                    psndSFXOff(channel); // table full: no orphan
                }
            }
        }
    } else {
        psndSFXOn_3D((const char*)(u32)qid, (Vec*)&peer->position);
    }
    inReceiverReplay = FALSE;
    slot->sfxReplayCooldown = SFX_REPLAY_SPACING;
}

static void applyPeerToSlot(const ApGhostPeer* peer, GhostSlot* slot) {
    s8 poseIdx;
    s32 poseId;
    char* cache;
    BOOL canDrive;
    GXColor tint;

    // Only peers on this map get poses, paper and sounds: off-map peers (everyone else on the multiworld) allocated
    // Mario models and re-fired animPaperPoseEntry every frame for rigs never drawn, a per-frame smart-heap leak
    if (!peerOnLocalMap(peer)) {
        releaseSlot(slot);
        return;
    }

    ensurePosesAllocated(slot, peer->colorIndex, peer);

    if (slot->sfxReplayCooldown > 0) {
        --slot->sfxReplayCooldown;
    }
    if (slot->paperRetryCooldown > 0) {
        --slot->paperRetryCooldown;
    }

    // The peer changed maps (or is first seen on one it was already on): the SFX cursor resets, so the first-sight
    // path below takes the events still in its ring as they are, without a chorus of arrival sounds while the slot
    // stays active
    if (memcmp(slot->lastMapName, peer->mapName, sizeof(peer->mapName)) != 0) {
        slot->sfxSeqInitialized = FALSE;
        slot->sfxQueueHead = 0;
        slot->sfxQueueCount = 0;
        stopAllActiveLoops(slot);
        memcpy(slot->lastMapName, peer->mapName, sizeof(peer->mapName));
    }

    poseIdx = pickPoseIndex(peer->flags2);
    poseId = -1;
    cache = NULL;
    canDrive = FALSE;

    switch (poseIdx) {
        case 0:
            if (slot->forwardAllocated) {
                poseId = slot->forwardPoseId;
                cache = slot->lastAnimForward;
                canDrive = TRUE;
                slot->activePose = 0;
            }
            break;
        case 1:
            if (slot->rearAllocated) {
                poseId = slot->rearPoseId;
                cache = slot->lastAnimRear;
                canDrive = TRUE;
                slot->activePose = 1;
            }
            break;
        case 2:
            if (slot->effectsAllocated) {
                poseId = slot->effectsPoseId;
                cache = slot->lastAnimEffects;
                canDrive = TRUE;
                slot->activePose = 2;
            }
            break;
    }

    if (!canDrive) {
        return;
    }

    tint.r = peer->r;
    tint.g = peer->g;
    tint.b = peer->b;
    tint.a = 255;
    animPoseSetMaterialEvtColor(poseId, tint);

    if (memcmp(cache, peer->animName, sizeof(peer->animName)) != 0) {
        slot->animDirty = TRUE; // its vertices must follow the new animation at once
        animPoseSetAnim(poseId, peer->animName, TRUE);
        memcpy(cache, peer->animName, sizeof(peer->animName));
    }

    if (slot->forwardAllocated) {
        applyPeerPaper(peer, slot);
    }

    if (peer->sfxCount > 0 && peerOnLocalMap(peer)) {
        queuePeerSfx(peer, slot);
    }

    if (slot->sfxReplayCooldown == 0 && slot->sfxQueueCount > 0 && peerOnLocalMap(peer)) {
        replayPeerSfx(peer, slot);
    }

    syncActiveLoopsFromState(peer, slot);

    runAnimBoundJanitor(peer, slot);
}

static BOOL hammerSwingFired;

/** The local hammer's swing (once, at its frame 10) against the ghosts here: the peer slot hit, else -1. */
static s32 checkPeerHammerHits(const ApGhostBlock* block) {
    MarioWork* me = marioGetPtr();
    CameraEntry* cam;
    f32 reachScale;
    f32 reach;
    f32 yaw;
    u8 selfTeamId;
    BOOL friendlyFire;
    f32 meY;
    s32 i;
    f32 dy;
    f32 absDy;
    NpcEntry fakeNpc;
    f32 peerWidth;
    f32 distance;

    if (me == NULL) {
        return -1;
    }

    // Hiders can't hammer. The swing counts as fired so the once-per-swing bookkeeping still advances
    if (ap_ghost_state != NULL && ap_ghost_state->selfGameRole == AP_GHOST_ROLE_HIDER) {
        hammerSwingFired = TRUE;
        return -1;
    }

    if (me->currMotionId != MARIO_MOTION_HAMMER) {
        hammerSwingFired = FALSE;
        return -1;
    }
    if (me->multiTimer != 10) { // the swing's frame
        return -1;
    }
    if (hammerSwingFired) {
        return -1;
    }

    reachScale = *(volatile f32*)&ap_ghost_state->hitReachScale;
    if (!(reachScale > 0.0f)) {
        reachScale = DEFAULT_HIT_REACH_SCALE;
    }
    reach = reachScale * me->wPlayerCollisionBox.x;

    cam = camGetPtr(CAMERA_3D);
    if (cam == NULL) {
        return -1;
    }
    yaw = reviseAngle(me->displayDirection - 90.0f + cam->viewYaw);

    selfTeamId = *(volatile u8*)&ap_ghost_state->selfTeamId;
    friendlyFire = *(volatile u8*)&ap_ghost_state->selfFriendlyFire != 0;

    meY = me->position.y;
    for (i = 0; i < AP_GHOST_MAX_PEERS; i++) {
        const ApGhostPeer* peer = &block->peers[i];
        if (!peer->active) {
            continue;
        }
        if (!peerOnLocalMap(peer)) {
            continue;
        }
        if (peer->hammerable != 0) {
            continue;
        }
        if (peer->teamId != AP_GHOST_TEAM_NONE && peer->teamId == selfTeamId && !friendlyFire) {
            continue;
        }

        dy = peer->position.y - meY;
        absDy = dy < 0.0f ? -dy : dy;
        if (absDy > DEFAULT_HIT_VERTICAL_TOLERANCE) {
            continue;
        }

        memset(&fakeNpc, 0, sizeof(fakeNpc));
        fakeNpc.position = peer->position;

        peerWidth = *(volatile f32*)&ap_ghost_state->hitPeerWidth;
        if (!(peerWidth > 0.0f)) {
            peerWidth = DEFAULT_HIT_PEER_WIDTH;
        }
        fakeNpc.width = peerWidth;
        fakeNpc.height = 60.0f;

        distance = 0.0f;
        if (_npcHitCheckHammerAllMotion(&fakeNpc, &distance, reach, yaw) != NULL) {
            hammerSwingFired = TRUE;
            return i;
        }
    }
    return -1;
}

/** Allocates the block (zeroed, with its magic, version and tunables) and the slots; installs the recolour. */
void ap_ghosts_Init(void) {
    ApState* s;
    s32 i;

    memset(poseEmblem, 0xFF, sizeof(poseEmblem));
    baseHolders = 0;
    ap_hook_animPoseRecolor = ghostRecolor;
    if (initialized) {
        return;
    }

    if (ap_ghost_state == NULL) {
        ap_ghost_state = __memAlloc(HEAP_DEFAULT, sizeof(ApGhostState));
    }
    if (ap_ghost_state == NULL) {
        // Not initialized: the update and the draws do nothing
        return;
    }

    memset(ap_ghost_state, 0, sizeof(ApGhostState));

    ap_ghost_state->peerBlock.magic = AP_GHOST_MAGIC;
    ap_ghost_state->peerBlock.version = AP_GHOST_VERSION;

    // The hit tunables (the client may change them)
    ap_ghost_state->hitReachScale = DEFAULT_HIT_REACH_SCALE;
    ap_ghost_state->hitPeerWidth = DEFAULT_HIT_PEER_WIDTH;
    strncpy(ap_ghost_state->hitPoseName, defaultHitPoseName, sizeof(ap_ghost_state->hitPoseName) - 1);

    // The renderer cap (the client may change it)
    ap_ghost_state->maxRenderedPeers = DEFAULT_MAX_RENDERED_PEERS;

    // No team, no friendly fire; the rest stays zero
    ap_ghost_state->selfTeamId = AP_GHOST_TEAM_NONE;
    ap_ghost_state->selfFriendlyFire = 0;

    s = ap_state();
    if (s != NULL && s->apSettings != NULL) {
        s->apSettings->ghostState = ap_ghost_state;
    }

    if (slots == NULL) {
        slots = __memAlloc(HEAP_DEFAULT, sizeof(GhostSlot) * AP_GHOST_MAX_PEERS);
    }
    if (slots == NULL) {
        return;
    }
    memset(slots, 0, sizeof(GhostSlot) * AP_GHOST_MAX_PEERS);
    // The rest is zero (FALSE, 0, empty) from the memset
    for (i = 0; i < AP_GHOST_MAX_PEERS; i++) {
        GhostSlot* slot = &slots[i];
        slot->forwardPoseId = -1;
        slot->rearPoseId = -1;
        slot->effectsPoseId = -1;
        slot->costumeHeld = -1;
        slot->lastAnimatedPose = -1;
        slot->animDirty = TRUE;
        slot->paperPoseId = -1;
        slot->interpFrames = INTERP_MIN_FRAMES;
    }

    initialized = TRUE;
}

void ap_ghosts_Shutdown(void) {
    s32 i;

    if (slots != NULL) {
        for (i = 0; i < AP_GHOST_MAX_PEERS; i++) {
            releaseSlot(&slots[i]);
        }
    }
    initialized = FALSE;
}

// The local game's looping-sound channels (only loops: one-shots end without a psndSFXOff, so their entries would
// never be freed and would fill the map)
#define LOCAL_CHANNEL_MAP_SIZE 64
typedef struct LocalChannelEntry {
    s32 channel;
    u16 sfxId;
    u8 inUse;
} LocalChannelEntry;
static LocalChannelEntry localChannelMap[LOCAL_CHANNEL_MAP_SIZE];

static void recordLocalChannel(s32 channel, u16 sfxId) {
    s32 i;

    if (channel == -1) {
        return;
    }
    // An entry of the channel first (channel reuse)
    for (i = 0; i < LOCAL_CHANNEL_MAP_SIZE; i++) {
        LocalChannelEntry* e = &localChannelMap[i];
        if (e->inUse && e->channel == channel) {
            e->sfxId = sfxId;
            return;
        }
    }
    for (i = 0; i < LOCAL_CHANNEL_MAP_SIZE; i++) {
        LocalChannelEntry* e = &localChannelMap[i];
        if (!e->inUse) {
            e->channel = channel;
            e->sfxId = sfxId;
            e->inUse = TRUE;
            return;
        }
    }
}

static u16 removeLocalChannel(s32 channel) {
    s32 i;
    u16 sfxId;

    if (channel == -1) {
        return 0;
    }
    for (i = 0; i < LOCAL_CHANNEL_MAP_SIZE; i++) {
        LocalChannelEntry* e = &localChannelMap[i];
        if (e->inUse && e->channel == channel) {
            sfxId = e->sfxId;
            e->inUse = FALSE;
            e->channel = 0;
            e->sfxId = 0;
            return sfxId;
        }
    }
    return 0;
}

static void clearLocalChannels(void) {
    s32 i;

    for (i = 0; i < LOCAL_CHANNEL_MAP_SIZE; i++) {
        localChannelMap[i].inUse = FALSE;
        localChannelMap[i].channel = 0;
        localChannelMap[i].sfxId = 0;
    }
}

/** The local loops to publish. A loop stays published until its psndSFXOff drops the channel, with the receivers'
 *  motion janitor as a backup. No psndSFXChk gate: plane and boat hold one handle for the whole mode, and over a long
 *  glide the engine recycles that slot, so the check said "stopped" while the loop still played. */
static s32 sampleActiveLoops(u16* out, s32 maxOut) {
    s32 count = 0;
    s32 i;

    for (i = 0; i < LOCAL_CHANNEL_MAP_SIZE; i++) {
        const LocalChannelEntry* e = &localChannelMap[i];
        if (count >= maxOut) {
            break;
        }
        if (e->inUse && e->sfxId != 0 && isLoopSfx(e->sfxId)) {
            out[count++] = e->sfxId;
        }
    }
    return count;
}

static BOOL pushSfxRingEvent(u16 sfxId, u8 flags) {
    volatile u8* headPtr = &ap_ghost_state->sfxRingHead;
    volatile u8* tailPtr = &ap_ghost_state->sfxRingTail;
    volatile u8* seqPtr = &ap_ghost_state->sfxRingSeq;
    volatile ApGhostSfxEvent* ring = ap_ghost_state->sfxRingEvents;
    const u8 head = *headPtr;
    const u8 tail = *tailPtr;
    const u8 nextHead = (u8)((head + 1) % AP_GHOST_SFX_RING_CAPACITY);
    u8 newSeq;

    if (nextHead == tail) {
        return FALSE;
    }
    newSeq = (u8)(*seqPtr + 1);
    *seqPtr = newSeq;
    ring[head].sfxId = sfxId;
    ring[head].seq = newSeq;
    ring[head].flags = flags;
    *headPtr = nextHead;
    return TRUE;
}

// Our half of the input lock, released on every exit path: a return that skipped the unfreeze left the player
// unable to move
static BOOL ourLockApplied;

static void releaseOurInputLock(void) {
    if (!ourLockApplied) {
        return;
    }
    if (marioChkKey() == 0) {
        marioKeyOn();
    }
    ourLockApplied = FALSE;
}

// ap_ghosts_UpdateAll's edge detection
static char lastMapName[16];
static u8 lastFrozenSeq;
static s32 framesSinceSeqChange;
static u8 lastTeleportSeq;
static u8 lastDebugSfxSeq;

/** A map change of ours: every slot goes, and the loop channels the transition tore down without a psndSFXOff (a
 *  stale roll 0x17B would keep publishing). */
static void checkLocalMapChange(void) {
    s32 i;

    if (gp == NULL) {
        return;
    }
    if (memcmp(lastMapName, gp->currentMapName, sizeof(lastMapName)) != 0) {
        for (i = 0; i < AP_GHOST_MAX_PEERS; i++) {
            releaseSlot(&slots[i]);
        }
        clearLocalChannels();
        memcpy(lastMapName, gp->currentMapName, sizeof(lastMapName));
    }
}

/** The host's input freeze (selfFrozen: hiders in the countdown, a caught player), kept apart from the hit lock so
 *  releasing it doesn't hand back control the hammer lock still holds. */
static void updateFreeze(void) {
    const u8 frozenSeq = ap_ghost_state->selfFrozenSeq;
    BOOL clientAlive;
    BOOL wantFrozen;
    BOOL inputFree;

    // Dead-man's switch: a freeze may last the whole hide phase, so it can't time out; the client re-arms it every
    // tick and the lock drops once it stops. A client that never touches the counter (an older build) is honoured
    // indefinitely.
    if (frozenSeq != lastFrozenSeq) {
        lastFrozenSeq = frozenSeq;
        framesSinceSeqChange = 0;
    } else if (framesSinceSeqChange < FREEZE_WATCHDOG_FRAMES) {
        ++framesSinceSeqChange;
    }
    clientAlive = frozenSeq == 0 || framesSinceSeqChange < FREEZE_WATCHDOG_FRAMES;

    wantFrozen = ap_ghost_state->selfFrozen != 0 && clientAlive;
    inputFree = marioChkKey() != 0;

    if (wantFrozen) {
        if (inputFree) {
            marioKeyOff();
            ourLockApplied = TRUE;
        }
    } else {
        releaseOurInputLock();
    }
}

/** The host's forced map change (pendingTeleportSeq): on the sequence byte, so the same destination can be sent
 *  twice (how everyone is gathered at a round's start). */
static void updateTeleport(void) {
    const u8 curSeq = ap_ghost_state->pendingTeleportSeq;
    const char* bero;

    if (curSeq != lastTeleportSeq && ap_ghost_state->pendingTeleportMap[0] != '\0') {
        bero = ap_ghost_state->pendingTeleportBero[0] != '\0' ? ap_ghost_state->pendingTeleportBero : NULL;
        lastTeleportSeq = curSeq;
        marioChgMot(MARIO_MOTION_STAY);
        seqSetSeq(SEQ_MAP_CHANGE, ap_ghost_state->pendingTeleportMap, bero);
    }
}

/** /hns play_sfx: plays debugSfxId when debugSfxSeq changes. OWR.cpp's sound hook sees it like any other sound
 *  (ap_ghosts_OnLocalSfxFired), so this also tests whether an id is whitelisted. */
static void updateDebugSfx(void) {
    const u8 curSeq = ap_ghost_state->debugSfxSeq;
    s32 sfxId;
    MarioWork* me;

    if (curSeq == lastDebugSfxSeq) {
        return;
    }
    lastDebugSfxSeq = curSeq;
    sfxId = (s32)ap_ghost_state->debugSfxId;
    if (sfxId > 0) {
        if (ap_ghost_state->debugSfxFlags & 0x01) {
            me = marioGetPtr();
            if (me != NULL) {
                psndSFXOn_3D((const char*)sfxId, &me->position);
            } else {
                psndSFXOn((const char*)sfxId);
            }
        } else {
            psndSFXOn((const char*)sfxId);
        }
    }
}

/** A slot's drawn pose: the first snapshot as it is, then segments between snapshots (see INTERP_*). */
static void updateRenderPose(const ApGhostPeer* peer, GhostSlot* slot) {
    f32 dpx;
    f32 dpy;
    f32 dpz;
    BOOL posMoved;
    BOOL rotMoved;
    BOOL timerMoved;
    f32 measured;
    f32 param;

    if (!slot->renderInitialized) {
        slot->renderX = peer->position.x;
        slot->renderY = peer->position.y;
        slot->renderZ = peer->position.z;
        slot->renderRotY = peer->rotationY;
        slot->renderRotX = peer->rotationX;
        slot->renderRotZ = peer->rotationZ;
        slot->renderPivotX = peer->rotPivotX;
        slot->renderPivotY = peer->rotPivotY;
        slot->renderPivotZ = peer->rotPivotZ;

        slot->segStartX = slot->segTargetX = peer->position.x;
        slot->segStartY = slot->segTargetY = peer->position.y;
        slot->segStartZ = slot->segTargetZ = peer->position.z;
        slot->segStartPivotX = slot->segTargetPivotX = peer->rotPivotX;
        slot->segStartPivotY = slot->segTargetPivotY = peer->rotPivotY;
        slot->segStartPivotZ = slot->segTargetPivotZ = peer->rotPivotZ;
        slot->segStartRotY = peer->rotationY;
        slot->segStartRotX = peer->rotationX;
        slot->segStartRotZ = peer->rotationZ;
        slot->segDeltaRotY = 0.0f;
        slot->segDeltaRotX = 0.0f;
        slot->segDeltaRotZ = 0.0f;
        slot->interpFrames = INTERP_MIN_FRAMES;
        slot->interpFramesSince = 0;
        slot->lastMotionTimer = peer->motionTimer;

        slot->lastSeenRotY = peer->rotationY;
        slot->lastSeenRotX = peer->rotationX;
        slot->lastSeenRotZ = peer->rotationZ;
        slot->velRotY = 0.0f;
        slot->velRotX = 0.0f;
        slot->velRotZ = 0.0f;
        slot->spinTrackingInitY = FALSE;
        slot->spinTrackingInitX = FALSE;
        slot->spinTrackingInitZ = FALSE;

        slot->renderInitialized = TRUE;
        return;
    }

    dpx = peer->position.x - slot->segTargetX;
    dpy = peer->position.y - slot->segTargetY;
    dpz = peer->position.z - slot->segTargetZ;
    posMoved = (dpx * dpx + dpy * dpy + dpz * dpz) > ARRIVAL_POS_EPS2;
    rotMoved = angAbsDiff(peer->rotationY, slot->lastSeenRotY) > ARRIVAL_ROT_EPS ||
               angAbsDiff(peer->rotationX, slot->lastSeenRotX) > ARRIVAL_ROT_EPS ||
               angAbsDiff(peer->rotationZ, slot->lastSeenRotZ) > ARRIVAL_ROT_EPS;
    timerMoved = peer->motionTimer != slot->lastMotionTimer;
    slot->lastMotionTimer = peer->motionTimer;

    if (posMoved || rotMoved || timerMoved) {
        updateSpinVel(peer->rotationY, &slot->lastSeenRotY, &slot->velRotY, &slot->spinTrackingInitY);
        updateSpinVel(peer->rotationX, &slot->lastSeenRotX, &slot->velRotX, &slot->spinTrackingInitX);
        updateSpinVel(peer->rotationZ, &slot->lastSeenRotZ, &slot->velRotZ, &slot->spinTrackingInitZ);

        measured = (f32)slot->interpFramesSince;
        if (measured < INTERP_MIN_FRAMES) {
            measured = INTERP_MIN_FRAMES;
        }
        if (measured > INTERP_MAX_FRAMES) {
            measured = INTERP_MAX_FRAMES;
        }
        slot->interpFrames = measured;
        slot->interpFramesSince = 0;

        slot->segStartX = slot->renderX;
        slot->segTargetX = peer->position.x;
        slot->segStartY = slot->renderY;
        slot->segTargetY = peer->position.y;
        slot->segStartZ = slot->renderZ;
        slot->segTargetZ = peer->position.z;

        slot->segStartPivotX = slot->renderPivotX;
        slot->segTargetPivotX = peer->rotPivotX;
        slot->segStartPivotY = slot->renderPivotY;
        slot->segTargetPivotY = peer->rotPivotY;
        slot->segStartPivotZ = slot->renderPivotZ;
        slot->segTargetPivotZ = peer->rotPivotZ;

        slot->segStartRotY = slot->renderRotY;
        slot->segStartRotX = slot->renderRotX;
        slot->segStartRotZ = slot->renderRotZ;
        slot->segDeltaRotY = resolveAngularDelta(slot->renderRotY, peer->rotationY, peer->spinDirHintY, slot->velRotY);
        slot->segDeltaRotX = resolveAngularDelta(slot->renderRotX, peer->rotationX, peer->spinDirHintX, slot->velRotX);
        slot->segDeltaRotZ = resolveAngularDelta(slot->renderRotZ, peer->rotationZ, peer->spinDirHintZ, slot->velRotZ);
    }

    slot->interpFramesSince++;

    if ((f32)slot->interpFramesSince > slot->interpFrames * INTERP_STARVE_RESET) {
        param = 1.0f;
    } else {
        param = (f32)slot->interpFramesSince / slot->interpFrames;
        if (param > INTERP_EXTRAP_CAP) {
            param = INTERP_EXTRAP_CAP;
        }
    }
    if (param < 0.0f) {
        param = 0.0f;
    }

    slot->renderX = slot->segStartX + (slot->segTargetX - slot->segStartX) * param;
    slot->renderY = slot->segStartY + (slot->segTargetY - slot->segStartY) * param;
    slot->renderZ = slot->segStartZ + (slot->segTargetZ - slot->segStartZ) * param;

    slot->renderPivotX = slot->segStartPivotX + (slot->segTargetPivotX - slot->segStartPivotX) * param;
    slot->renderPivotY = slot->segStartPivotY + (slot->segTargetPivotY - slot->segStartPivotY) * param;
    slot->renderPivotZ = slot->segStartPivotZ + (slot->segTargetPivotZ - slot->segStartPivotZ) * param;

    slot->renderRotY = wrapDeg(slot->segStartRotY + slot->segDeltaRotY * param);
    slot->renderRotX = wrapDeg(slot->segStartRotX + slot->segDeltaRotX * param);
    slot->renderRotZ = wrapDeg(slot->segStartRotZ + slot->segDeltaRotZ * param);
}

/** The ghosts' poses take the local Mario's material and light flags. */
static void copyMarioMaterialFlags(s32 poseId, u32 matFlag, u32 litFlag) {
    animPoseSetMaterialFlagOn(poseId, matFlag);
    animPoseSetMaterialFlagOff(poseId, ~matFlag);
    animPoseSetMaterialLightFlagOn(poseId, litFlag);
    animPoseSetMaterialLightFlagOff(poseId, ~litFlag);
}

/** The local paper rig's name for the client (selfPaperAgbName), empty for none. */
static void publishSelfPaper(MarioWork* mp) {
    char* selfPaperAgb = ap_ghost_state->selfPaperAgbName;
    const char* shortName = NULL;
    s32 i;
    char c;

    for (i = 0; i < AP_GHOST_SELF_PAPER_AGB_LEN; i++) {
        selfPaperAgb[i] = '\0';
    }
    if (mp->paperPoseId < 0) {
        return;
    }
    switch (mp->currMotionId) {
        case MARIO_MOTION_HAMMER_2:
            shortName = "p_kaiten_h";
            break;
        case MARIO_MOTION_JABARA:
            shortName = "p_jyabara";
            break;
        case MARIO_MOTION_SLIT:
            shortName = "p_slit";
            break;
        case MARIO_MOTION_ROLL:
            shortName = "p_roll";
            break;
        case MARIO_MOTION_PLANE:
            // Mario's plane, whatever the emblem: a ghost is drawn in its player's yaml colours
            shortName = paper_plane[0];
            break;
        case MARIO_MOTION_SHIP:
            // Mario's boat, whatever the emblem
            shortName = paper_ship[0];
            break;
        case MARIO_MOTION_VIVIAN:
            // Veil (hiding in the shadow): party_vivian's paper rig; without it receivers drew the M_B_3 body pose
            // without the shadow
            shortName = "p_bibi";
            break;
        case MARIO_MOTION_DOKAN:
            shortName = mp->dokanType == 1 || mp->dokanType == 3 ? "p_dokan_y" : "p_dokan_x";
            break;
        default:
            break;
    }
    if (shortName != NULL) {
        for (i = 0; i < AP_GHOST_SELF_PAPER_AGB_LEN - 1; i++) {
            c = shortName[i];
            selfPaperAgb[i] = c;
            if (c == '\0') {
                break;
            }
        }
    }
}

/** A hammer hit the client reports on us (pendingHit): queued, then the stagger once input is enabled. */
static void updateIncomingHit(void) {
    volatile u32* pending = &ap_ghost_state->pendingHit;
    const u32 raw = *pending;
    MarioWork* me;

    if (raw != 0) {
        if ((u8)(raw >> 24) == AP_GHOST_HIT_HAMMER && hitGraceRemaining == 0 && !hitQueued) {
            hitQueued = TRUE;
            hitQueuedTimeout = HIT_QUEUE_TIMEOUT_FRAMES;
            hitGraceRemaining = HIT_GRACE_FRAMES;
        }
        *pending = 0;
    }

    if (hitQueued) {
        if (hitQueuedTimeout > 0) {
            --hitQueuedTimeout;
        }
        // Applied as soon as input is enabled (no cutscene or engine lock), whatever the motion: the stagger stops
        // it (a held hammer swing too)
        if (hitQueuedTimeout == 0) {
            // Never became ready: dropped
            hitQueued = FALSE;
        } else if (marioChkKey() != 0 && !hitLockApplied) {
            me = marioGetPtr();
            if (me != NULL && ap_ghost_state != NULL) {
                // The spin hammer's charge loop: mot_hammer2 keeps its sound in its work and stops it on its own
                // exit, which the forced motion below skips (-1 = none)
                if (me->mot.hammer2.sfxId != (u32)-1) {
                    psndSFXOff((s32)me->mot.hammer2.sfxId);
                    me->mot.hammer2.sfxId = (u32)-1;
                }

                // Stops the running motion, so it stops overwriting the pose; marioPaperOff drops the hammer's
                // paper rig. Not marioChgPaper(NULL): that clears paperAnimName, which mot_hammer2 compares on the
                // next swing and faults; the game's own hammer exit is marioPaperOff + marioChgPose too
                marioChgMot(MARIO_MOTION_STAY);
                marioPaperOff();

                // The damage grunt (mot_damage's): the sound hook rings it to every other peer
                psndSFXOn((const char*)0x0BA);

                // Input lock for the stagger (released below). Without evt_mario_set_pose's letterbox suppression:
                // it broke shadow drawing elsewhere
                marioKeyOff();
                hitLockApplied = TRUE;
                hitLockRemaining = HIT_LOCK_DURATION_FRAMES;

                // M_N_7 a few frames later: the same frame as marioChgMot it loses to mot_stay's entry, which sets
                // the body pose and takes the pose change
                hitPosePending = TRUE;
                hitPoseDelay = 3;
            }
            hitQueued = FALSE;
        }
    }

    // The stagger once the stay motion has settled, as evt_mario_set_pose does for a pose outside a_mario_group:
    // M_N_7 is e_mario's (the effects pose), so it needs the event-pose route
    if (hitPosePending) {
        if (--hitPoseDelay <= 0) {
            me = marioGetPtr();
            if (me != NULL && ap_ghost_state != NULL) {
                me->animName = ap_ghost_state->hitPoseName;
                me->trigFlags |= MARIO_TRIG_FLAG_CHG_ANIM;
                me->dispFlags |= MARIO_DISP_FLAG_EVT_POSE;
            }
            hitPosePending = FALSE;
        }
    }

    if (hitLockRemaining > 0) {
        --hitLockRemaining;
        if (hitLockRemaining == 0 && hitLockApplied) {
            if (marioChkKey() == 0) {
                marioKeyOn();
            }
            hitLockApplied = FALSE;
        }
    }

    if (hitGraceRemaining > 0) {
        --hitGraceRemaining;
    }
    *(volatile u8*)&ap_ghost_state->hitGrace = hitGraceRemaining > 0 ? 1 : 0;
}

static void updateAll(void) {
    const ApGhostBlock* block;
    s32 i;
    s32 every;
    s32 activePoseId;
    MarioWork* mp;
    u32 marioMatFlag;
    u32 marioLitFlag;
    volatile u16* outLoops;
    u16 buf[AP_GHOST_LOOPS_PER_PEER];
    s32 n;
    s32 hitSlot;
    volatile u32* outbound;

    if (!initialized) {
        return;
    }

    block = getValidBlock();
    if (block == NULL) {
        // The client is gone or the block torn down: nobody is left to clear selfFrozen, so the lock goes first
        releaseOurInputLock();
        for (i = 0; i < AP_GHOST_MAX_PEERS; i++) {
            releaseSlot(&slots[i]);
        }
        return;
    }

    checkLocalMapChange();
    updateFreeze();
    updateTeleport();
    updateDebugSfx();

    // Staggered animation: last frame's drawn-ghost count picks the rate; this frame's is counted below
    ++ghostFrame;
    drawnGhostsLast = drawnGhostsNow;
    drawnGhostsNow = 0;
    for (i = 0; i < AP_GHOST_MAX_PEERS; i++) {
        const ApGhostPeer* peer = &block->peers[i];
        GhostSlot* slot = &slots[i];

        if (!peer->active) {
            releaseSlot(slot);
            continue;
        }

        applyPeerToSlot(peer, slot);
        updateRenderPose(peer, slot);

        if (peerOnLocalMap(peer)) {
            activePoseId = -1;
            if (slot->activePose == 2 && slot->effectsAllocated) {
                activePoseId = slot->effectsPoseId;
            } else if (slot->activePose == 1 && slot->rearAllocated) {
                activePoseId = slot->rearPoseId;
            } else if (slot->forwardAllocated) {
                activePoseId = slot->forwardPoseId;
            }
            // Staggered animation: animPoseMain (keyframes and the model's vertices on the CPU, ~0.39 ms a ghost)
            // runs every frame up to 8 drawn ghosts, every 2nd up to 16, every 3rd above (24 every frame was 18.5 ms
            // of a 16.7 ms frame). Animation time is the clock's, so a skipped frame only holds the pose a frame
            // longer. A new animation or a newly active pose runs at once
            if (activePoseId >= 0) {
                every = drawnGhostsLast <= 8 ? 1 : drawnGhostsLast <= 16 ? 2 : 3;
                if (slot->animDirty || slot->lastAnimatedPose != activePoseId ||
                    (ghostFrame + (u32)i) % (u32)every == 0) {
                    animPoseMain(activePoseId);
                    slot->lastAnimatedPose = activePoseId;
                    slot->animDirty = FALSE;
                }
                ++drawnGhostsNow;
            }

            if (peer->paperLocalTime != -1.0f) {
                // The motion's local time pins the body pose (mot_jabara M_W_6, mot_hammer2 P_H_1A) or the paper
                // pose (party_vivian's N_marioForceVivianAnime): both are pinned, so the publisher needn't say which
                if (activePoseId >= 0) {
                    animPoseSetLocalTime(activePoseId, peer->paperLocalTime);
                }
                if (slot->paperPoseId >= 0) {
                    animPoseSetLocalTime(slot->paperPoseId, peer->paperLocalTime);
                }
            }
        }
    }

    mp = marioGetPtr();
    if (mp != NULL) {
        marioMatFlag = animPoseGetMaterialFlag(mp->paperAnimGroupId[0]);
        marioLitFlag = animPoseGetMaterialLightFlag(mp->paperAnimGroupId[0]);

        for (i = 0; i < AP_GHOST_MAX_PEERS; i++) {
            GhostSlot* slot = &slots[i];
            if (slot->forwardAllocated) {
                copyMarioMaterialFlags(slot->forwardPoseId, marioMatFlag, marioLitFlag);
            }
            if (slot->rearAllocated) {
                copyMarioMaterialFlags(slot->rearPoseId, marioMatFlag, marioLitFlag);
            }
            if (slot->effectsAllocated) {
                copyMarioMaterialFlags(slot->effectsPoseId, marioMatFlag, marioLitFlag);
            }
        }

        publishSelfPaper(mp);

        outLoops = ap_ghost_state->selfActiveLoops;
        memset(buf, 0, sizeof(buf));
        n = sampleActiveLoops(buf, AP_GHOST_LOOPS_PER_PEER);
        for (i = 0; i < AP_GHOST_LOOPS_PER_PEER; i++) {
            outLoops[i] = buf[i];
        }
        *(volatile u8*)&ap_ghost_state->selfActiveLoopCount = (u8)n;
    }

    updateIncomingHit();

    hitSlot = checkPeerHammerHits(block);
    if (hitSlot >= 0) {
        outbound = &ap_ghost_state->outboundHit;
        if (*outbound == 0) {
            *outbound = ((u32)AP_GHOST_HIT_HAMMER << 24) | ((u32)(u8)hitSlot << 16);
        }
    }
}

/** Per frame (the mod's update): the peers' poses, sounds and hits, and the local player's state for the client. */
void ap_ghosts_UpdateAll(void) {
    const u32 t = OSGetTick();

    ap_ghost_prof[3] = ap_ghost_prof[5];
    ap_ghost_prof[4] = ap_ghost_prof[6];
    ap_ghost_prof[5] = 0;
    ap_ghost_prof[6] = 0;
    ap_ghost_prof[7] = ap_ghost_prof[7] + 1;
    updateAll();
    ap_ghost_prof[0] = OSGetTick() - t;
}

#define DEG_TO_RAD 0.01745329252f

static f32 wrapDeg360(f32 a) {
    while (a < 0.0f) {
        a += 360.0f;
    }
    while (a >= 360.0f) {
        a -= 360.0f;
    }
    return a;
}

static void drawAll(void) {
    const ApGhostBlock* block;
    s32 i;
    s32 poseId;
    Mtx matA;
    Mtx matStep;
    f32 sx;
    f32 sy;
    f32 sz;
    f32 ang;
    BOOL pivotActive;

    if (!initialized) {
        return;
    }
    block = getValidBlock();
    if (block == NULL) {
        return;
    }

    for (i = 0; i < AP_GHOST_MAX_PEERS; i++) {
        const ApGhostPeer* peer = &block->peers[i];
        const GhostSlot* slot = &slots[i];

        if (!peer->active) {
            continue;
        }
        if (!peerOnLocalMap(peer)) {
            continue;
        }

        if (slot->activePose == 2) {
            if (!slot->effectsAllocated) {
                continue;
            }
            poseId = slot->effectsPoseId;
        } else if (slot->activePose == 1) {
            if (!slot->rearAllocated) {
                continue;
            }
            poseId = slot->rearPoseId;
        } else {
            if (!slot->forwardAllocated) {
                continue;
            }
            poseId = slot->forwardPoseId;
        }

        sx = peer->scaleX;
        sy = peer->scaleY;
        sz = peer->scaleZ;
        if (sx == 0.0f && sy == 0.0f && sz == 0.0f) {
            sx = sy = sz = 1.0f;
        }
        PSMTXScale(matA, sx * GHOST_SCALE, sy * GHOST_SCALE, sz * GHOST_SCALE);

        // Facing away (flags2 0x8 clear): mirrored in z; the spring jump by its pitch
        if (!(peer->flags2 & 0x8) && peer->motionId == MARIO_MOTION_JABARA) {
            ang = wrapDeg360(slot->renderRotX);
            if (ang >= 90.0f && ang <= 270.0f) {
                PSMTXScale(matStep, 1.0f, 1.0f, -1.0f);
                PSMTXConcat(matStep, matA, matA);
            }
        }
        if (!(peer->flags2 & 0x8)) {
            ang = wrapDeg360(slot->renderRotY);
            if (ang > 90.0f && ang <= 270.0f) {
                PSMTXScale(matStep, 1.0f, 1.0f, -1.0f);
                PSMTXConcat(matStep, matA, matA);
            }
        }

        pivotActive = slot->renderPivotX != 0.0f || slot->renderPivotY != 0.0f || slot->renderPivotZ != 0.0f;
        if (pivotActive) {
            PSMTXTrans(matStep, -slot->renderPivotX, -slot->renderPivotY, -slot->renderPivotZ);
            PSMTXConcat(matStep, matA, matA);
        }

        if (slot->renderRotZ != 0.0f) {
            PSMTXRotRad(matStep, 'z', slot->renderRotZ * DEG_TO_RAD);
            PSMTXConcat(matStep, matA, matA);
        }

        if (slot->renderRotX != 0.0f) {
            PSMTXRotRad(matStep, 'x', slot->renderRotX * DEG_TO_RAD);
            PSMTXConcat(matStep, matA, matA);
        }

        PSMTXRotRad(matStep, 'y', wrapDeg360(slot->renderRotY - peer->cameraAngle) * DEG_TO_RAD);
        PSMTXConcat(matStep, matA, matA);

        if (pivotActive) {
            PSMTXTrans(matStep, slot->renderPivotX, slot->renderPivotY, slot->renderPivotZ);
            PSMTXConcat(matStep, matA, matA);
        }

        if (peer->stretchY != 1.0f && peer->stretchY != 0.0f) {
            PSMTXScale(matStep, 1.0f, peer->stretchY, 1.0f);
            PSMTXConcat(matStep, matA, matA);
        }

        PSMTXTrans(matStep, slot->renderX, slot->renderY, slot->renderZ);
        PSMTXConcat(matStep, matA, matA);

        animPoseDrawMtx(poseId, matA, 2, 0.0f, 1.0f);
        animPoseDrawMtx(poseId, matA, 1, 0.0f, 1.0f);
    }
}

/** dispEntry (CAMERA_3D): the ghosts' models. */
void ap_ghosts_DrawAll(CameraId cameraId, void* param) {
    const u32 t = OSGetTick();

    drawAll();
    ap_ghost_prof[1] = OSGetTick() - t;
}

/** A world point on screen (the name tags' coordinates), FALSE off screen. */
static BOOL nameTagScreenPos(CameraEntry* cam, const Vec* worldPos, f32* x, f32* y) {
    Vec camPos = {0.0f, 0.0f, 0.0f};
    Vec ndcPos = {0.0f, 0.0f, 0.0f};

    PSMTXMultVec(cam->view, worldPos, &camPos);
    PSMTX44MultVec(cam->projection, &camPos, &ndcPos);
    if (ndcPos.z < -1.5f || ndcPos.z > 1.5f) {
        return FALSE;
    }
    if (ndcPos.x < -1.5f || ndcPos.x > 1.5f || ndcPos.y < -1.5f || ndcPos.y > 1.5f) {
        return FALSE;
    }
    *x = ndcPos.x * NAME_TAG_SCREEN_SCALE_X;
    *y = ndcPos.y * NAME_TAG_SCREEN_SCALE_Y;
    return TRUE;
}

static void drawNameTag(f32 x, f32 y, const char* text, GXColor color) {
    const u16 textWidth = FontGetMessageWidth(text);

    x -= ((f32)textWidth * NAME_TAG_FONT_SCALE) * 0.5f;
    FontDrawColor(color);
    FontDrawString(x, y, text);
}

static void drawNameTagsAll(void) {
    const ApGhostBlock* block;
    CameraEntry* cam;
    u8 selfRole;
    s32 i;
    Vec worldPos;
    f32 screenX;
    f32 screenY;
    GXColor color;
    MarioWork* me;

    if (!initialized) {
        return;
    }
    block = getValidBlock();
    if (block == NULL) {
        return;
    }
    cam = camGetPtr(CAMERA_3D);
    if (cam == NULL) {
        return;
    }

    FontDrawStart();
    FontDrawEdge();
    FontDrawScale(NAME_TAG_FONT_SCALE);
    // The tags' text state (one TEV stage, no rainbow) never reads the vertex colour: skip working it out
    ap_font_no_vertex_color = TRUE;

    selfRole = ap_ghost_state != NULL ? ap_ghost_state->selfGameRole : AP_GHOST_ROLE_NONE;

    for (i = 0; i < AP_GHOST_MAX_PEERS; i++) {
        const ApGhostPeer* peer = &block->peers[i];
        const GhostSlot* slot = &slots[i];

        if (!peer->active) {
            continue;
        }
        if (!peerOnLocalMap(peer)) {
            continue;
        }
        if (peer->slotName[0] == '\0') {
            continue;
        }
        if (peer->showName != 0) {
            continue;
        }
        // Hide and seek: a hider sees no tags, a seeker only the other seekers' (outside a match the role is none)
        if (selfRole == AP_GHOST_ROLE_HIDER) {
            continue;
        }
        if (selfRole == AP_GHOST_ROLE_SEEKER && peer->gameRole != AP_GHOST_ROLE_SEEKER) {
            continue;
        }

        worldPos.x = slot->renderX;
        worldPos.y = slot->renderY + NAME_TAG_WORLD_Y_OFFSET;
        worldPos.z = slot->renderZ;
        if (!nameTagScreenPos(cam, &worldPos, &screenX, &screenY)) {
            continue;
        }
        color.r = peer->r;
        color.g = peer->g;
        color.b = peer->b;
        color.a = 0xFF;
        drawNameTag(screenX, screenY, peer->slotName, color);
    }

    // "Seeker" over the local Mario while seeking (the seeker peers' red). At position + dispOfs + dispOfs2, where
    // the client publishes us (0x8C/0x98/0xA4): the draw offset alone lagged a frame or two after a seqSetSeq
    // teleport, leaving the label at the spawn point
    if (selfRole == AP_GHOST_ROLE_SEEKER) {
        me = marioGetPtr();
        if (me != NULL) {
            worldPos.x = me->position.x + me->dispOfs.x + me->dispOfs2.x;
            worldPos.y = me->position.y + me->dispOfs.y + me->dispOfs2.y + NAME_TAG_WORLD_Y_OFFSET;
            worldPos.z = me->position.z + me->dispOfs.z + me->dispOfs2.z;
            if (nameTagScreenPos(cam, &worldPos, &screenX, &screenY)) {
                color.r = 0xFF;
                color.g = 0x40;
                color.b = 0x40;
                color.a = 0xFF;
                drawNameTag(screenX, screenY, "Seeker", color);
            }
        }
    }
}

/** dispEntry (CAMERA_DEBUG_3D): the ghosts' name tags. */
void ap_ghosts_DrawNameTagsAll(CameraId cameraId, void* param) {
    const u32 t = OSGetTick();

    drawNameTagsAll();
    ap_font_no_vertex_color = FALSE; // every exit of the tags' drawing (keep this wrapper when the profiling goes)
    ap_ghost_prof[2] = OSGetTick() - t;
}

#define LOBBY_HUD_ANCHOR_X 270.0f
#define LOBBY_HUD_ANCHOR_Y 220.0f
#define LOBBY_HUD_FONT_SCALE 0.5f
#define LOBBY_HUD_LINE_HEIGHT 22.0f

static const char* lobbyStatusLabel(u8 status) {
    switch (status) {
        case AP_LOBBY_STATUS_IDLE:
            return "Idle";
        case AP_LOBBY_STATUS_WAITING:
            return "Hide";
        case AP_LOBBY_STATUS_COUNTDOWN:
            return "Seek";
        case AP_LOBBY_STATUS_PLAYING:
            return "Round Over";
        case AP_LOBBY_STATUS_FINISHED:
            return "Match End";
        default:
            return "?";
    }
}

static const char* lobbyGameTypeLabel(u8 gameType) {
    switch (gameType) {
        case AP_GAME_TYPE_HIDE_AND_SEEK:
            return "Hide and Seek";
        default:
            return "";
    }
}

static f32 rightAlignX(const char* str, f32 screenX, f32 fontScale) {
    const u16 textWidth = FontGetMessageWidth(str);

    return screenX - (f32)textWidth * fontScale;
}

static void drawLobbyLine(const char* text, f32* y) {
    FontDrawString(rightAlignX(text, LOBBY_HUD_ANCHOR_X, LOBBY_HUD_FONT_SCALE), *y, text);
    *y -= LOBBY_HUD_LINE_HEIGHT;
}

/** dispEntry (CAMERA_DEBUG_3D): the lobby panel the client writes (lobbyHudBlock), top right. */
void ap_ghosts_DrawLobbyHud(CameraId cameraId, void* param) {
    static const GXColor white = {0xFF, 0xFF, 0xFF, 0xFF};
    const ApLobbyHudHeader* header;
    f32 y;
    char buf[64];
    char nameBuf[17];
    const char* gameLabel;
    char numBuf[8];
    u16 t;
    s32 idx;
    char rev[8];
    s32 rlen;
    s32 i;
    const char* text;
    const char* end;
    const char* cur;
    char lineBuf[80];
    const char* lineStart;
    const char* renderStart;
    s32 renderLen;
    s32 copyLen;
    GXColor lineColor;

    if (!initialized) {
        return;
    }
    header = (const ApLobbyHudHeader*)ap_ghost_state->lobbyHudBlock;
    if (header->magic != AP_LOBBY_HUD_MAGIC) {
        return;
    }
    if (header->version != AP_LOBBY_HUD_VERSION) {
        return;
    }
    if (header->active == 0) {
        return;
    }

    FontDrawStart();
    FontDrawEdge();
    FontDrawScale(LOBBY_HUD_FONT_SCALE);
    FontDrawColor(white);

    y = LOBBY_HUD_ANCHOR_Y;

    memcpy(nameBuf, header->name, 16);
    nameBuf[16] = '\0';
    strcpy(buf, "Lobby: ");
    strcat(buf, nameBuf);
    drawLobbyLine(buf, &y);

    gameLabel = lobbyGameTypeLabel(header->gameType);
    if (gameLabel[0] != '\0') {
        strcpy(buf, "Game: ");
        strcat(buf, gameLabel);
        drawLobbyLine(buf, &y);
    }

    strcpy(buf, "Status: ");
    strcat(buf, lobbyStatusLabel(header->status));
    drawLobbyLine(buf, &y);

    if (header->timerSeconds > 0) {
        memset(numBuf, 0, sizeof(numBuf));
        t = header->timerSeconds;
        idx = 0;
        rlen = 0;
        while (t > 0 && rlen < 6) {
            rev[rlen++] = (char)('0' + (t % 10));
            t /= 10;
        }
        for (i = rlen - 1; i >= 0; --i) {
            numBuf[idx++] = rev[i];
        }
        numBuf[idx++] = 's';
        numBuf[idx] = '\0';

        strcpy(buf, "Time: ");
        strcat(buf, numBuf);
        drawLobbyLine(buf, &y);
    }

    text = (const char*)ap_ghost_state->lobbyHudBlock + AP_LOBBY_TEXT_OFFSET;
    end = text + AP_LOBBY_TEXT_LEN;
    cur = text;

    while (cur < end && *cur != '\0') {
        lineStart = cur;
        while (cur < end && *cur != '\0' && *cur != '\n') {
            ++cur;
        }

        // A line's colour marker (the client's format_match_text): \x01 red (seeker), \x02 green (hider), not drawn
        renderStart = lineStart;
        renderLen = (s32)(cur - lineStart);
        lineColor = white;
        if (renderLen > 0) {
            if (*renderStart == '\x01') {
                lineColor.g = 0x40;
                lineColor.b = 0x40;
                ++renderStart;
                --renderLen;
            } else if (*renderStart == '\x02') {
                lineColor.r = 0x40;
                lineColor.b = 0x40;
                ++renderStart;
                --renderLen;
            }
        }

        copyLen = renderLen < (s32)sizeof(lineBuf) - 1 ? renderLen : (s32)sizeof(lineBuf) - 1;
        memcpy(lineBuf, renderStart, copyLen);
        lineBuf[copyLen] = '\0';

        if (copyLen == 0) {
            y -= LOBBY_HUD_LINE_HEIGHT;
        } else {
            FontDrawColor(lineColor);
            drawLobbyLine(lineBuf, &y);
        }

        if (cur < end && *cur == '\n') {
            ++cur;
        }
    }
}

/** Every psndSFXOn[_3D] (OWR.cpp's hook): loops are recorded for state-sync (until their psndSFXOff), one-shots go
 *  on the SFX ring for the receivers' replay. Loops never ride the ring: started through it before showing up in
 *  peer.activeLoops, a receiver played one untracked as a one-shot, and nothing ever stopped it. */
void ap_ghosts_OnLocalSfxFired(s32 sfxId, BOOL is3D, s32 channel) {
    if (!initialized) {
        return;
    }
    if (inReceiverReplay) {
        return;
    }

    // Only loops go in the channel map: one-shots end without a psndSFXOff and would fill its 64 entries, after
    // which new loop starts were dropped (plane, boat and tube stopped syncing)
    if (isLoopSfx((u16)(sfxId & 0xFFFF))) {
        recordLocalChannel(channel, (u16)(sfxId & 0xFFFF));
    }

    if (!sfxIsAllowed(sfxId)) {
        return;
    }
    if (isLoopSfx((u16)sfxId)) {
        return;
    }
    pushSfxRingEvent((u16)(sfxId & 0xFFFF), is3D ? AP_GHOST_SFX_FLAG_3D : 0);
}

/** Every psndSFXOff (OWR.cpp's hook): frees the channel's entry, so the next publish drops the loop and the
 *  receivers' diff stops theirs. */
void ap_ghosts_OnLocalSfxStopped(s32 channel) {
    if (!initialized) {
        return;
    }
    if (inReceiverReplay) {
        return;
    }
    removeLocalChannel(channel);
}

/** animPoseAutoRelease: the game frees pose group `group`. The ghosts' group-2 poses are released first (their ids
 *  still valid), so they are freed exactly once whether or not the game's pass would have covered them. */
void ap_ghosts_AutoRelease(s32 group) {
    ap_boss_preview_BeforeAutoRelease(group);
    if (group == POSE_GROUP && initialized) {
        releaseAllGhostPoses();
    }
    ap_vanilla_animPoseAutoRelease(group);
}
