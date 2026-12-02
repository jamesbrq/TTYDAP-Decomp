// Map change sequence: unloads the old map, loads the next area REL and map, and starts its scripts.

#include "version.h"
#include "ap/seq.h"
#include "evt/evt_cam.h"
#include "evt/evt_story.h"
#include "evt/evt_cmd.h"
#include "evt/evt_seq.h"
#include "manager/evtmgr.h"
#include "manager/filemgr.h"
#include "memory.h"
#include "mario/mario.h"
#include "driver/camdrv.h"
#include "driver/fadedrv.h"
#include "driver/animdrv.h"
#include "eff/eff_nice.h"
#include "evt/evt_bero.h"
#include "seq/seq_mapchange.h"
#include "ap/ap.h"
#include <dolphin/os.h>
#include "data/mapdata.h"
#include "driver/bgdrv.h"
#include "driver/mapdrv.h"
#include "driver/msgdrv.h"
#include "evt/evt_badgeshop.h"
#include "mario/mario_party.h"
#include "mario/mariost.h"
#include "party.h"
#include "pmario_sound.h"
#include "sound.h"
#include <dolphin/os.h>
#include <stdio.h>
#include <string.h>
#include "evt/evt_lottery.h"
#include "database.h"
#include "driver/mobjdrv.h"
#include "cam_road.h"
#include "driver/seqdrv.h"
#include "statuswindow.h"
#include "libc_decls.h"
#include "eff/eff_magic1_n64.h"
#include "mario/mario_sbr.h"
#include "driver/npcdrv.h"
#include "evt/evt_fade.h"
#include "evt/evt_mario.h"
#include "evt/evt_nannpc.h"
#include "evt/evt_save_flags.h"
#include "driver/swdrv.h"

//.sbss
char _next_area[0x20]; // AP: global (evt_msg.c)
char _next_map[0x20]; // AP: global (evt_kinopio.c breakfast)

/**
 * AP: crash fixes for maps entered out of the story's order, run as a map's REL is about to link.
 * nok_00 before its intro: no greeting animation for an NPC past slot 10; rsh_05_a: the story no further
 * than 338; aji_13: GW(11) cleared (the conveyor belt not yet on); las_08 at 385: GSW(1121) at most 6.
 */
/**
 * AP: the bytes of a REL file before its relocation and import tables (they come after its sections), the
 * part that goes to the REL's buffer.
 */
static u32 ap_rel_keep(OSModuleHeader* rel) {
    return rel->relOffset < rel->impOffset ? rel->relOffset : rel->impOffset;
}

/** AP: the REL buffer bytes for rel: its sections, then a copy of its import table (a few entries). */
static u32 ap_rel_buffer_size(OSModuleHeader* rel) {
    return ap_rel_keep(rel) + rel->impSize;
}

/**
 * AP: copies the REL file src into dst without its relocation table: the sections, then the import table,
 * whose entries (OSLink makes them absolute by adding the module's address) are pointed at the relocation
 * data in the file, made relative to the copy. The file itself is left as it was read: the file manager
 * hands the same cached file to the next fileAllocf of this REL (the next map of the area), so changing
 * it would rebase the next link's imports twice.
 */
static void ap_rel_copy(OSModuleHeader* dst, OSModuleHeader* src) {
    u32 keep = ap_rel_keep(src);
    OSImportInfo* imp = (OSImportInfo*)((u8*)dst + keep);
    u32 i;

    memcpy(dst, src, keep);
    memcpy(imp, (u8*)src + src->impOffset, src->impSize);
    for (i = 0; i < src->impSize / sizeof(OSImportInfo); i++) {
        imp[i].offset = (u32)src + imp[i].offset - (u32)dst;
    }
    dst->impOffset = keep;
    dst->relOffset = (u32)src + src->relOffset - (u32)dst;
}

/**
 * AP: map fixes at the transition (the mod's fixMapProblems). Its nok_00 fix (clear fbatGetPointer()->npc before the
 * intro scene, vanilla story < STG1_01A_PETALBURG_1ST_TIME) is gone: _unload clears it before every map load.
 */
static void ap_fix_map_problems(void) {
    if (!strcmp(_next_map, "rsh_05_a")) {
        // rsh_05_a's second-ride init (rsh_05_a_init_evt_nidome, chosen from GSW(1706) 43 = STG6_54_WELCOME_BACK)
        // takes its doors from the variant flag rsh_01/rsh_04's second-ride inits set; with none set it passes a
        // NULL door table to evt_bero_get_info. The mod set GSW(0) back to STG6_53 (338) for that, which no
        // longer picks the init; variant A, the default of the first-ride init, is set instead
        if (swByteGet(1706) >= 43 && !swGet(GSWF_ID(GSWF_RSH_REVISIT_MAP_A)) && !swGet(GSWF_ID(GSWF_RSH_REVISIT_MAP_B)) &&
            !swGet(GSWF_ID(GSWF_RSH_REVISIT_MAP_C))) {
            swSet(GSWF_ID(GSWF_RSH_REVISIT_MAP_A));
        }
    } else if (!strcmp(_next_map, "aji_13")) {
        evtGetWork()->gwData[11] = 0;
    } else if (!strcmp(_next_map, "las_08")) {
        // AP: the mod's chapter-8 progress byte, 4 = STG8_01_02_LOCK as in las_08 (vanilla: GSW(0) == 385);
        // GSW(1121) is still las_08's corridor counter
        if (swByteGet(1708) == 4 && swByteGet(1121) > 6) {
            swByteSet(1121, 6);
        }
    }
}
static char _next_bero[0x20];

/** Started after loading a save: waits for SEQ_GAME and for the fade to end, then gives Mario back key input. */
static EVT_BEGIN(key_off)
    CALL(evt_seq_wait, SEQ_GAME)
    CALL(evt_fade_end_wait)
    CALL(evt_mario_key_onoff, 1)
    RETURN
EVT_END()

#ifdef AP_MOD
// AP: 32-byte aligned (OSLink fails a module whose bss alignment the buffer doesn't meet; with main.dol's layout moving
// every build, the plain u8 array's placement was luck)
static u8 rel_bss[0xF10] ATTRIBUTE_ALIGN(32);
#else
static u8 rel_bss[0xF10];
#endif
void _load(const char* prevMapName, const char* newMapName, const char* beroName);

static const char mc_tou[4];
static const char mc_tou2[5];
static const char mc_tou_03[7];
static const char mc_rel_fmt[14];
static const char mc_tst[4];
static const char mc_jon[4];

/**
 * Name of the REL to load for the next area: normally its three-letter prefix,
 * but Glitzville (tou) uses the tou2 REL when the current sequence is SEQ_TITLE or the target map is tou_03.
 */
static inline const char* getAreaName(void) {
    const char* area_name = _next_area;
    if (!strcmp(_next_area, mc_tou)) {
        if (seqGetSeq() == SEQ_TITLE) {
            area_name = mc_tou2;
        } else if (!strcmp(_next_map, mc_tou_03)) {
            area_name = mc_tou2;
        }
    }
    // AP: Rogueport's gor_02 and gor_03 are in gor2.rel (ap/rel_splits.json: one REL for all of gor
    // outgrew the others by 100 KiB, and the REL buffer is sized by the largest)
    if (!strcmp(_next_map, "gor_02") || !strcmp(_next_map, "gor_03")) {
        area_name = "gor2";
    }
    // AP: likewise the Great Tree's entrance, Elder's room and mri_08-mri_10 (mri2.rel), and the Glitz Pit's
    // tou_01 (tou3.rel)
    if (!strcmp(_next_map, "mri_00") || !strcmp(_next_map, "mri_01") || !strcmp(_next_map, "mri_08")
        || !strcmp(_next_map, "mri_09") || !strcmp(_next_map, "mri_10")) {
        area_name = "mri2";
    }
    if (!strcmp(_next_map, "tou_01") && seqGetSeq() != SEQ_TITLE) {
        area_name = "tou3";
    }
    return area_name;
}

/**
 * Starts the asynchronous loads of the files every field map needs (not on the dmo, dig, sys and, from JP on, end and
 * gor_10 maps): the window textures (win.tpl) of the current language, Mario's animations, the Nice effect and the
 * battle textures.
 */
static void asyncFiles(void) {
#if VERSION <= VERSION_DEMO_JP
    if (strncmp(_next_map, "dmo", 3) && strncmp(_next_map, "dig", 3) && strncmp(_next_map, "sys", 3)) {
#else
    if (strncmp(_next_map, "dmo", 3) && strncmp(_next_map, "dig", 3) && strncmp(_next_map, "end", 3) &&
        strncmp(_next_map, "sys", 3) && strncmp(_next_map, "gor_10", 6)) {
#endif
        /* Folder name of each language. */
        const char* lang[] = {
            "jp", "us",
#if VERSION >= VERSION_US
            "ge", "fr", "sp", "it", "du"
#endif
        };

#if VERSION >= VERSION_US
        fileAsyncf(FILE_TYPE_TPL, 0, "%s/w/%s/win.tpl", getMarioStDvdRoot(), lang[gp->language]);
#else
        fileAsyncf(FILE_TYPE_TPL, 0, "%s/window/%s/win.tpl", getMarioStDvdRoot(), lang[gp->language]);
#endif
        // BUG (JP and the early demos, fixed in US by these two loads): p_roll and p_slit are not loaded
        // ahead, so the first Tube or Paper Mode on a map loads its animation file through marioPaperOn ->
        // animPaperPoseEntry -> animPoseEntry -> fileAllocf, a synchronous disc read (DVDMgrRead), and that
        // frame stalls until the file is in.
#if VERSION >= VERSION_US
        animGroupBaseAsync("p_roll", 0, 0);
        animGroupBaseAsync("p_slit", 0, 0);
#endif
        animGroupBaseAsync("p_jyabara", 0, 0);
        animGroupBaseAsync("p_kaiten_h", 0, 0);
        animGroupBaseAsync("p_b_st", 0, 0);
        animGroupBaseAsync("OFF_d_maku_up_down", 0, 0);
        effNiceAsync(0);
        fileAsyncf(FILE_TYPE_TPL, 0, "%s/battle/common/battle_common.tpl", getMarioStDvdRoot());
        fileAsyncf(FILE_TYPE_TPL, 0, "%s/battle/audience/audience_normal.tpl", getMarioStDvdRoot());
        fileAsyncf(FILE_TYPE_TPL, 0, "%s/battle/audience/audience_luigi.tpl", getMarioStDvdRoot());
    }
}

/**
 * Enters the map change sequence: stores the target area, map and entrance (bero) names and fades out the ambience.
 * Entering gor_01 rerolls the Rogueport badge shop's bargain and Charlieton stock when BADGESHOP_RESTOCK_PENDING is set;
 * a change from a nonempty map other than gor_01 to another map other than gor_01 sets that flag.
 */
void seq_mapChangeInit(SequenceWork* work) {
    int c0;
    int c1;
    int c2;

    strcpy(_next_area, "");
    strcpy(_next_map, "");
    strcpy(_next_bero, "");
    if (work->mapName) {
        strncpy(_next_area, work->mapName, 3);
        strncpy(_next_map, work->mapName, 0x20);
    }
    if (work->beroName) {
        strncpy(_next_bero, work->beroName, 0x20);
    }
    psndENVOff(PSND_FADEOUT);
    psndENVOff(PSND_FADEOUT | PSND_SLOT(1));
    c0 = strcmp(gp->currentMapName, "");
    c1 = strcmp(gp->currentMapName, "gor_01");
    c2 = strcmp(_next_map, "gor_01");
    if (c0 && c1 && c2) {
        bdsw->restockFlags |= BADGESHOP_RESTOCK_PENDING;
    } else if (!c2 && bdsw->restockFlags & BADGESHOP_RESTOCK_PENDING) {
        badgeShop_bargainGeneration();
        badgeShop_bottakuruGeneration();
        bdsw->restockFlags &= ~BADGESHOP_RESTOCK_PENDING;
    }
}

/** Leaves the map change sequence: resets the GX overflow counter and turns off the lottery debug display. */
void seq_mapChangeExit(SequenceWork* work) {
    GXResetOverflowCount();
    dbg_lotteryinfo = FALSE;
}

/**
 * Map-change state machine: fades out, unloads the old map and area REL, loads the next REL and map,
 * starts the map and NPC initialization scripts, then enters SEQ_GAME (or SEQ_TITLE for a title target).
 * The early demos do not stop SFX, unload the REL inline and do not set the sound mode in step 1;
 * they run psndMapChange right after the unload and do not set the respawn point.
 */
void seq_mapChangeMain(SequenceWork* work) {
#if VERSION <= VERSION_DEMO_JP
    BOOL newarea = strcmp(_next_area, gp->currentAreaName) ? TRUE : FALSE;
#else
    BOOL newarea = strcmp(_next_area, gp->currentAreaName) != 0;
#endif
    const char* area_name;
    EvtWord* evtCode;
    FileEntry* fres;
    BOOL fok;
    MarioWork* mario;
    PartyEntry* party;
    PartyEntry* extraParty;
    switch (work->state) {
        case 0:
            if (strcmp(_next_map, "sys_01") == 0) {
                if (gp->areaFadeOutType != FADE_OUT_BLACK) {
                    fadeEntry(gp->areaFadeOutType, gp->areaFadeOutDuration, (GXColor){0, 0, 0, 0xFF});
                }
                fadeEntry(FADE_OUT_WHITE, 2000, (GXColor){0, 0, 0, 0xFF});
            } else if (!newarea) {
                fadeEntry(gp->mapFadeOutType, gp->mapFadeOutDuration, (GXColor){0, 0, 0, 0xFF});
            } else {
                fadeEntry(gp->areaFadeOutType, gp->areaFadeOutDuration, (GXColor){0, 0, 0, 0xFF});
            }
            gp->mapFadeOutType = FADE_OUT_BLACK;
            gp->mapFadeOutDuration = 300;
            gp->areaFadeOutType = FADE_OUT_BLACK;
            gp->areaFadeOutDuration = 300;
#if VERSION >= VERSION_JP
            psndSFXAllOff();
#endif
            if (!newarea) {
                gp->didAreaChange = FALSE;
            } else {
                gp->didAreaChange = TRUE;
            }
#if VERSION <= VERSION_DEMO_JP
            area_name = getAreaName();
            fileAsyncf(FILE_TYPE_RAW, 0, mc_rel_fmt, getMarioStDvdRoot(), area_name);
            mapPreLoad(_next_map);
#else
            if (strcmp(_next_map, mc_tou_03)) {
                area_name = getAreaName();
                fileAsyncf(FILE_TYPE_RAW, 0, mc_rel_fmt, getMarioStDvdRoot(), area_name);
            }
#endif
            work->state++;
            break;
        case 1:
#if VERSION >= VERSION_JP
            psndSFXAllOff();
#endif
            if (fadeIsFinish()) {
                _relUnLoad();
                _unload(gp->currentMapName, _next_map, _next_bero);
#if VERSION <= VERSION_DEMO_JP
                psndMapChange();
#else
                if (strcmp(_next_map, "dmo_00") && strcmp(_next_map, "title")) {
                    if (OSGetSoundMode() == OS_SOUND_MODE_MONO) {
                        SoundSetOutputMode(SND_OUTPUTMODE_MONO);
                    } else if (gp->soundMode == GW_SOUND_MODE_NO_SURROUND) {
                        SoundSetOutputMode(SND_OUTPUTMODE_STEREO);
                    } else {
                        SoundSetOutputMode(SND_OUTPUTMODE_SURROUND);
                    }
                }
#endif
                work->state++;
            }
            break;
        case 2:
            if (strcmp(_next_map, "title") == 0) {
                strcpy(gp->lastMapBeforeTitle, gp->currentMapName);
                strcpy(gp->currentAreaName, "");
                strcpy(gp->currentMapName, "");
                seqSetSeq(SEQ_TITLE, NULL, NULL);
            } else {
                area_name = getAreaName();
                fres = fileAsyncf(FILE_TYPE_RAW, 0, mc_rel_fmt, getMarioStDvdRoot(), area_name);
                if (fres == NULL) {
                    fok = FALSE;
                } else if ((s32)fres == -1) {
                    fok = TRUE;
                } else {
                    fok = TRUE;
                }
                if (fok) {
                    if (mapPreLoad(_next_map)) {
                        FileEntry* file;
                        FileEntry* relFile = NULL; // AP: the REL's file, until it is linked
                        u32 apRelSize = 0;         // AP: the module's bytes in the buffer, written back once linked
                        area_name = getAreaName();
                        file = fileAllocf(FILE_TYPE_RAW, mc_rel_fmt, getMarioStDvdRoot(), area_name);
                        if (file) {
                            // AP: only the REL's sections (and its small import table) are copied; its relocation
                            // table (a third of the file) is linked from the file, which is freed once the REL is linked
                            OSModuleHeader* rel = (OSModuleHeader*)((smartEntry*)file->data)->address;
                            u32 size = ap_rel_buffer_size(rel);
                            apRelSize = size;
                            if (!strncmp(area_name, mc_tst, 3)) {
                                gp->relocationBase = _mapAlloc(size);
                            } else if (!strncmp(area_name, mc_jon, 3)) {
                                gp->relocationBase = _mapAlloc(size);
                            } else {
                                if (size > AP_REL_BUFFER_SIZE) {
                                    OSPanic(__FILE__, __LINE__, "AP: %s.rel's sections (%d bytes) outgrow the REL buffer (%d)",
                                            area_name, size, AP_REL_BUFFER_SIZE);
                                }
                                gp->relocationBase = gp->mapAlloc;
                            }
                            ap_rel_copy((OSModuleHeader*)gp->relocationBase, rel);
                            relFile = file;
                        }
                        ap_fix_map_problems(); // AP
                        if (gp->relocationBase) {
                            // Not a bug for the shipped RELs, but fragile: rel_bss is a fixed 0xF10-byte buffer and only 0x3C4
                            // bytes are cleared, the REL's bssSize and bssAlign are not checked against it, and OSLink's result is
                            // ignored. A modified REL with a larger bss or a stricter bss/module alignment fails to link (or
                            // overruns rel_bss) and its prolog is still called. gp->relocationBase itself is always 0x20-aligned.
#ifdef AP_MOD
                            {
                                // AP: the module's whole bss cleared and checked against the buffer, and a failed
                                // link stops here with its reason instead of running an unlinked prolog
                                OSModuleHeader* mod = (OSModuleHeader*)gp->relocationBase;
                                if (mod->bssSize > sizeof(rel_bss) || mod->bssAlign > 32) {
                                    OSPanic(__FILE__, __LINE__, "AP: %s.rel's bss (%d bytes, align %d) doesn't fit rel_bss",
                                            area_name, mod->bssSize, mod->bssAlign);
                                }
                                memset(rel_bss, 0, sizeof(rel_bss)); // AP: all of it, not only the module's bss or 0x3C4
                                if (!OSLink(gp->relocationBase, rel_bss)) {
                                    OSPanic(__FILE__, __LINE__, "AP: OSLink failed for %s.rel", area_name);
                                }
                            }
#else
                            memset(rel_bss, 0, 0x3c4);
                            OSLink(gp->relocationBase, rel_bss);
#endif
                            if (relFile) {
                                // AP: area RELs import only themselves and main.dol, so nothing reads the import
                                // table after the link (OSLinkFixed's cut): the file can go
                                ((OSModuleHeader*)gp->relocationBase)->impSize = 0;
                                fileFree(relFile);
                            }
                            // AP: the module is copied in by the CPU (ap_rel_copy) and OSLink writes back only its
                            // executable sections, so its data can sit in the CPU cache while RAM still holds the
                            // previous area's bytes. The GPU reads RAM, and an area's data has display lists and
                            // vertex arrays (mri_puni's shadow_dl, punidrv's tables): written back here so its first
                            // draws read them. Vanilla's copy of the whole file, relocation table last, pushed the
                            // data out of the cache in passing; Dolphin has no cache.
                            if (apRelSize != 0) {
                                DCFlushRange(gp->relocationBase, apRelSize);
                            }
                            ((void (*)(void))((OSModuleHeader*)gp->relocationBase)->prolog)();
                        }
                        _load(gp->currentMapName, _next_map, _next_bero);
                        work->state++;
                    }
                }
            }
            break;
        case 3:
            if (setupDataCheck()) {
                if (psndGetFlag() & PSND_FLAG_BGM_WAIT_0) {
                    if (psndBGMPlayTime(0) < 3000) {
                        break;
                    }
                    psndClearFlag(PSND_FLAG_BGM_WAIT_0);
                }
                if (psndGetFlag() & PSND_FLAG_BGM_WAIT_1) {
                    if (psndBGMPlayTime(1) < 3000) {
                        break;
                    }
                    psndClearFlag(PSND_FLAG_BGM_WAIT_1);
                }
                setupDataBase(_next_area, _next_map);
#if VERSION >= VERSION_JP
                psndMapChange();
#endif
                evtCode = mapDataPtr(_next_map)->eventAddr;
                if (evtCode) {
                    gp->mapEventId = evtEntry(evtCode, 0, 0)->eventId;
                } else {
                    gp->mapEventId = 0;
                }
                work->state++;
            }
            break;
        case 4:
            if (gp->mapEventId == 0) {
                camCtrlOn(CAMERA_3D);
                work->state++;
            } else if (!evtCheckID(gp->mapEventId)) {
                camCtrlOn(CAMERA_3D);
                gp->mapEventId = 0;
                work->state++;
            }
            break;
        case 5:
            npcExecAllInitEvt();
            work->state++;
            break;
        case 6:
            if (!(camGetPtr(CAMERA_2D)->flags & CAMERA_FLAG_LETTER_BOX_OFF) && !(bero_get_BeroEXEC() & BERO_EXEC_BUSY) &&
                (!marioChkKey() || !marioChkCtrl())) {
                camGetPtr(CAMERA_2D)->flags |= (CAMERA_FLAG_LETTER_BOX | CAMERA_FLAG_LETTER_BOX_INSTANT);
            }
            if (npcWaitAllInitEvtEnd()) {
                npcExecAllReglEvt();
                work->state++;
            }
            break;
        case 7:
            asyncFiles();
            if (gp->flags & GW_FLAG_SAVE_LOADED) {
                mario = marioGetPtr();
                party = partyGetPtr(marioGetPartyId());
                extraParty = partyGetPtr(marioGetExtraPartyId());
                switch (swByteGet(GSW_ID(GSW_SAVE_RESUME_POINT))) {
                case 0:
                    mario->position = gp->savePlayerPos;
                    evt_cam_road_reset(0, 0);
                    if (party) {
                        party->position = gp->savePlayerPos;
                        party->position.x += 30.0f * (f32)cos(camGetPtr(CAMERA_3D)->viewYaw);
                        party->position.z += 30.0f * (f32)sin(camGetPtr(CAMERA_3D)->viewYaw);
                    }
                    if (extraParty) {
                        extraParty->position = gp->savePlayerPos;
                        extraParty->position.x += -30.0f * (f32)cos(camGetPtr(CAMERA_3D)->viewYaw);
                        extraParty->position.z += 30.0f * (f32)sin(camGetPtr(CAMERA_3D)->viewYaw);
                    }
#if VERSION <= VERSION_DEMO_JP
                    if (!strcmp(gp->currentMapName, "dou_05") && party) {
                        party->position = mario->position;
                        party->position.x -= 30.0f;
                        if (extraParty) {
                            extraParty->position = party->position;
                            extraParty->position.x -= 30.0f;
                        }
                    }
#else
                    if (!strcmp(gp->currentMapName, "dou_05") || !strcmp(gp->currentMapName, "gor_01") ||
                        !strcmp(gp->currentMapName, "muj_10") || !strcmp(gp->currentMapName, "tik_07")) {
                        mario->position.x -= 5.0f;
                        if (party) {
                            party->position = mario->position;
                            party->position.x -= 30.0f;
                            if (extraParty) {
                                extraParty->position = party->position;
                                extraParty->position.x -= 30.0f;
                            }
                        }
                    }
                    marioSetBottomlessRespawnPos(mario->position.x, 10.0f + mario->position.y, mario->position.z);
#endif
                    marioKeyOff();
                    evtEntryType(key_off, 0, 0, 0);
                    break;
                default:
                    fadeEntry(FADE_CURTAIN_SIDES_A2, 0, (GXColor){0, 0, 0, 0});
                    break;
                }
                statusWinForceUpdate();
                gp->flags &= ~GW_FLAG_SAVE_LOADED;
                marioStSystemLevel(0);
            }
            marioEntry();
            seqSetSeq(SEQ_GAME, NULL, NULL);
            break;
            }
    }

    /**
     * Tears down the current map: resets Mario, the map, NPCs, map objects, effects, windows,
     * events and other field drivers, stops rumble, frees map-lifetime memory,
     * and clears the area-local LSW/LSWF flags on an area change.
     * Also resets the fade (closing the curtain) unless coming from the load or title sequence
     * or from sys_00/sys_01/dig_00.
     */
    void _unload(const char* prevMap, const char* nextMap, const char* bero) {
        BOOL swReinit = FALSE;
        int i;

        if (prevMap && nextMap && strncmp(prevMap, nextMap, 3)) {
            swReinit = TRUE;
    }
    marioReInit();
    marioInitCamId();
    mapUnLoad();
    npcReset(0);
#ifdef AP_MOD
    // AP: the last talked-to/battled NPC belongs to the map being left; mot_talk would pose Mario from that slot
    fbatGetPointer()->npc = NULL;
#endif
    extReset();
    mobjReset(0);
    offscreenReset(0);
    imgAutoRelease(0);
    effAutoRelease(0);
    animPoseAutoRelease(0);
    evtmgrReInit();
    caseReInit();
    itemReInit();
    iconReInit();
    windowReInit();
    winReInit();
    statusWinReInit();
    bgReInit();
    winMgrReInit();
    if (seqGetPrevSeq() != SEQ_LOAD && seqGetPrevSeq() != SEQ_TITLE && strcmp(prevMap, "sys_00") &&
        strcmp(prevMap, "sys_01") && strcmp(prevMap, "dig_00")) {
        fadeReset(1);
        gp->flags &= ~GW_FLAG_CURTAIN_OPEN;
    }
    for (i = 0; i < 4; i++) {
        padRumbleHardOff(i);
    }
    if (swReinit) {
        swReInit();
    }
    memClear(HEAP_MALLOC);
    memClear(HEAP_EXT);
    smartAutoFree(SMART_GROUP_MAP);
    nanNPCWork = NULL;
}

/**
 * Loads the next map and its messages, setup data and background (dmo_00 uses the gor_01 map),
 * then places Mario: at the saved position after loading a save,
 * else on the ground just inside the entrance (bero) whose name starts with a compass direction,
 * else at the origin. Syncs the camera to him afterwards.
 */
void _load(const char* prevMapName, const char* newMapName, const char* beroName) {
    MapData* map;
    char mapFile[64];
    CameraParams roadOut;
    MarioWork* mw;
    CameraEntry* cam;

#ifdef AP_MOD
    ap_seq_BeforeLoad(); // AP: the per-map resets (include/ap/seq.h)
#endif
    map = mapDataPtr(newMapName);
    strcpy(gp->beroEnterName, beroName ? beroName : "");
    strcpy(gp->currentMapName, map->mapName);
    strncpy(gp->currentAreaName, map->mapName, 3);
    if (!strcmp(newMapName, "dmo_00")) {
        mapLoad("gor_01");
    } else {
        mapLoad(map->mapName);
    }
    camCtrlOff(CAMERA_3D);
    if (gp->debugBattle) {
        msgLoad("gon_11", 0);
    } else {
        memset(mapFile, 0, sizeof(mapFile));
        strncpy(mapFile, map->mapName, 6);
        msgLoad(mapFile, 0);
    }
    setupDataLoad(map->mapName);
#if VERSION <= VERSION_DEMO_JP
    sprintf(mapFile, "./bg/%s.tpl", newMapName);
#else
    sprintf(mapFile, "./b/%s.tpl", newMapName);
#endif
    bgEntry(mapFile);
    if (gp->flags & GW_FLAG_SAVE_LOADED) {
        MarioWork* mario;
        PartyEntry* party;
        PartyEntry* extraParty;

        mario = marioGetPtr();
        party = partyGetPtr(marioGetPartyId());
        extraParty = partyGetPtr(marioGetExtraPartyId());
        mario->camTarget = mario->position = gp->savePlayerPos;
        camRoadReset();
        camShiftReset();
        if (party) {
            party->position = gp->savePlayerPos;
        }
        if (extraParty) {
            extraParty->position = gp->savePlayerPos;
        }
    } else {
        Vec pos;
        f32 hx, hy, hz;
        f32 dist;
        f32 nx, ny, nz;
        f32 ang;
        int i;
        static const char* dir_str[8] = {"e", "ne", "n", "nw", "w", "sw", "s", "se"};
        if (beroName) {
            dist = 100000.0f;
            hitObjGetPos(beroName, &pos);
            for (i = 0; i < 8; i++) {
                if (!strncmp(dir_str[i], beroName, strlen(dir_str[i]))) {
                    ang = 3.141592f * (2.0f * (f32)i) / 8.0f;
                    pos.x += -30.0f * (f32)cos(ang);
                    pos.z += 30.0f * (f32)sin(ang);
                    break;
                }
            }
            if (i < 8) {
                hz = 0.0f;
                hy = 0.0f;
                hx = 0.0f;
                if (hitCheckFilter(NULL, pos.x, 10.0f + pos.y, pos.z, 0.0f, -1.0f, 0.0f, &hx, &hy, &hz, &dist, &nx, &ny, &nz)) {
                    Vec t = {0.0f, 0.0f, 0.0f};
                    t.x = hx;
                    t.y = hy;
                    t.z = hz;
                    marioGetPtr()->position = t;
                } else {
                    Vec t = {0.0f, 0.0f, 0.0f};
                    marioGetPtr()->position = t;
                }
            } else {
                Vec t = {0.0f, 0.0f, 0.0f};
                marioGetPtr()->position = t;
            }
        } else {
            Vec t = {0.0f, 0.0f, 0.0f};
            marioGetPtr()->position = t;
        }
    }
    mw = marioGetPtr();
    cam = camGetPtr(CAMERA_3D);
    cam->marioPos.x = mw->position.x;
    cam->marioPos.y = 0.01f + mw->position.y;
    cam->marioPos.z = mw->position.z;
    cam->marioAt.x = cam->marioPos.x;
    cam->marioAt.y = cam->marioPos.y;
    cam->marioAt.z = cam->marioPos.z;
    mw->camTarget = mw->position;
    camRoadReset();
    camShiftReset();
    if (cam->flags & CAMERA_FLAG_ROAD) {
        camRoadMain(&roadOut, 1.0f + cam->marioPos.x, 1.0f + cam->marioPos.y, 1.0f + cam->marioPos.z,
                    1.0f + cam->marioAt.x, 1.0f + cam->marioAt.y, 1.0f + cam->marioAt.z, 0.0f);
    }
#ifdef AP_MOD
    ap_seq_AfterLoad(); // AP: the mod's message tables (include/ap/seq.h)
#endif
}

#if VERSION <= VERSION_DEMO_JP
static const char mc_tou2[] = "tou2";
#endif
static const char mc_tou_03[] = "tou_03";
static const char mc_rel_fmt[] = "%s/rel/%s.rel";

/**
 * Names the map change compares and builds with: Glitzville and the tou2 REL it switches to for tou_03,
 * the area REL path, and the test (tst) and Pit of 100 Trials (jon) areas, whose REL gets its own buffer.
 */
static const char mc_tou[] = "tou";
#if VERSION >= VERSION_JP
static const char mc_tou2[] = "tou2";
#endif
static const char mc_tst[] = "tst";
static const char mc_jon[] = "jon";

/** Unlinks the current area REL after running its epilog, freeing its buffer when it was not the shared map buffer. */
void _relUnLoad(void) {
    if (gp->relocationBase) {
        ((void (*)(void))((OSModuleHeader*)gp->relocationBase)->epilog)();
        OSUnlink(gp->relocationBase);
        if (gp->relocationBase != gp->mapAlloc) {
            _mapFree(gp->relocationBase);
        }
        gp->relocationBase = NULL;
    }
}
