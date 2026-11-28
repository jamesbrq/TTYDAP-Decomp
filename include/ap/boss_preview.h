// AP: boss previews (src/ap/ap_boss_preview.c, ported from TTYDAP rel/source/BossPreview.cpp;
// ap/PLAN-mod-port.md phase 5).
//
// With the boss randomizer, a boss room's story scene shows the randomized boss instead of the original: the scene
// NPC's model is drawn as the replacement (with its companions or attached parts), the scene's cameras and speech
// balloons are aimed at the replacement, and its talk pose follows the dialogue. The scene scripts (in the area
// RELs) run unchanged and call the camera and dialogue natives below in place of the game's.

#pragma once

#include <dolphin/types.h>
#include <dolphin/mtx.h>
#include "evt/evt_cmd.h"

struct NpcEntry;

/** An NPC of a boss scene (the boss, its companions, the actors of the scene): the enemy randomizer leaves these
 *  alone. */
BOOL ap_boss_preview_IsBossSceneNpc(const struct NpcEntry* npc);
/** The boss of this dragon scene (Hooktail's, Gloomtail's, Bonetail's) is a dragon too: its scene stays native. */
BOOL ap_boss_preview_UsesOriginalDragonScene(void);
/** Animation group cleanup (the mod's animPoseAutoRelease hook): group 0 is a map change. */
void ap_boss_preview_BeforeAutoRelease(s32 group);
/** Per frame in the field (the mod's update): loads and animates the replacement. */
void ap_boss_preview_Update(void);

// Scene state the area code sets (rels/*/ap/*.cpp, through TTYDAP BossPreview.h)
BOOL ap_boss_preview_HasSmorgReplacement(void);
void ap_boss_preview_SetSmorgFormed(BOOL formed);
void ap_boss_preview_SetPalaceEncounter(s32 encounter);
void ap_boss_preview_SetMagnus2Revealed(void);

// The scene natives (area scripts call them in place of evt_cam3d_evt_set / _rel, evt_msg_toge, evt_msg_print)
USER_FUNC(ap_boss_preview_SceneCamera);
USER_FUNC(ap_boss_preview_SceneRelativeCamera);
USER_FUNC(ap_boss_preview_SmorgCamera);
USER_FUNC(ap_boss_preview_ArenaCamera);
USER_FUNC(ap_boss_preview_MagnusTransformCamera);
USER_FUNC(ap_boss_preview_Magnus2Camera);
USER_FUNC(ap_boss_preview_SceneTextAnchor);
USER_FUNC(ap_boss_preview_SceneDialogue);

/** animPoseDrawMtx (animdrv.c): draws the replacement in place of the scene NPC's model. */
void ap_boss_preview_Draw(s32 poseId, Mtx matrix, s32 xluMode, f32 rotY, f32 scale);
