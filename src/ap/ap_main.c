// AP: the AP code's boot and per-frame update (include/ap/main.h). Ported from TTYDAP
// rel/source/mod.cpp (updateEarly, draw), init/main.cpp (initMain), init/OWR.cpp (the OWR constructor:
// ApplyMainAssemblyPatches, ApplyItemDataTablePatches, the client mailboxes) and OWR.cpp (OWR::Update).

#include "ap/main.h"
#include "ap/boss_preview.h"
#include "ap/client_teleport.h"
#include "ap/deathlink.h"
#include "ap/error.h"
#include "ap/field_enemy.h"
#include "ap/ghosts.h"
#include "ap/item_data.h"
#include "ap/items.h"
#include "ap/rta.h"
#include "ap/screens.h"
#include "ap/seq.h"
#include "ap/sound.h"
#include "ap/state.h"
#include "ap/tracker.h"
#include "ap/unit_packs.h"
#include "ap/util.h"
#include "ap/prof.h"
#include "driver/dispdrv.h"
#include "driver/seqdrv.h"
#include "driver/swdrv.h"
#include "manager/fontmgr.h"
#include "mario/mario.h"
#include "mario/mario_pouch.h"


void ap_main_Init(void) {
    // The state first (StateManager's constructor ran inside the Mod object's, before OWR's), then the error notes
    ap_state_Init();
    ap_error_Init();

    // The OWR constructor: the boot-time data, then the client mailboxes
    ap_sound_ShuffleMusic();
    ap_screens_InitMarkers();
    ap_item_data_Apply();
    ap_client_teleport_Init();

    ap_unit_packs_InitStubs(); // before any area REL: their battle groups point at the stubs
    ap_ghosts_Init();          // multiplayer: the client sends peers only with the Multiplayer option on

    // The font early (fontmgrTexSetup runs once only: fontmgr.c)
    fontmgrTexSetup();
}

/** The error notes, over everything. */
static void drawErrors(CameraId cameraId, void* param) {
    (void)cameraId;
    (void)param;
    ap_error_DrawMessages();
}

/** OWR::Update. */
static void update(void) {
    ApState* st = ap_state();
    APSettings* settings = st->apSettings;
    u8 count;
    s32 i;

    ap_rta_Update();
    ap_boss_preview_Update();
    ap_field_enemy_Update();
    ap_client_teleport_Update();

    // The Return Pipe and the Save Block key item are always in the bag
    if (ap_checkIfInGameNotBattle() && swByteGet(AP_GSW(0)) != 0 && marioGetPtr()->characterId == CHARACTER_MARIO) {
        if (!ap_items_ContainsKeyItem(ITEM_GOLDBOB_GUIDE_3_UNUSED)) {
            pouchGetItem(ITEM_GOLDBOB_GUIDE_3_UNUSED);
        }
        if (!ap_items_ContainsKeyItem(ITEM_TRIPLE_DIP)) {
            pouchGetItem(ITEM_TRIPLE_DIP);
        }
    }

    settings->inGame = (u8)ap_checkIfInGame();
    count = 0;
    for (i = ITEM_DIAMOND_STAR; i <= ITEM_CRYSTAL_STAR; i++) {
        if (pouchCheckItem(i) > 0) {
            count++;
        }
    }
    settings->collectedStars = count;
    if (settings->collectedStars >= settings->palaceStars && swByteGet(AP_GSW(8)) == 0) {
        if (settings->cutsceneSkip) {
            swByteSet(AP_GSW(8), 2);
        }
    }

    ap_deathlink_Update();

    // The goal's deferred ending: waits for pickups and cutscenes to release Mario (the chest's parent event too;
    // SEQ_GAME alone is also true during the get animation) and marks it done only when the change is safe
    if (ap_checkIfInGameNotBattle() && marioChkKey() != 0 && !marioCtrlOffChk() && !st->starItemPtr &&
        swGet(6121) == 1 && swGet(6120) != 1) {
        swSet(6120);
        swClear(6121); // the deferral is used up
        seqSetSeq(SEQ_MAP_CHANGE, "end_00", NULL);
    }

    // Boggly Woods' story once the Great Tree is open
    if (swByteGet(AP_GSW(13)) >= 1 && swByteGet(AP_GSW(2)) < 8) {
        swByteSet(AP_GSW(2), 8);
    }

    ap_seq_NewFileSetup();
    ap_items_ReceiveItems();
    ap_items_DrainReceivedFlags();
    ap_items_UpdateIngredientToast();
    ap_items_UpdateReceivedItemFeed();

    // The run timer in the corner while playing; the final time and the seed over the credits
    ap_rta_Draw();
}

void ap_main_StMain(void) {
    static u8 heapCheckFrames;

    // The heap integrity check walks every block of the default, smart and map heaps (~750): once a second is enough
    // to put a corruption on screen
    if (++heapCheckFrames >= 60) {
        heapCheckFrames = 0;
        ap_error_CheckHeaps();
    }
    update();
    ap_tracker_PanelOverlayTick();
    ap_ghosts_UpdateAll();
    ap_prof_Update();  // the frame profiler, L+R+Z (include/ap/prof.h)

    dispEntry(CAMERA_DEBUG_3D, 0.0f, DISP_MODE_ALPHA_TEST, drawErrors, NULL);
    dispEntry(CAMERA_3D, 0.0f, DISP_MODE_ALPHA_TEST, ap_ghosts_DrawAll, NULL);
    dispEntry(CAMERA_DEBUG_3D, 100.0f, DISP_MODE_ALPHA_TEST, ap_ghosts_DrawNameTagsAll, NULL);
    dispEntry(CAMERA_DEBUG_3D, 200.0f, DISP_MODE_ALPHA_TEST, ap_ghosts_DrawLobbyHud, NULL);
}
