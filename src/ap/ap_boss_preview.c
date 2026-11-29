// AP: boss previews (include/ap/boss_preview.h; ap/archive/PLAN-mod-port.md phase 5). Ported from TTYDAP
// rel/source/BossPreview.cpp: its animPoseDrawMtx hook is now a call from animPoseDrawMtx.

#include "ap/boss_preview.h"
#include "ap/state.h"
#include "ap/unit_packs.h"
#include "battle/battle_unit.h"
#include "driver/animdrv.h"
#include "driver/camdrv.h"
#include "driver/hitdrv.h"
#include "driver/npcdrv.h"
#include "driver/seqdrv.h"
#include "driver/swdrv.h"
#include "driver/windowdrv.h"
#include "evt/evt_cam.h"
#include "evt/evt_msg.h"
#include "manager/evtmgr.h"
#include "manager/evtmgr_cmd.h"
#include "mario/mario.h"
#include "mario/mario_hit.h"
#include "mario/mariost.h"
#include "memory.h"
#include "seq/seq_mapchange.h"
#include <string.h>

void animPoseDrawMtx_vanilla(s32 poseId, Mtx matrix, s32 xluMode, f32 rotY, f32 scale); // animdrv.c: the game's animPoseDrawMtx

#define HOOKTAIL_ENCOUNTER 1
#define BLOOPER_ENCOUNTER 19
#define GOLDEN_FUZZY_ENCOUNTER 4
#define HOOKTAIL 0x17

// NPC names are Shift-JIS
static const char hooktailNpc[] = "\x83\x53\x83\x93\x83\x6f\x83\x6f";
static const char blooperNpc[] = "\x83\x51\x83\x62\x83\x5c\x81\x5b";
static const char goldenFuzzyNpc[] = "\x83\x53\x81\x5b\x83\x8b\x83\x68\x83\x60\x83\x87\x83\x8d\x83\x7b\x83\x93";
static const char sirensNpc[] = "\x83\x7d\x83\x57\x83\x87\x83\x8a\x83\x93";
static const char marilynNpc[] = "\x83\x7d\x83\x8a\x83\x8a\x83\x93";
static const char vivianNpc[] = "\x83\x72\x83\x72\x83\x41\x83\x93";
static const char magnusNpc[] = "\x83\x7b\x83\x58\x83\x8d\x83\x7b\x83\x62\x83\x67";
static const char magnusEmblemNpc[] = "\x83\x7b\x83\x58\x83\x8d\x83\x7b\x83\x62\x83\x67\x83\x6f\x83\x63";
static const char magnusCockpitNpc[] = "\x83\x7b\x83\x58\x83\x8d\x83\x7b\x83\x62\x83\x67\x83\x7d\x83\x8b";
static const char rawkNpc[] = "\x93\x47\x82\x50";
static const char grubbaNpc[] = "\x83\x7d\x83\x62\x83\x60\x83\x87\x83\x4b\x83\x93\x83\x58";
static const char normalGrubbaNpc[] = "\x83\x4b\x83\x93\x83\x58";
static const char dooplissNpc[] = "\x83\x89\x83\x93\x83\x79\x83\x8b";
static const char fakeMarioNpc[] = "\x82\xc9\x82\xb9\x83\x7d\x83\x8a\x83\x49";
static const char atomicBooNpc[] = "\x83\x41\x83\x67\x83\x7e\x83\x62\x83\x4e\x83\x65\x83\x8c\x83\x54";
static const char* const fakePartnerNpcs[4] = {
    "\x83\x4e\x83\x8a\x83\x58\x83\x60\x81\x5b\x83\x6b", "\x83\x6d\x83\x52\x83\x5e\x83\x8d\x83\x45",
    "\x83\x4e\x83\x89\x83\x45\x83\x5f", "\x83\x88\x83\x62\x83\x56\x81\x5b",
};
static const char cortezNpc[] = "\x83\x52\x83\x8b\x83\x65\x83\x58";
static const char crumpNpc[] = "\x91\xe6\x8e\x4f\x90\xa8\x97\xcd\x8a\xb2\x95\x94";
static const char magnus2Npc[] = "\x83\x8d\x83\x7b\x83\x62\x83\x67";
static const char gloomtailNpc[] = "\x83\x7b\x83\x93\x83\x6f\x83\x6f";
static const char grodusNpc[] = "\x83\x56\x83\x85\x83\x8a\x83\x87\x81\x5b";
static const char bowserNpc[] = "\x83\x4e\x83\x62\x83\x70";
static const char kammyNpc[] = "\x83\x6f\x83\x6f";
static const char blackPeachNpc[] = "\x83\x75\x83\x89\x83\x62\x83\x4e\x83\x73\x81\x5b\x83\x60";
static const char queenNpc[] = "\x89\x65\x82\xcc\x8f\x97\x89\xa4";
static const char fakeNpc[] = "\x82\xc9\x82\xb9";

typedef struct Scene {
    const char* room;
    const char* npcName;
    s32 encounter;
    u8 originalEnemy;
} Scene;
static const Scene scenes[] = {
    {"gon_11", hooktailNpc, HOOKTAIL_ENCOUNTER, HOOKTAIL},
    {"tik_02", blooperNpc, BLOOPER_ENCOUNTER, 0x08},
    {"hei_10", goldenFuzzyNpc, GOLDEN_FUZZY_ENCOUNTER, 0x14},
    {"win_00", sirensNpc, 23, 0x21},
    {"mri_01", magnusNpc, 15, 0x22},
    {"tou_03", rawkNpc, 21, 0x40},
    {"tou_03", grubbaNpc, 20, 0x41},
    {"jin_00", atomicBooNpc, 5, 0x4c},
    {"jin_04", dooplissNpc, 7, 0x4d},
    {"jin_04", fakeMarioNpc, 6, 0x4f},
    {"muj_12", cortezNpc, 17, 0x5d},
    {"muj_00", crumpNpc, 16, 0x63},
    {"rsh_06_a", "base", 18, 0x6b},
    {"aji_14", magnus2Npc, 0, 0x79},
    {"las_09", sirensNpc, 9, 0x87},
    {"las_26", gloomtailNpc, 10, 0x84},
    {"las_28", grodusNpc, 12, 0x92},
    {"las_28", bowserNpc, 11, 0x90},
    {"las_29", blackPeachNpc, 13, 0x94},
    {"las_29", blackPeachNpc, 14, 0x95},
    {"jon_06", "\x93\x47", 8, 0xab},
};
#define SCENE_COUNT ((s32)(sizeof(scenes) / sizeof(scenes[0])))

// Smorg's tentacle and body chains: start and end joints of each particle line (the battle's)
static const char* const smorgChainNames[47][2] = {
    {"joint_00", "jointdai1_A01"}, {"jointdai1_A01", "jointdai1_A02"}, {"jointdai1_A02", "jointdai1_A03"},
    {"jointdai1_A03", "jointdai1_A04"}, {"jointdai1_A04", "jointdai1_A05"}, {"joint_00", "jointdai1_B01"},
    {"jointdai1_B01", "jointdai1_B02"}, {"jointdai1_B02", "jointdai1_B03"}, {"jointdai1_B03", "jointdai1_B04"},
    {"jointdai1_B04", "jointdai1_B05"}, {"joint_00", "jointdai1_C01"}, {"jointdai1_C01", "jointdai1_C02"},
    {"jointdai1_C02", "jointdai1_C03"}, {"jointdai1_C03", "jointdai1_C04"}, {"jointdai1_C04", "jointdai1_C05"},
    {"joint_00", "jointdai2_01"}, {"jointdai2_01", "jointdai2_02"}, {"jointdai2_02", "jointdai2_03"},
    {"jointdai2_03", "jointdai2_04"}, {"jointdai2_04", "jointdai2_05"}, {"jointdai2_05", "jointdai2_06"},
    {"jointdai2_06", "jointdai2_07"}, {"jointdai2_07", "jointdai2_upper01"},
    {"jointdai2_upper01", "jointdai2_upper02"}, {"jointdai2_upper02", "jointdai2_upper03"},
    {"jointdai2_upper03", "jointdai2_upper04"}, {"jointdai2_07", "jointdai2_lower01"},
    {"jointdai2_lower01", "jointdai2_lower02"}, {"jointdai2_lower02", "jointdai2_lower03"},
    {"jointdai2_lower03", "jointdai2_lower04"}, {"joint_00", "jointasi_A01"}, {"jointasi_A01", "jointasi_A02"},
    {"jointasi_A02", "jointasi_A03"}, {"jointasi_A03", "jointasi_A04"}, {"joint_00", "jointasi_B01"},
    {"jointasi_B01", "jointasi_B02"}, {"jointasi_B02", "jointasi_B03"}, {"jointasi_B03", "jointasi_B04"},
    {"joint_00", "jointasi_C01"}, {"jointasi_C01", "jointasi_C02"}, {"jointasi_C02", "jointasi_C03"},
    {"jointasi_C03", "jointasi_C04"}, {"joint_00", "jointasi_D01"}, {"jointasi_D01", "jointasi_D02"},
    {"jointasi_D02", "jointasi_D03"}, {"jointasi_D03", "jointasi_D04"}, {"joint_00", "joint_core"},
};
#define SMORG_CHAIN_COUNT 47

#define MAX_EXTRAS 5
typedef struct ExtraVisual {
    s32 pose;
    char model[64];
    char idle[64];
    const char* talk;
    s32 anchorParent; // an extra this one hangs from (its group anchorGroup), -1 none
    s32 anchorGroup;
    Vec offset;
    BOOL mirror;
    BOOL talking;
    f32 rowOffset; // beside the boss, along the camera's perpendicular
    f32 scale;
} ExtraVisual;

typedef struct SmorgChain {
    s32 start;
    s32 end;
} SmorgChain;

static s32 encounterShown = -1;
static BOOL smorgFormed;
static BOOL magnus2Revealed;
static s32 palaceEncounter = -1;
static s32 previewPose = -1;
static s32 sourcePose = -1;
static u8 enemyId;
static f32 visualScale = 1.0f;
static char model[64];
static char idle[64];
static const char* talk;
static char sourceAnim[64];
static BOOL talking;
static BOOL wasTalking;
static BOOL blooperEmerged;
static f32 height = 80.0f;
// no pose yet (-1: zero is a real pose id), as reset() leaves them
#define EXTRA_NONE {-1, "", "", NULL, -1, -1, {0.0f, 0.0f, 0.0f}, FALSE, FALSE, 0.0f, 1.0f}
static ExtraVisual extras[MAX_EXTRAS] = {EXTRA_NONE, EXTRA_NONE, EXTRA_NONE, EXTRA_NONE, EXTRA_NONE};
static s32 extraCount;
static s32 cockpitGroup = -1;
static SmorgChain smorgChains[SMORG_CHAIN_COUNT];

static f32 minf(f32 a, f32 b) {
    return a < b ? a : b;
}

static f32 maxf(f32 a, f32 b) {
    return a > b ? a : b;
}

static f32 clampf(f32 v, f32 lo, f32 hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

/** Not an infinity or NaN (by its exponent bits: the compiler may fold x - x). */
static BOOL finitef(f32 v) {
    union {
        f32 f;
        u32 u;
    } bits;
    bits.f = v;
    return (bits.u & 0x7F800000) != 0x7F800000;
}

static BOOL is(const char* a, const char* b) {
    return strcmp(a, b) == 0;
}

static ApState* state(void) {
    return ap_state();
}

static BOOL bossRandomizerOn(void) {
    ApState* s = state();

    return s != NULL && s->apSettings != NULL && s->apSettings->bossRandomizer;
}

static u8 bossEnemy(s32 encounter) {
    return state()->bossLoadouts[encounter].enemyIds[0];
}

/** The boss scene of a room, if its story is at the scene now. */
static const Scene* findScene(const char* room) {
    s32 i;
    s32 story;

    for (i = 0; i < SCENE_COUNT; i++) {
        const Scene* scene = &scenes[i];
        if (!is(room, scene->room)) {
            continue;
        }
        switch (scene->encounter) {
            case 8:
                if (swByteGet(1321) != 99 || swGet(5085)) {
                    continue;
                }
                break;
            case 9:
                if (swByteGet(1708) != 8) {
                    continue;
                }
                break;
            case 10:
                if (swGet(6072)) {
                    continue;
                }
                break;
            case 11:
            case 12:
            case 13:
            case 14:
                if (palaceEncounter != scene->encounter) {
                    continue;
                }
                break;
            case 0:
                if (swByteGet(1707) >= 16) {
                    continue;
                }
                break;
            case 18:
                if (swByteGet(1706) != 35) {
                    continue;
                }
                break;
            case 17:
                story = swByteGet(1717);
                if (story != 9 && story != 10) {
                    continue;
                }
                break;
            case 16:
                story = swByteGet(1717);
                if (story != 16 && story != 17) {
                    continue;
                }
                break;
            case 7:
                if (swByteGet(1715) >= 2) {
                    continue;
                }
                break;
            case 6:
                if (swByteGet(1715) != 5) {
                    continue;
                }
                break;
            case 5:
                if (swByteGet(1716) < 2) {
                    continue;
                }
                break;
            case 21:
                // the previous match result can survive into Grubba's scene
                story = swByteGet(1703);
                if (story == 19 || story == 20) {
                    continue;
                }
                if (swByteGet(501) != 0 || !(swGet(2388) || swGet(2389) || swGet(2383))) {
                    continue;
                }
                break;
            case 20:
                story = swByteGet(1703);
                if (story != 19 && story != 20) {
                    continue;
                }
                break;
        }
        return scene;
    }
    return NULL;
}

static const Scene* currentScene(void) {
    return findScene(_next_map);
}

static BOOL inBlooperRoom(void) {
    return is(_next_map, "tik_02");
}

static BOOL inGoldenFuzzyRoom(void) {
    return is(_next_map, "hei_10");
}

static BOOL sceneReady(const Scene* scene) {
    // the Sirens' earlier necklace and story scenes stay: the replacement begins when they're ready to fight
    if (scene != NULL && scene->encounter == 9) {
        // the opening line is spoken offscreen, before Beldam emerges: her native camera and balloon until then
        NpcEntry* npc = npcNameToPtr_NoAssert(scene->npcName);
        if (npc == NULL || npc->position.y < -10.0f) {
            return FALSE;
        }
    }
    return scene != NULL && (scene->encounter != 0 || magnus2Revealed) && (scene->encounter != 18 || smorgFormed) &&
           (scene->encounter != 23 || (swByteGet(1702) >= 13 && swByteGet(1712) <= 2));
}

static BOOL frontCameraRoom(void) {
    const Scene* scene = currentScene();

    // Gloomtail uses Hooktail's angled framing
    return scene != NULL && scene->encounter != HOOKTAIL_ENCOUNTER && scene->encounter != BLOOPER_ENCOUNTER &&
           scene->encounter != 10;
}

static NpcEntry* previewNpc(void) {
    const Scene* scene = currentScene();

    return scene != NULL ? npcNameToPtr_NoAssert(scene->npcName) : NULL;
}

static const char* idlePose(const BattleUnitKindPart* part) {
    PoseTableEntry* entry;

    if (part->poseTable == NULL) {
        return NULL;
    }
    // pose 1 is the sleep/status pose; 28 the standing pose
    for (entry = part->poseTable; entry->poseName != NULL; entry++) {
        if (entry->poseType == 28) {
            return entry->poseName;
        }
    }
    return NULL;
}

/** The model's talking pose, with its animation prefix (NULL: no mouth). */
static const char* talkPose(const char* m) {
    if (is(m, "c_gesso")) {
        return NULL;
    }
    if (strncmp(m, "c_gonbaba", 9) == 0) {
        return "GNB_T_1";
    }
    if (is(m, "c_vivian")) {
        return "PTR_T_1";
    }
    if (is(m, "c_majyorin")) {
        return "MJR_T_1";
    }
    if (is(m, "c_maririn")) {
        return "MRR_T_1";
    }
    if (is(m, "c_koopa")) {
        return "KPA_T_1";
    }
    if (is(m, "c_mario")) {
        return "EM_T_1";
    }
    if (is(m, "c_chorobon_k")) {
        return "CBN_T_1";
    }
    if (is(m, "c_korutesu3")) {
        return "KRT_T_2";
    }
    if (is(m, "c_b_peach_b") || is(m, "c_q_kage_f")) {
        return "KRT_T_1";
    }
    if (strncmp(m, "c_mb_robo_", 10) == 0) {
        return "MGN_T_1";
    }
    if (is(m, "c_kamek_bb")) {
        return "T_2";
    }
    // static attachments have no talking animation
    if (is(m, "c_q_kage_b") || is(m, "c_q_kage_h") || is(m, "c_b_hand") || is(m, "c_n_moa_a")) {
        return NULL;
    }
    return "T_1";
}

static void selectAnimation(s32 pose, const char* animation, const char* fallback) {
    AnimTableEntry* selected;

    animPoseSetAnim(pose, animation, TRUE);
    selected = animPoseGetCurrentAnim(pose);
    if (selected == NULL || !is(selected->name, animation)) {
        animPoseSetAnim(pose, fallback, TRUE);
    }
}

static void configureExtra(s32 index, const char* m, const char* idleAnim, f32 x, f32 scale) {
    ExtraVisual* extra = &extras[index];

    if (m == NULL || idleAnim == NULL || strlen(m) >= sizeof(extra->model) || strlen(idleAnim) >= sizeof(extra->idle)) {
        return;
    }
    strcpy(extra->model, m);
    strcpy(extra->idle, idleAnim);
    extra->talk = talkPose(m);
    extra->rowOffset = x;
    extra->scale = scale;
    if (extraCount < index + 1) {
        extraCount = index + 1;
    }
}

static void configureCompanion(s32 index, u8 enemy, f32 side) {
    BattleUnitKind* kind = ap_unit_packs_GetKind(enemy);
    BattleUnitKind* lead;
    f32 scale;
    f32 leadWidth;
    f32 width;
    f32 spacing;

    if (kind == NULL || kind->parts == NULL || kind->numParts <= 0) {
        return;
    }
    scale = kind->height > 0 ? clampf(140.0f / kind->height, 0.25f, 1.0f) : 1.0f;
    lead = ap_unit_packs_GetKind(enemyId);
    leadWidth = lead != NULL ? lead->width * visualScale : 40.0f;
    width = kind->width * scale;
    spacing = maxf(50.0f, (leadWidth + width) * 0.5f + 30.0f);
    configureExtra(index, kind->parts[0].modelName, idlePose(&kind->parts[0]), side * spacing, scale);
    extras[index].talk = NULL;
}

/** A group's evaluated world position (animPoseWorldPositionEvalOn): Magnus's and Smorg's attached visuals. */
static BOOL groupPosition(s32 pose, s32 group, Vec* position) {
    AnimationPose* p = animPoseGetAnimPosePtr(pose);
    Vec* buffer;

    if (p == NULL || group < 0 || group >= p->numWorldPositions || p->worldPositions == NULL ||
        (buffer = (Vec*)p->worldPositions->address) == NULL) {
        return FALSE;
    }
    *position = buffer[group];
    return finitef(position->x) && finitef(position->y) && finitef(position->z);
}

/** The Shadow Queen's phase 1: on the raised platform's floor. */
static Vec queenFloorPosition(Vec position) {
    const Scene* scene = currentScene();
    HitCheckQuery query;

    if (scene == NULL || scene->encounter != 13 || position.y < -100.0f) {
        return position;
    }
    memset(&query, 0, sizeof(query));
    query.targetPos = position;
    query.targetPos.y += 30.0f;
    query.targetDir.y = -1.0f;
    query.targetDistance = 150.0f;
    // Mario's ground filter leaves out what isn't floor
    if (hitCheckVecFilter(&query, chkfilterVec) != NULL && query.hitNormal.y > 0.5f) {
        position.y = query.hitPos.y;
    }
    return position;
}

static Vec rowPosition(Vec position, f32 offset) {
    // the intro camera looks along (-0.6, 0, 0.8): companions go along its perpendicular, at the same depth
    BOOL front = frontCameraRoom();
    BOOL blooper = inBlooperRoom();

    position.x += offset * (front ? 1.0f : (blooper ? 0.94f : 0.8f));
    position.z += offset * (front ? 0.0f : (blooper ? 0.35f : 0.6f));
    // a companion can stand on another step than the boss
    return queenFloorPosition(position);
}

static BOOL hasGhostTail(const char* m) {
    return is(m, "c_vivian") || is(m, "c_majyorin") || is(m, "c_maririn");
}

/** Where the replacement stands. */
static Vec visualPosition(const NpcEntry* npc) {
    const Scene* scene = currentScene();
    BOOL dragon = ap_boss_preview_UsesOriginalDragonScene();
    Vec result;
    f32 x;
    f32 y;

    // Hooktail's script raises its root for dragon-only animations; a replacement stands on the floor (the hidden
    // entrance position kept until the script brings the NPC up). Blooper's follow the underwater root and jump.
    y = scene != NULL && scene->encounter != HOOKTAIL_ENCOUNTER ? npc->position.y
                                                               : (dragon || npc->position.y < 0.0f ? npc->position.y : 10.0f);
    // Smorg's rig root is below the roof the replacement stands on
    if (scene != NULL && scene->encounter == 18 && y >= 0.0f) {
        y += 25.0f;
    }
    // a non-dragon Gloomtail replacement on the ground
    if (scene != NULL && scene->encounter == 10 && !dragon && y >= 0.0f) {
        y = 0.0f;
    }
    // Beldam moves natively: centre the preview in the trio's row, not on its rightmost member
    x = npc->position.x - (scene != NULL && scene->encounter == 23 ? 40.0f : 0.0f);
    // Mario's entrance and partner camera stay: bring the smaller replacement toward him (the post-battle root at
    // x = 0 keeps its staging)
    if (scene != NULL && !dragon &&
        ((scene->encounter == 10 && npc->position.x == 100.0f) ||
         (scene->encounter == HOOKTAIL_ENCOUNTER && npc->position.z != -100.0f))) {
        x -= 350.0f;
    }
    result.x = x;
    result.y = y;
    result.z = npc->position.z;
    return queenFloorPosition(result);
}

static BOOL active(void) {
    const Scene* scene = currentScene();

    return previewPose >= 0 && bossRandomizerOn() && sceneReady(scene) && encounterShown == scene->encounter &&
           enemyId != scene->originalEnemy;
}

static BOOL inPreviewRoom(void) {
    return seqGetSeq() == SEQ_GAME && seqGetNextSeq() == SEQ_GAME && currentScene() != NULL;
}

/** Both sequences change before the field fade ends; inBattle tells which NPC work is drawn. */
static BOOL canDrawFieldPreview(void) {
    return gp != NULL && gp->inBattle == 0 && findScene(gp->currentMapName) != NULL;
}

static void reset(void) {
    s32 i;

    for (i = 0; i < MAX_EXTRAS; i++) {
        memset(&extras[i], 0, sizeof(extras[i]));
        extras[i].pose = -1;
        extras[i].anchorParent = -1;
        extras[i].anchorGroup = -1;
        extras[i].scale = 1.0f;
    }
    extraCount = 0;
    cockpitGroup = -1;
    for (i = 0; i < SMORG_CHAIN_COUNT; i++) {
        smorgChains[i].start = -1;
        smorgChains[i].end = -1;
    }
    previewPose = -1;
    sourcePose = -1;
    enemyId = 0;
    encounterShown = -1;
    model[0] = '\0';
    idle[0] = '\0';
    talk = NULL;
    sourceAnim[0] = '\0';
    talking = wasTalking = FALSE;
    blooperEmerged = FALSE;
}

/** The game's volumetric rigs; the other previews are layered paper models (Crump and Mario too). */
static BOOL hasVolumeRig(void) {
    return enemyId == 0x17 || enemyId == 0x84 || enemyId == 0xab || enemyId == 0x22 || enemyId == 0x79 ||
           enemyId == 0x6b;
}

/** A model at position, facing the camera. */
static void facingMatrix(Mtx out, const Vec* position, f32 scale, BOOL paper) {
    Vec cameraPos = camGetPtr(CAMERA_3D)->cameraPos;
    Vec facing;
    BOOL reverse;
    BOOL mirrorPaper;
    const Scene* scene = currentScene();

    facing.x = cameraPos.x - position->x;
    facing.y = 0.0f;
    facing.z = cameraPos.z - position->z;
    if (facing.x == 0.0f && facing.z == 0.0f) {
        facing.z = 1.0f;
    }
    PSVECNormalize(&facing, &facing);
    // the Sirens are approached from the right: paper models flip horizontally, front layers still toward the
    // camera (a half turn shows their rear artwork); every paper enemy and companion, not just some bosses
    reverse = scene != NULL && scene->encounter == 23;
    mirrorPaper = reverse && paper;
    if (reverse && !mirrorPaper) {
        facing.x = -facing.x;
        facing.z = -facing.z;
    }
    memset(out, 0, sizeof(Mtx));
    out[0][0] = facing.z * scale;
    out[0][2] = facing.x * scale;
    out[1][1] = scale;
    out[2][0] = -facing.x * scale;
    out[2][2] = facing.z * scale;
    if (mirrorPaper) {
        out[0][0] = -out[0][0];
        out[2][0] = -out[2][0];
    }
    out[0][3] = position->x;
    out[1][3] = position->y;
    out[2][3] = position->z;
}

/** A battle part: all three passes (Hooktail's NPC only submits its own materials' passes). */
static void drawBattlePart(s32 pose, Mtx matrix, f32 scale) {
    s32 pass;

    for (pass = 1; pass <= 3; ++pass) {
        animPoseDrawMtx_vanilla(pose, matrix, pass, 0.0f, scale);
    }
}

// Smorg's swarm: particles along its chains, as in battle. The battle has 750 (extdrv sprites); drawn here as models
// they cost ~53 us each, and 750 (~40 ms) made the Shadow Queen's las_29 scene run at 18 fps on JP, where its
// evt_npc_move_position, which stops within one 60 fps step of the target, overshot both ways forever (a softlock).
// 120, spread over the same chain points, keep the scene near 60 fps.
#define SMORG_PARTICLES 750 // the battle's: the chain points the drawn ones are picked from
#define SMORG_PARTICLES_DRAWN 120

/** Particle i's point on the swarm's chains, FALSE while its rig isn't evaluated. */
static BOOL smorgParticle(s32 i, Vec* point) {
    s32 chainIndex = i % SMORG_CHAIN_COUNT;
    const SmorgChain* chain = &smorgChains[chainIndex];
    s32 rig = chainIndex < 15 ? extras[3 - chainIndex / 5].pose : previewPose;
    Vec start;
    Vec end;
    u32 sample;
    f32 t;

    if (!groupPosition(rig, chain->start, &start) || !groupPosition(rig, chain->end, &end)) {
        return FALSE;
    }
    // the battle's interpolation and +/-10 unit spread; fixed samples leave the game's random sequence alone
    sample = (u32)(i + 1) * 2654435761u;
    t = (sample & 1023) / 1024.0f;
    point->x = start.x + (end.x - start.x) * t;
    point->y = start.y + (end.y - start.y) * t;
    point->z = start.z + (end.z - start.z) * t;
    sample = sample * 1664525u + 1013904223u;
    point->x += ((s32)((sample >> 16) % 20) - 10) * visualScale;
    sample = sample * 1664525u + 1013904223u;
    point->y += ((s32)((sample >> 16) % 20) - 10) * visualScale;
    sample = sample * 1664525u + 1013904223u;
    point->z += ((s32)((sample >> 16) % 20) - 10) * visualScale;
    return TRUE;
}

static void drawSmorg(Mtx matrix, f32 scale) {
    s32 i;
    Vec point;
    Mtx particle;

    for (i = 0; i < extraCount; i++) {
        if (extras[i].pose < 0) {
            return;
        }
    }
    // body, three tentacle rigs and the mouth, each evaluated at the same origin before their chains are read
    drawBattlePart(previewPose, matrix, scale);
    for (i = 1; i < extraCount; i++) {
        drawBattlePart(extras[i].pose, matrix, scale);
    }
    for (i = 0; i < SMORG_PARTICLES_DRAWN; i++) {
        if (smorgParticle(i * SMORG_PARTICLES / SMORG_PARTICLES_DRAWN, &point)) {
            facingMatrix(particle, &point, visualScale, TRUE);
            drawBattlePart(extras[0].pose, particle, scale);
        }
    }
}

static void drawShadowQueen(const Vec* position, s32 stage, f32 scale) {
    s32 i;

    for (i = 0; i < extraCount; i++) {
        const ExtraVisual* extra = &extras[i];
        Vec point = *position;
        Vec shifted;
        Vec offset;
        Mtx matrix;

        if (extra->pose < 0) {
            continue;
        }
        if (extra->anchorParent >= 0) {
            const ExtraVisual* parent = &extras[extra->anchorParent];
            if (parent->pose < 0 || !groupPosition(parent->pose, extra->anchorGroup, &point)) {
                continue;
            }
        }
        facingMatrix(matrix, &point, extra->scale, TRUE);
        offset = extra->offset;
        PSMTXMultVec(matrix, &offset, &shifted);
        matrix[0][3] = shifted.x;
        matrix[1][3] = shifted.y;
        matrix[2][3] = shifted.z;
        if (extra->mirror) {
            matrix[0][0] = -matrix[0][0];
            matrix[1][0] = -matrix[1][0];
            matrix[2][0] = -matrix[2][0];
        }
        animPoseDrawMtx_vanilla(extra->pose, matrix, stage, 0.0f, scale);
    }
}

/** The scene's supporting models hidden as a group (their scripts still run: movement, battles, rewards). */
static BOOL hiddenSupportingModel(const Scene* scene, s32 pose) {
    const char* hidden[4] = {NULL, NULL, NULL, NULL};
    s32 i;

    switch (scene->encounter) {
        case 9:
            hidden[0] = marilynNpc;
            hidden[1] = dooplissNpc;
            hidden[2] = fakeNpc;
            break;
        case 11:
            hidden[0] = kammyNpc;
            break;
        case 13:
        case 14:
            hidden[0] = queenNpc;
            break;
        case 23:
            hidden[0] = marilynNpc;
            hidden[1] = vivianNpc;
            break;
        case 15:
            hidden[0] = magnusEmblemNpc;
            hidden[1] = magnusCockpitNpc;
            break;
        case 18:
            hidden[0] = "moa_a";
            hidden[1] = "moa_b";
            break;
        case 6:
            for (i = 0; i < 4; i++) {
                hidden[i] = fakePartnerNpcs[i];
            }
            break;
        case 20: {
            // normal Grubba stays through the machine scene, hidden while the transformed replacement shows
            NpcEntry* macho = npcNameToPtr_NoAssert(grubbaNpc);
            if (macho != NULL && macho->position.y >= 0.0f) {
                hidden[0] = normalGrubbaNpc;
            }
            break;
        }
    }
    for (i = 0; i < 4; i++) {
        NpcEntry* part;
        if (hidden[i] != NULL && (part = npcNameToPtr_NoAssert(hidden[i])) != NULL && part->poseId == pose) {
            return TRUE;
        }
    }
    return FALSE;
}

void ap_boss_preview_Draw(s32 pose, Mtx matrix, s32 stage, f32 rotation, f32 scale) {
    const Scene* scene;
    NpcEntry* npc;
    Vec position;
    Mtx visual;
    s32 i;

    if (!canDrawFieldPreview() || !bossRandomizerOn()) {
        animPoseDrawMtx_vanilla(pose, matrix, stage, rotation, scale);
        return;
    }
    scene = findScene(gp->currentMapName);
    if (bossEnemy(scene->encounter) == scene->originalEnemy) {
        animPoseDrawMtx_vanilla(pose, matrix, stage, rotation, scale);
        return;
    }
    if (sceneReady(scene) && hiddenSupportingModel(scene, pose)) {
        return;
    }
    npc = npcNameToPtr_NoAssert(scene->npcName);
    if (!sceneReady(scene) || npc == NULL || npc->poseId != pose || npc->scale.x <= 0.001f || npc->scale.y <= 0.001f ||
        npc->scale.z <= 0.001f) {
        animPoseDrawMtx_vanilla(pose, matrix, stage, rotation, scale);
        return;
    }
    // Blooper's visible arm is its main model's (the arm NPC is an invisible collision target): native until the
    // emergence replaces the body
    if (scene->encounter == BLOOPER_ENCOUNTER && !blooperEmerged) {
        animPoseDrawMtx_vanilla(pose, matrix, stage, rotation, scale);
        return;
    }
    // room entry can draw before the replacement is loaded: nothing until it is
    if (previewPose < 0 || encounterShown != scene->encounter) {
        return;
    }
    // dragons share Hooktail's rig: its exact staging
    if (ap_boss_preview_UsesOriginalDragonScene()) {
        animPoseDrawMtx_vanilla(previewPose, matrix, stage, rotation, scale);
        return;
    }
    if (enemyId == 0x6b && stage != 1) {
        return;
    }
    position = visualPosition(npc);
    if (enemyId == 0x6b) {
        facingMatrix(visual, &position, visualScale, !hasVolumeRig());
        drawSmorg(visual, scale);
        return;
    }
    if (enemyId == 0x95) {
        // no Peach alone while her attached parts load
        for (i = 0; i < extraCount; i++) {
            if (extras[i].pose < 0) {
                return;
            }
        }
        // the translucent hair and hands in the NPC's late pass, after the room and the opaque body
        drawShadowQueen(&position, stage, scale);
        // phase 2 holds Peach 40 units above the body
        position.y += 42.0f * visualScale;
    }
    facingMatrix(visual, &position, visualScale, !hasVolumeRig());
    if (enemyId == 0x22 || enemyId == 0x79) {
        // both Magnus battle scripts turn the robot -55 degrees: the whole robot, before the cockpit locator is
        // read (Crump keeps his paper facing)
        Mtx baseRotation;
        PSMTXRotTrig(baseRotation, 'y', -0.81915204f, 0.57357644f);
        PSMTXConcat(visual, baseRotation, visual);
    }
    animPoseDrawMtx_vanilla(previewPose, visual, stage, 0.0f, scale);
    if (enemyId == 0x95) {
        return;
    }
    for (i = 0; i < extraCount; i++) {
        const ExtraVisual* extra = &extras[i];
        Vec extraPosition = position;
        Mtx extraMatrix;
        if (extra->pose < 0) {
            continue;
        }
        if (enemyId == 0x22 || enemyId == 0x79) {
            if (!groupPosition(previewPose, cockpitGroup, &extraPosition)) {
                continue;
            }
        } else {
            extraPosition = rowPosition(position, extra->rowOffset);
        }
        facingMatrix(extraMatrix, &extraPosition, extra->scale, !hasVolumeRig());
        animPoseDrawMtx_vanilla(extra->pose, extraMatrix, stage, 0.0f, scale);
    }
}

static BOOL npcIs(const NpcEntry* npc, const char* name) {
    return name != NULL && npcNameToPtr_NoAssert(name) == npc;
}

BOOL ap_boss_preview_IsBossSceneNpc(const NpcEntry* npc) {
    const char* room = _next_map;
    s32 i;
    s32 j;

    if (npc == NULL || room[0] == '\0') {
        return FALSE;
    }
    // before the scene, through transformations and after the battle: story flags and settings don't matter
    for (i = 0; i < SCENE_COUNT; i++) {
        const Scene* scene = &scenes[i];
        if (!is(room, scene->room)) {
            continue;
        }
        if (npcIs(npc, scene->npcName)) {
            return TRUE;
        }
        switch (scene->encounter) {
            case 23:
            case 9:
                if (npcIs(npc, marilynNpc) || npcIs(npc, vivianNpc) || npcIs(npc, dooplissNpc) || npcIs(npc, fakeNpc)) {
                    return TRUE;
                }
                break;
            case 15:
                if (npcIs(npc, magnusEmblemNpc) || npcIs(npc, magnusCockpitNpc) || npcIs(npc, crumpNpc)) {
                    return TRUE;
                }
                break;
            case 20:
                if (npcIs(npc, normalGrubbaNpc)) {
                    return TRUE;
                }
                break;
            case 6:
                for (j = 0; j < 4; j++) {
                    if (npcIs(npc, fakePartnerNpcs[j])) {
                        return TRUE;
                    }
                }
                break;
            case 18:
                if (npcIs(npc, "moa_a") || npcIs(npc, "moa_b")) {
                    return TRUE;
                }
                break;
            case 11:
                if (npcIs(npc, kammyNpc)) {
                    return TRUE;
                }
                break;
            case 13:
            case 14:
                if (npcIs(npc, queenNpc)) {
                    return TRUE;
                }
                break;
        }
    }
    return FALSE;
}

BOOL ap_boss_preview_UsesOriginalDragonScene(void) {
    const Scene* scene = currentScene();
    u8 enemy;

    if (!bossRandomizerOn() || scene == NULL ||
        (scene->encounter != HOOKTAIL_ENCOUNTER && scene->encounter != 10 && scene->encounter != 8)) {
        return FALSE;
    }
    enemy = bossEnemy(scene->encounter);
    return enemy == 0x17 || enemy == 0x84 || enemy == 0xab;
}

void ap_boss_preview_BeforeAutoRelease(s32 group) {
    if (group == 0) {
        smorgFormed = FALSE;
        magnus2Revealed = FALSE;
        palaceEncounter = -1;
        reset();
    }
}

/** Runs a camera or balloon native with replaced arguments, putting the script's back. */
static s32 callWithArgs(EventEntry* event, BOOL isFirstCall, s32 (*native)(EventEntry*, BOOL), EvtWord* args) {
    EvtWord* original = event->args;
    s32 result;

    event->args = args;
    result = native(event, isFirstCall);
    event->args = original;
    return result;
}

static BOOL wideBoss(void) {
    return enemyId == 0x21 || enemyId == 0x87 || enemyId == 0x90 || enemyId == 0x95;
}

USER_FUNC(ap_boss_preview_SceneCamera) {
    NpcEntry* npc = previewNpc();
    EvtWord args[8];
    Vec boss;
    Vec mario;
    BOOL front;
    BOOL blooper;
    f32 halfWidth;
    f32 left;
    f32 right;
    f32 x;
    f32 y;
    f32 z;
    f32 distance;

    if (!active() || ap_boss_preview_UsesOriginalDragonScene() || !inPreviewRoom() || npc == NULL ||
        (inBlooperRoom() && !blooperEmerged)) {
        return evt_cam3d_evt_set(event, isFirstCall);
    }
    memcpy(args, event->args, sizeof(args));
    // the renderer's world position; only the target height is clamped while Hooktail's entrance hides the NPC
    boss = visualPosition(npc);
    mario = marioGetPtr()->position;
    front = frontCameraRoom();
    blooper = inBlooperRoom();
    halfWidth = wideBoss() ? 100.0f : 50.0f;
    left = minf(mario.x - 60.0f, boss.x - halfWidth);
    right = maxf(mario.x + 50.0f, boss.x + halfWidth);
    x = (left + right) * 0.5f;
    // the Golden Fuzzy room lifts both eye and target: the same tilt, above the low floor-level framing
    y = maxf(inGoldenFuzzyRoom() ? -15.0f : (front ? 0.0f : 10.0f), boss.y) + maxf(45.0f, height * 0.6f) +
        (inGoldenFuzzyRoom() ? 15.0f : 0.0f);
    z = (mario.z + boss.z) * 0.5f;
    distance = maxf(front ? 400.0f : 500.0f, (right - left + 100.0f) * 1.4f);
    // into the room from the entrance side, a gentle downward tilt
    args[0] = (EvtWord)(s32)(x - distance * (front ? 0.0f : (blooper ? 0.35f : 0.6f)));
    args[1] = (EvtWord)(s32)(y + 85.0f);
    args[2] = (EvtWord)(s32)(z + distance * (front ? 1.0f : (blooper ? 0.94f : 0.8f)));
    args[3] = (EvtWord)(s32)x;
    args[4] = (EvtWord)(s32)y;
    args[5] = (EvtWord)(s32)z;
    return callWithArgs(event, isFirstCall, evt_cam3d_evt_set, args);
}

BOOL ap_boss_preview_HasSmorgReplacement(void) {
    const Scene* scene = currentScene();

    return scene != NULL && scene->encounter == 18 && smorgFormed && bossRandomizerOn() && bossEnemy(18) != 0x6b;
}

void ap_boss_preview_SetSmorgFormed(BOOL formed) {
    smorgFormed = formed;
}

USER_FUNC(ap_boss_preview_SmorgCamera) {
    NpcEntry* npc = previewNpc();
    EvtWord* original = event->args;
    EvtWord args[8];
    f32 targetY;
    f32 eyeY;
    f32 y;
    f32 targetX;
    f32 targetZ;
    f32 eyeX;
    f32 eyeZ;

    if (!active() || !inPreviewRoom() || currentScene()->encounter != 18 || npc == NULL) {
        return evt_cam3d_evt_set(event, isFirstCall);
    }
    memcpy(args, original, sizeof(args));
    // the rooftop reveal's pans, tilt, durations and easing stay; its leg/body/head framing maps to the
    // replacement's height above the roof
    targetY = evtGetFloat(event, original[4]);
    eyeY = evtGetFloat(event, original[1]);
    y = visualPosition(npc).y + (targetY - npc->position.y) * height / 240.0f;
    targetX = evtGetFloat(event, original[3]);
    targetZ = evtGetFloat(event, original[5]);
    eyeX = evtGetFloat(event, original[0]);
    eyeZ = evtGetFloat(event, original[2]);
    // pulled back along the view direction: the same angle
    args[0] = (EvtWord)(s32)(targetX + (eyeX - targetX) * 1.15f);
    args[1] = (EvtWord)(s32)(y + (eyeY - targetY) * 1.15f);
    args[2] = (EvtWord)(s32)(targetZ + (eyeZ - targetZ) * 1.15f);
    args[4] = (EvtWord)(s32)y;
    if (extraCount > 0 && eyeZ > targetZ && (eyeZ - targetZ) * 1.15f < 450.0f) {
        args[2] = (EvtWord)(s32)(targetZ + 450.0f);
    }
    return callWithArgs(event, isFirstCall, evt_cam3d_evt_set, args);
}

USER_FUNC(ap_boss_preview_SceneRelativeCamera) {
    if (!active() || !inPreviewRoom()) {
        return evt_cam3d_evt_set_rel(event, isFirstCall);
    }
    // the shared camera frames Mario and the replacement in world space, with the move's duration and easing
    return ap_boss_preview_SceneCamera(event, isFirstCall);
}

USER_FUNC(ap_boss_preview_ArenaCamera) {
    EvtWord* original = event->args;
    EvtWord args[8];
    s32 encounter;
    f32 targetY;

    if (!active() || !inPreviewRoom()) {
        return evt_cam3d_evt_set(event, isFirstCall);
    }
    encounter = currentScene()->encounter;
    if (encounter != 20 && encounter != 21 && encounter != 16) {
        return evt_cam3d_evt_set(event, isFirstCall);
    }
    memcpy(args, original, sizeof(args));
    // the arena entrance and Crump's ship staging and pans stay: close-ups follow the height, wide shots don't
    targetY = evtGetFloat(event, original[4]);
    if (targetY < 200.0f) {
        f32 shift = (height - 80.0f) * 0.5f;
        args[1] = (EvtWord)(s32)(evtGetFloat(event, original[1]) + shift);
        args[4] = (EvtWord)(s32)(targetY + shift);
        if (wideBoss()) {
            f32 eyeZ = evtGetFloat(event, original[2]);
            f32 targetZ = evtGetFloat(event, original[5]);
            if (eyeZ > targetZ && eyeZ - targetZ < 450.0f) {
                args[2] = (EvtWord)(s32)(targetZ + 450.0f);
            }
        }
    }
    return callWithArgs(event, isFirstCall, evt_cam3d_evt_set, args);
}

USER_FUNC(ap_boss_preview_MagnusTransformCamera) {
    EvtWord* original = event->args;
    EvtWord args[8];

    if (!active() || !inPreviewRoom() || currentScene()->encounter != 15) {
        return evt_cam3d_evt_set(event, isFirstCall);
    }
    memcpy(args, original, sizeof(args));
    // the reveal, cockpit zoom and landing pan stay; eye and target lower together (decoded as event floats:
    // some coordinates are encoded float arguments)
    args[1] = (EvtWord)(s32)(evtGetFloat(event, original[1]) - 30.0f);
    args[4] = (EvtWord)(s32)(evtGetFloat(event, original[4]) - 30.0f);
    return callWithArgs(event, isFirstCall, evt_cam3d_evt_set, args);
}

void ap_boss_preview_SetPalaceEncounter(s32 encounter) {
    palaceEncounter = encounter;
}

void ap_boss_preview_SetMagnus2Revealed(void) {
    magnus2Revealed = TRUE;
}

USER_FUNC(ap_boss_preview_Magnus2Camera) {
    NpcEntry* npc = previewNpc();
    EvtWord* original = event->args;
    EvtWord args[8];
    f32 targetY;
    f32 eyeY;
    f32 y;

    if (!active() || !inPreviewRoom() || currentScene()->encounter != 0 || npc == NULL) {
        return evt_cam3d_evt_set(event, isFirstCall);
    }
    memcpy(args, original, sizeof(args));
    // the cockpit zoom and landing pan, their target height following the replacement on the robot's root
    targetY = evtGetFloat(event, original[4]);
    eyeY = evtGetFloat(event, original[1]);
    y = visualPosition(npc).y + (targetY - npc->position.y) * height / 180.0f;
    args[1] = (EvtWord)(s32)(y + eyeY - targetY);
    args[4] = (EvtWord)(s32)y;
    if (extraCount > 0) {
        f32 eyeZ = evtGetFloat(event, original[2]);
        f32 targetZ = evtGetFloat(event, original[5]);
        if (eyeZ > targetZ && eyeZ - targetZ < 450.0f) {
            args[2] = (EvtWord)(s32)(targetZ + 450.0f);
        }
    }
    return callWithArgs(event, isFirstCall, evt_cam3d_evt_set, args);
}

USER_FUNC(ap_boss_preview_SceneTextAnchor) {
    NpcEntry* npc = previewNpc();
    EvtWord args[4];
    Vec boss;

    if (!active() || ap_boss_preview_UsesOriginalDragonScene() || !inPreviewRoom() || npc == NULL) {
        return evt_msg_toge(event, isFirstCall);
    }
    boss = visualPosition(npc);
    args[0] = event->args[0];
    args[1] = (EvtWord)(s32)boss.x;
    args[2] = (EvtWord)(s32)(boss.y + height + 15.0f);
    args[3] = (EvtWord)(s32)boss.z;
    return callWithArgs(event, isFirstCall, evt_msg_toge, args);
}

USER_FUNC(ap_boss_preview_SceneDialogue) {
    s32 result;

    if (isFirstCall && active() && !ap_boss_preview_UsesOriginalDragonScene() &&
        (frontCameraRoom() || currentScene()->encounter == 10 || (inBlooperRoom() && blooperEmerged))) {
        NpcEntry* npc = previewNpc();
        if (npc != NULL) {
            Vec position = visualPosition(npc);
            EvtWord anchor[4];
            anchor[0] = (EvtWord)2;
            anchor[1] = (EvtWord)(s32)position.x;
            anchor[2] = (EvtWord)(s32)(position.y + height + 15.0f);
            anchor[3] = (EvtWord)(s32)position.z;
            callWithArgs(event, TRUE, evt_msg_toge, anchor);
        }
    }
    result = evt_msg_print(event, isFirstCall);
    if (active() && inPreviewRoom()) {
        talking = FALSE;
        if (result != EVT_RETURN_DONE && windowCheckID(event->printWindowId)) {
            WindowEntry* window = windowGetPointer(event->printWindowId);
            // state 1 reveals the text; input waits and window transitions are idle
            talking = window != NULL && window->state == 1;
        }
    }
    return result;
}

/** A new replacement for this scene: its model, idle and talk poses, and the parts or companions it brings. */
static BOOL setUpReplacement(const Scene* scene, u8 enemy) {
    BattleUnitKind* kind;
    const BattleUnitKindPart* part;
    const char* idleAnim;
    s32 i;

    if (previewPose >= 0) {
        animPoseRelease(previewPose);
    }
    for (i = 0; i < MAX_EXTRAS; i++) {
        if (extras[i].pose >= 0) {
            animPoseRelease(extras[i].pose);
        }
    }
    reset();
    kind = ap_unit_packs_GetKind(enemy);
    if (kind == NULL || kind->parts == NULL || kind->numParts <= 0) {
        return FALSE;
    }
    part = &kind->parts[0];
    idleAnim = idlePose(part);
    if (part->modelName == NULL || idleAnim == NULL || strlen(part->modelName) >= sizeof(model) ||
        strlen(idleAnim) >= sizeof(idle)) {
        return FALSE;
    }
    strcpy(model, part->modelName);
    strcpy(idle, idleAnim);
    // Vivian's field standing pose isn't her battle one
    if (is(model, "c_vivian")) {
        strcpy(idle, "PTR_S_1");
    }
    // small characters keep their size; only large bosses shrink
    visualScale = kind->height > 0 ? clampf(140.0f / kind->height, 0.25f, 1.0f) : 1.0f;
    height = kind->height > 0 ? kind->height * visualScale : 80.0f;
    enemyId = enemy;
    encounterShown = scene->encounter;
    if (enemy == 0x5d) {
        strcpy(model, "c_korutesu3");
        strcpy(idle, "KRT_S_1");
    } else if (enemy == 0x95) {
        // the battle's body, face, hair and hands around Peach (the field c_q_kage isn't this arrangement)
        strcpy(model, "c_b_peach_b");
        strcpy(idle, "KRT_S_1");
        visualScale = 0.7f;
        height = 180.0f * visualScale;
        configureExtra(0, "c_q_kage_b", "KRT_Z_1", 0.0f, visualScale);
        configureExtra(1, "c_q_kage_f", "KRT_S_1", 0.0f, visualScale);
        configureExtra(2, "c_q_kage_h", "KRT_S_1", 0.0f, visualScale);
        extras[1].anchorParent = 0;
        extras[2].anchorParent = 1;
        configureExtra(3, "c_b_hand", "KRT_S_1", 0.0f, visualScale);
        configureExtra(4, "c_b_hand", "KRT_S_1", 0.0f, visualScale);
        // the hands' homes are (-135, 0, -50) and (10, 0, 50) from the body; the second is mirrored
        extras[3].offset.x = -135.0f;
        extras[3].offset.z = -50.0f;
        extras[4].offset.x = 10.0f;
        extras[4].offset.z = 50.0f;
        extras[4].mirror = TRUE;
    }
    talk = talkPose(model);
    if (enemy == 0x21 || enemy == 0x87) {
        configureCompanion(0, enemy == 0x21 ? 0x1f : 0x85, -1.0f);
        configureCompanion(1, enemy == 0x21 ? 0x20 : 0x86, 1.0f);
    } else if (enemy == 0x90) {
        configureCompanion(0, 0x91, 1.0f);
    } else if (enemy == 0x22 || enemy == 0x79) {
        configureExtra(0, model, "MGN_L_1", 0.0f, visualScale);
        // the robot's talking pose includes Crump's speech: the cockpit-only attachment keeps its own
        extras[0].talk = NULL;
    } else if (enemy == 0x6b) {
        configureExtra(0, "c_n_moa_a", "S_1", 0.0f, visualScale);
        configureExtra(1, model, "S_1C_1", 0.0f, visualScale);
        configureExtra(2, model, "S_1B_1", 0.0f, visualScale);
        configureExtra(3, model, "S_1A_1", 0.0f, visualScale);
        configureExtra(4, model, "S_2", 0.0f, visualScale);
        for (i = 1; i <= 3; ++i) {
            extras[i].talk = NULL;
        }
        extras[4].talk = "T_2";
    }
    return TRUE;
}

void ap_boss_preview_Update(void) {
    NpcEntry* npc;
    const Scene* scene;
    AnimTableEntry* sourceEntry;
    const char* source;
    u8 enemy;
    s32 i;

    if (!inPreviewRoom() || !bossRandomizerOn() || (npc = previewNpc()) == NULL) {
        return;
    }
    scene = currentScene();
    enemy = bossEnemy(scene->encounter);
    if (!sceneReady(scene) || enemy == scene->originalEnemy) {
        return;
    }
    if ((enemyId != enemy || encounterShown != scene->encounter) && !setUpReplacement(scene, enemy)) {
        return;
    }
    if (previewPose < 0) {
        // the model's asset first, then a field pose
        if (!animGroupBaseAsync(model, 0, NULL) || (previewPose = animPoseEntry(model, 0)) < 0) {
            return;
        }
        animPoseSetAnim(previewPose, idle, TRUE);
        if (enemy == 0x22 || enemy == 0x79 || enemy == 0x6b) {
            animPoseWorldPositionEvalOn(previewPose);
        }
        if (enemy == 0x22 || enemy == 0x79) {
            cockpitGroup = animPoseGetGroupIdx(previewPose, "locator17");
        }
        if (enemy == 0x6b) {
            for (i = 0; i < SMORG_CHAIN_COUNT; i++) {
                smorgChains[i].start = animPoseGetGroupIdx(previewPose, smorgChainNames[i][0]);
                smorgChains[i].end = animPoseGetGroupIdx(previewPose, smorgChainNames[i][1]);
            }
        }
    }
    sourcePose = npc->poseId;
    sourceEntry = animPoseGetCurrentAnim(sourcePose);
    source = sourceEntry != NULL ? sourceEntry->name : NULL;
    if (inBlooperRoom() && source != NULL && (is(source, "GSO_O_1") || is(source, "GSO_O_2"))) {
        blooperEmerged = TRUE;
    }
    if ((source != NULL && !is(source, sourceAnim)) || talking != wasTalking) {
        const char* animation = talking && talk != NULL ? talk : idle;
        if (ap_boss_preview_UsesOriginalDragonScene() && source != NULL) {
            animation = source;
        } else if (!talking && is(model, "c_vivian") && source != NULL && strncmp(source, "GNB_H_", 6) == 0) {
            animation = is(source, "GNB_H_1") ? "PTR_D_1" : "PTR_D_2";
        }
        selectAnimation(previewPose, animation, idle);
        if (source != NULL) {
            strncpy(sourceAnim, source, sizeof(sourceAnim) - 1);
            sourceAnim[sizeof(sourceAnim) - 1] = '\0';
        }
        wasTalking = talking;
    }
    if (hasGhostTail(model)) {
        // Vivian's lower body comes from a world-space ground anchor, not geometry
        Vec ground = visualPosition(npc);
        animPoseVivianMain(previewPose, &ground);
    }
    animPoseMain(previewPose);
    for (i = 0; i < extraCount; i++) {
        ExtraVisual* extra = &extras[i];
        if (extra->pose < 0) {
            if (!animGroupBaseAsync(extra->model, 0, NULL) || (extra->pose = animPoseEntry(extra->model, 0)) < 0) {
                continue;
            }
            selectAnimation(extra->pose, talking && extra->talk != NULL ? extra->talk : extra->idle, extra->idle);
            extra->talking = talking;
            if ((enemy == 0x95 && i <= 2) || (enemy == 0x6b && i > 0)) {
                animPosePeraOff(extra->pose);
                animPoseWorldPositionEvalOn(extra->pose);
            }
        }
        if (enemy == 0x95 && extra->anchorParent >= 0 && extra->anchorGroup < 0) {
            const ExtraVisual* parent = &extras[extra->anchorParent];
            if (parent->pose >= 0) {
                extra->anchorGroup = animPoseGetGroupIdx(parent->pose, "locator12");
            }
        }
        if (extra->talking != talking) {
            selectAnimation(extra->pose, talking && extra->talk != NULL ? extra->talk : extra->idle, extra->idle);
            extra->talking = talking;
        }
        if (hasGhostTail(extra->model)) {
            Vec ground = rowPosition(visualPosition(npc), extra->rowOffset);
            animPoseVivianMain(extra->pose, &ground);
        }
        animPoseMain(extra->pose);
    }
}
