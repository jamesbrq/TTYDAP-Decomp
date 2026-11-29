// AP: multiplayer ghosts (src/ap/ap_ghosts.c, ported from TTYDAP rel/source/GhostPeers.cpp;
// ap/archive/PLAN-mod-port.md phase 6).
//
// The client writes the other players on the multiworld (their map, position, animation, paper rig, colours and
// sounds) into GhostState, which ap_ghosts_Init allocates and points APSettings.ghostState at. Each frame the peers
// on this map are drawn as Mario models with name tags and their sounds are replayed; the local player's paper rig,
// looping sounds, one-shot sounds and hammer hits on ghosts go back the other way. Hide and seek rides on the same
// block (roles, input freeze, forced map changes, the lobby panel).
//
// GhostState is protocol: worlds/ttyd Ghosts.py / TTYDClient.py read and write it by offset (PEER_SIZE, GS_OFF_*,
// GS_TOTAL_SIZE). The checks below are the mod's static_asserts; a layout change bumps AP_GHOST_VERSION.

#pragma once

#include <dolphin/types.h>
#include <dolphin/mtx.h>
#include <stddef.h>
#include "ap/lowmem.h"
#include "driver/camdrv.h"

// 24: the animation heap is sized for 24 ghosts (animdrv.c TESTHEAP_SIZE); v4 of the block
#define AP_GHOST_MAX_PEERS 24

#define AP_GHOST_MAGIC 0x47484F53 // "GHOS"
// Bumped on every change to GhostState's shape; the client compares it with its layout.VERSION and won't write
// into a block it doesn't understand.
//   2: selfFrozenSeq (input-freeze watchdog) claims a byte of pad_v29.
//   3: PeerSlot +8 bytes (212 -> 220): the peer's hat/pants colours.
//   4: 24 PeerSlots instead of 32 (every later GhostState field moves up 1760 bytes).
#define AP_GHOST_VERSION 4

// ApGhostPeer.gameRole, ApGhostState.selfGameRole
#define AP_GHOST_ROLE_NONE 0
#define AP_GHOST_ROLE_HIDER 1
#define AP_GHOST_ROLE_SEEKER 2

#define AP_GHOST_SFX_EVENTS_PER_PEER 4
#define AP_GHOST_LOOPS_PER_PEER 6
#define AP_GHOST_SFX_FLAG_3D 0x01

#define AP_GHOST_SELF_PAPER_AGB_LEN 32
#define AP_GHOST_HIT_POSE_NAME_LEN 16
#define AP_GHOST_SFX_RING_CAPACITY 32

// ApGhostState.pendingHit / outboundHit: the kind in the top byte (outbound: the peer index in the next)
#define AP_GHOST_HIT_NONE 0
#define AP_GHOST_HIT_HAMMER 1

// ApGhostPeer.teamId, ApGhostState.selfTeamId
#define AP_GHOST_TEAM_NONE 0
#define AP_GHOST_TEAM_RED 1
#define AP_GHOST_TEAM_BLUE 2
#define AP_GHOST_TEAM_GREEN 3
#define AP_GHOST_TEAM_YELLOW 4

// The lobby panel (ApGhostState.lobbyHudBlock): a header, 32 members, then text lines
#define AP_LOBBY_HUD_MAGIC 0x4C4F4259 // "LOBY"
#define AP_LOBBY_HUD_VERSION 1
#define AP_LOBBY_MAX_MEMBERS 32
#define AP_LOBBY_MEMBER_SIZE 24
#define AP_LOBBY_HEADER_SIZE 32
#define AP_LOBBY_MEMBERS_OFFSET AP_LOBBY_HEADER_SIZE
#define AP_LOBBY_TEXT_OFFSET (AP_LOBBY_MEMBERS_OFFSET + AP_LOBBY_MAX_MEMBERS * AP_LOBBY_MEMBER_SIZE)
#define AP_LOBBY_TEXT_LEN 192
#define AP_LOBBY_HUD_SIZE 1024

#define AP_LOBBY_STATUS_IDLE 0
#define AP_LOBBY_STATUS_WAITING 1
#define AP_LOBBY_STATUS_COUNTDOWN 2
#define AP_LOBBY_STATUS_PLAYING 3
#define AP_LOBBY_STATUS_FINISHED 4

#define AP_GAME_TYPE_NONE 0
#define AP_GAME_TYPE_HIDE_AND_SEEK 1

#define AP_LOBBY_ROLE_NONE 0
#define AP_LOBBY_ROLE_HOST 1
#define AP_LOBBY_ROLE_PARTICIPANT 2
#define AP_LOBBY_ROLE_HIDER 3
#define AP_LOBBY_ROLE_SEEKER 4
#define AP_LOBBY_ROLE_SPECTATOR 5

// Every field sits at its natural alignment, so the C++ __attribute__((packed)) layout needs no packing here.

/** A sound a peer played (mod::ghosts::SfxEvent). */
typedef struct ApGhostSfxEvent {
    u16 sfxId;
    u8 seq;
    u8 flags; // AP_GHOST_SFX_FLAG_*
} ApGhostSfxEvent;

/** One other player (mod::ghosts::PeerSlot), written by the client. */
typedef struct ApGhostPeer {
    u8 active;                // 0x00
    char mapName[15];         // 0x01
    char animName[16];        // 0x10
    Vec position;             // 0x20
    f32 rotationY;            // 0x2C
    u8 r, g, b, a;            // 0x30, the name tag's and the model's tint
    u32 flags2;               // 0x34, the peer's MarioWork.dispFlags
    u32 flags3;               // 0x38, the peer's MarioWork.trigFlags
    u16 motionTimer;          // 0x3C
    u8 showName;              // 0x3E, nonzero: no name tag
    u8 hammerable;            // 0x3F, nonzero: the local hammer passes through
    u8 teamId;                // 0x40, AP_GHOST_TEAM_*
    s8 spinDirHintY;          // 0x41, the way a fast spin turned (sign)
    s8 spinDirHintX;          // 0x42
    s8 spinDirHintZ;          // 0x43
    f32 cameraAngle;          // 0x44
    char slotName[16];        // 0x48, the name tag
    char paperAgbName[32];    // 0x58, the paper rig (plane, boat, ...), empty for none
    char paperAnimName[16];   // 0x78
    f32 rotationX;            // 0x88
    f32 rotationZ;            // 0x8C
    f32 rotPivotX;            // 0x90
    f32 rotPivotY;            // 0x94
    f32 rotPivotZ;            // 0x98
    f32 scaleX;               // 0x9C
    f32 scaleY;               // 0xA0
    f32 scaleZ;               // 0xA4
    f32 stretchY;             // 0xA8
    u16 motionId;             // 0xAC, the peer's MarioWork.currMotionId
    u8 _pad2[2];              // 0xAE
    f32 paperLocalTime;       // 0xB0, -1 none
    u8 sfxCount;              // 0xB4
    u8 activeLoopCount;       // 0xB5, valid entries of activeLoops (v26)
    u8 gameRole;              // 0xB6, AP_GHOST_ROLE_* (v27)
    u8 colorIndex;            // 0xB7, emblem 0..3 (none/L/W/WL)
    ApGhostSfxEvent sfxEvents[AP_GHOST_SFX_EVENTS_PER_PEER]; // 0xB8
    u16 activeLoops[AP_GHOST_LOOPS_PER_PEER];                // 0xC8
    // v3: the peer's own Mario colours (its APSettings marioHatColor/marioPantsColor/marioColorFlags): drawn on its
    // ghost
    u8 hatColor[3];           // 0xD4
    u8 pantsColor[3];         // 0xD7
    u8 colorFlags;            // 0xDA, 1: hat colour set, 2: pants colour set
    u8 _pad3;                 // 0xDB
} ApGhostPeer;

AP_STATIC_ASSERT(ghost_sfx_event_size, sizeof(ApGhostSfxEvent) == 4);
AP_STATIC_ASSERT(ghost_peer_size, sizeof(ApGhostPeer) == 220); // Ghosts.py PEER_SIZE
AP_STATIC_ASSERT(ghost_peer_gameRole, offsetof(ApGhostPeer, gameRole) == 0xB6);
AP_STATIC_ASSERT(ghost_peer_colorIndex, offsetof(ApGhostPeer, colorIndex) == 0xB7);

/** The peers (mod::ghosts::SharedBlock). */
typedef struct ApGhostBlock {
    u32 magic;   // AP_GHOST_MAGIC
    u32 version; // AP_GHOST_VERSION
    u32 reserved0;
    u32 reserved1;
    ApGhostPeer peers[AP_GHOST_MAX_PEERS];
} ApGhostBlock;

AP_STATIC_ASSERT(ghost_block_size, sizeof(ApGhostBlock) == 16 + AP_GHOST_MAX_PEERS * sizeof(ApGhostPeer));

/** The lobby panel's header (mod::ghosts::LobbyHudHeader), at lobbyHudBlock. */
typedef struct ApLobbyHudHeader {
    u32 magic; // AP_LOBBY_HUD_MAGIC
    u8 version;
    u8 active;
    u8 status;   // AP_LOBBY_STATUS_*
    u8 gameType; // AP_GAME_TYPE_*
    u8 memberCount;
    u8 selfRole; // AP_LOBBY_ROLE_*
    u16 timerSeconds;
    u32 reserved;
    char name[16];
} ApLobbyHudHeader;

/** A lobby member (mod::ghosts::LobbyHudMember), at lobbyHudBlock + AP_LOBBY_MEMBERS_OFFSET. */
typedef struct ApLobbyHudMember {
    u8 slot;
    u8 role;
    u8 alive;
    u8 pad;
    char name[16];
    u32 reserved;
} ApLobbyHudMember;

AP_STATIC_ASSERT(lobby_header_size, sizeof(ApLobbyHudHeader) == AP_LOBBY_HEADER_SIZE);
AP_STATIC_ASSERT(lobby_member_size, sizeof(ApLobbyHudMember) == AP_LOBBY_MEMBER_SIZE);

/** The whole block the client exchanges with the game (mod::ghosts::GhostState). */
typedef struct ApGhostState {
    ApGhostBlock peerBlock;
    u32 pendingHit;                                   // client -> game, the kind in the top byte
    char hitPoseName[AP_GHOST_HIT_POSE_NAME_LEN];     // live-tunable, default "M_N_7"
    f32 hitReachScale;                                // live-tunable, default 1.25
    f32 hitPeerWidth;                                 // live-tunable, default 30
    u32 outboundHit;                                  // game -> client, kind and peer index
    u8 hitGrace;                                      // game -> client, 1 in the hit's iframes
    u8 selfTeamId;                                    // client -> game, AP_GHOST_TEAM_*
    u8 selfFriendlyFire;                              // client -> game, 0/1
    u8 pad_team;
    u32 maxRenderedPeers;                             // the ghosts that may load models (capped at 24)
    char selfPaperAgbName[AP_GHOST_SELF_PAPER_AGB_LEN]; // game -> client, the local paper rig
    u8 sfxRingHead;                                   // game -> client, the local one-shot sounds
    u8 sfxRingTail;
    u8 sfxRingSeq;
    u8 pad_sfx;
    ApGhostSfxEvent sfxRingEvents[AP_GHOST_SFX_RING_CAPACITY];
    u8 lobbyHudBlock[AP_LOBBY_HUD_SIZE];
    u8 selfActiveLoopCount;                           // game -> client, the local looping sounds
    u8 pad_loops[3];
    u16 selfActiveLoops[AP_GHOST_LOOPS_PER_PEER];
    u8 selfGameRole;                                  // client -> game, AP_GHOST_ROLE_*
    u8 pad_role[3];
    u8 selfFrozen;                                    // client -> game: hold the input
    u8 pendingTeleportSeq;                            // client -> game: a new value changes the map
    // Dead-man's switch for selfFrozen: the client bumps it every tick it still wants the freeze; the game drops the
    // lock once it stops changing. 0 (older clients): no watchdog, the freeze holds.
    u8 selfFrozenSeq;
    u8 pad_v29;
    char pendingTeleportMap[16];
    char pendingTeleportBero[16];
    // Debug "play this sound" (/hns play_sfx <id> [3d]): the game plays debugSfxId when debugSfxSeq changes
    u32 debugSfxId;
    u8 debugSfxSeq;
    u8 debugSfxFlags; // bit 0: 3D, at the local Mario
    u8 pad_debug_sfx[2];
} ApGhostState;

// The offsets after peerBlock follow sizeof(ApGhostBlock), as the client's GS_OFF_* do
#define AP_GS_BASE sizeof(ApGhostBlock)
AP_STATIC_ASSERT(gs_peerBlock, offsetof(ApGhostState, peerBlock) == 0);
AP_STATIC_ASSERT(gs_pendingHit, offsetof(ApGhostState, pendingHit) == AP_GS_BASE + 0);
AP_STATIC_ASSERT(gs_hitPoseName, offsetof(ApGhostState, hitPoseName) == AP_GS_BASE + 4);
AP_STATIC_ASSERT(gs_hitReachScale, offsetof(ApGhostState, hitReachScale) == AP_GS_BASE + 20);
AP_STATIC_ASSERT(gs_hitPeerWidth, offsetof(ApGhostState, hitPeerWidth) == AP_GS_BASE + 24);
AP_STATIC_ASSERT(gs_outboundHit, offsetof(ApGhostState, outboundHit) == AP_GS_BASE + 28);
AP_STATIC_ASSERT(gs_hitGrace, offsetof(ApGhostState, hitGrace) == AP_GS_BASE + 32);
AP_STATIC_ASSERT(gs_selfTeamId, offsetof(ApGhostState, selfTeamId) == AP_GS_BASE + 33);
AP_STATIC_ASSERT(gs_selfFriendlyFire, offsetof(ApGhostState, selfFriendlyFire) == AP_GS_BASE + 34);
AP_STATIC_ASSERT(gs_maxRenderedPeers, offsetof(ApGhostState, maxRenderedPeers) == AP_GS_BASE + 36);
AP_STATIC_ASSERT(gs_selfPaperAgbName, offsetof(ApGhostState, selfPaperAgbName) == AP_GS_BASE + 40);
AP_STATIC_ASSERT(gs_sfxRingHead, offsetof(ApGhostState, sfxRingHead) == AP_GS_BASE + 72);
AP_STATIC_ASSERT(gs_sfxRingEvents, offsetof(ApGhostState, sfxRingEvents) == AP_GS_BASE + 76);
AP_STATIC_ASSERT(gs_lobbyHudBlock, offsetof(ApGhostState, lobbyHudBlock) == AP_GS_BASE + 204);
AP_STATIC_ASSERT(gs_selfActiveLoopCount, offsetof(ApGhostState, selfActiveLoopCount) == AP_GS_BASE + 1228);
AP_STATIC_ASSERT(gs_selfActiveLoops, offsetof(ApGhostState, selfActiveLoops) == AP_GS_BASE + 1232);
AP_STATIC_ASSERT(gs_selfGameRole, offsetof(ApGhostState, selfGameRole) == AP_GS_BASE + 1244);
AP_STATIC_ASSERT(gs_selfFrozen, offsetof(ApGhostState, selfFrozen) == AP_GS_BASE + 1248);
AP_STATIC_ASSERT(gs_pendingTeleportSeq, offsetof(ApGhostState, pendingTeleportSeq) == AP_GS_BASE + 1249);
AP_STATIC_ASSERT(gs_selfFrozenSeq, offsetof(ApGhostState, selfFrozenSeq) == AP_GS_BASE + 1250);
AP_STATIC_ASSERT(gs_pendingTeleportMap, offsetof(ApGhostState, pendingTeleportMap) == AP_GS_BASE + 1252);
AP_STATIC_ASSERT(gs_pendingTeleportBero, offsetof(ApGhostState, pendingTeleportBero) == AP_GS_BASE + 1268);
AP_STATIC_ASSERT(gs_debugSfxId, offsetof(ApGhostState, debugSfxId) == AP_GS_BASE + 1284);
AP_STATIC_ASSERT(gs_debugSfxSeq, offsetof(ApGhostState, debugSfxSeq) == AP_GS_BASE + 1288);
AP_STATIC_ASSERT(gs_debugSfxFlags, offsetof(ApGhostState, debugSfxFlags) == AP_GS_BASE + 1289);
AP_STATIC_ASSERT(gs_size, sizeof(ApGhostState) == AP_GS_BASE + 1292); // Ghosts.py GS_TOTAL_SIZE

/** The block (heap, allocated by ap_ghosts_Init), NULL before; the client finds it through APSettings.ghostState. */
extern ApGhostState* ap_ghost_state;

// The mod calls these (mod.cpp's per-frame update and draw entries, init's boot, OWR.cpp's sound hooks)
void ap_ghosts_Init(void);
void ap_ghosts_Shutdown(void);
void ap_ghosts_UpdateAll(void);
void ap_ghosts_DrawAll(CameraId cameraId, void* param);
void ap_ghosts_DrawNameTagsAll(CameraId cameraId, void* param);
void ap_ghosts_DrawLobbyHud(CameraId cameraId, void* param);
/** Every psndSFXOn / psndSFXOn_3D of the local game (sfxId, 3D, the channel it got). */
void ap_ghosts_OnLocalSfxFired(s32 sfxId, BOOL is3D, s32 channel);
/** Every psndSFXOff of the local game. */
void ap_ghosts_OnLocalSfxStopped(s32 channel);

/** animPoseAutoRelease (animdrv.c), first: the boss previews and the ghosts release their poses. */
void ap_ghosts_BeforeAutoRelease(s32 group);
/** animdrv.c materialProc: the ghosts' and the player's colours on Mario's models for pose poseId's draw of texture
 *  texId (the TPL index its first texture slot binds, so a model's mouth, say, can be left as drawn) of model data
 *  (fileName and textureName say which model), NULL for none (mapdrv.c ap_tev_recolor) and before ap_ghosts_Init. */
const struct ApTevRecolor* ap_ghosts_Recolor(s32 poseId, s32 texId, const struct AnimationPoseData* data);
