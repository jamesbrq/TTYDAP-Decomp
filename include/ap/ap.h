// Archipelago (AP) randomizer support shared by the units the mod rewrites.
//
// The AP patcher (worlds/ttyd/Rom.py) writes the seed's settings into main.dol so they sit at
// 0x80003220 in memory (AP_SETTINGS_ADDR) and the client reads and writes bytes of it there; the offset checks in
// include/ap/state.h keep this layout in step with Rom.py's.
//
// The mod also keeps the story progress per area in save bytes GSW(1700) and up instead of
// GSW_STORY_PROGRESS, so the rewritten scripts test those bytes. Their numbering follows the mod.

#pragma once

#include <dolphin/types.h>
#include "mario/mario_pouch.h"
#include "driver/swdrv.h"

typedef struct APSettings {
    u8 palaceStars;          // 0x0
    u8 startingPartner;      // 0x1
    u8 yoshiColor;           // 0x2
    u8 apEnabled;            // 0x3
    char* yoshiName;         // 0x4
    u8 inGame;               // 0x8
    u8 palaceSkip;           // 0x9
    u8 openWestside;         // 0xA
    u8 peekaboo;             // 0xB
    u8 intermissions;        // 0xC
    u8 startingHP;           // 0xD
    u8 startingFP;           // 0xE
    u8 startingBP;           // 0xF
    u8 runFill;              // 0x10
    u8 requiredStars[7];     // 0x11
    u8 tattlesanity;         // 0x18
    u8 fastTravel;           // 0x19
    u8 touConditions;        // 0x1A
    u8 collectedStars;       // 0x1B
    u8 cutsceneSkip;         // 0x1C
    u8 remoteShopRewards;    // 0x1D
    u8 startingLevel;        // 0x1E
    u8 deathLinkTriggered;   // 0x1F
    u8 deathLinkSent;        // 0x20
    u8 music;                // 0x21
    u8 blockVisibility;      // 0x22
    u8 firstAttack;          // 0x23
    u32 musicSeed;           // 0x24
    u8 goalStars;            // 0x28
    u8 goal;                 // 0x29
    u8 starShuffle;          // 0x2A
    u8 dazzle;               // 0x2B
    u8 entranceRandomizer;   // 0x2C
    u8 shopPurchaseLimit;    // 0x2D
    u8 grubbaBribeDirection; // 0x2E
    u8 grubbaBribeCost;      // 0x2F
    u8 bluePipeToggle;       // 0x30
    u8 enemyRandomizer;      // 0x31
    u8 enemyStatScaling;     // 0x32
    u8 reserved[5];          // 0x33
    u8 badgeBP;              // 0x38
    u8 badgeFP;              // 0x39
    u8 partnerFP;            // 0x3A
    u8 bossRandomizer;       // 0x3B
    void* ghostState;        // 0x3C
    u8 yoshiNameBuffer[32];  // 0x40
    u8 bossStatScaling;      // 0x60
    u8 consoleModeUnused;    // 0x61 (console mode is gone: always the 24 MB console)
    u8 moonSpeed;            // 0x62
    u8 troubles;             // 0x63
    u8 bossScalingNerfs;     // 0x64
    u8 cooksanity;           // 0x65
    u8 goalRecipes;          // 0x66
    u8 epilogueSkip;         // 0x67
    u32 patchTimeGC;         // 0x68
    u8 rtaTimer;             // 0x6C
    u8 tracker;              // 0x6D
    u8 mirrorMode;           // 0x6E
    u8 panelHints;           // 0x6F
    u16 expMultiplier;       // 0x70
    u16 startingCoins;       // 0x72
    u8 marioHatColor[3];     // 0x74 RGB of the cap and shirt, with marioColorFlags & 1 (TTYDAP GhostPeers recolour)
    u8 marioPantsColor[3];   // 0x77 RGB of the overalls, with marioColorFlags & 2
    u8 marioColorFlags;      // 0x7A
    u8 pad_7b;               // 0x7B
    u8 tattleKeepsTurn;      // 0x7C Goombella's tattle doesn't use her move (unit_party_christine.c)
    u8 keepCoinsWhenFleeing; // 0x7D no coin drop after running from a field battle (npcdrv.c fbatBattleMode)
    u8 pitBumpAttack;        // 0x7E Bump / First Attack skip Pit battles too (npcdrv.c fbatBattleMode)
    u8 tubeWithoutPaper;     // 0x7F Tube Mode from stand / walk without the Paper Curse (mario_motion.c)
    u8 fasterMario;          // 0x80 walk 1.5, run 3.375 (vanilla 1.0 / 2.25), every frame (mario.c marioMain)
    u8 pad_81[3];            // 0x81
} APSettings;

#define AP_SETTINGS ((volatile APSettings*)0x80003220)

// The mod's story progress bytes: GSW(1700 + n) (see above)
#define AP_GSW(n) (1700 + (n))
// The recipe log's obtained flags: the mod's recipe check flags GSWF(6400 + recipe index) instead of
// the cooked-dish flags (GSWF_RECIPE_FOUND_BASE), so a recipe counts once its check is sent
#define AP_GSWF_RECIPE_BASE 6400

// The buffer an area REL is loaded into (gp->mapAlloc; jon and tst use the map heap): its sections and
// import table, its relocation table is linked from the file (seq_mapchange.c ap_rel_copy). Sized from
// the build's largest area REL (include/ap/rel_buffer.h, ap/tools/rel_buffer.py; vanilla's 670 KiB held
// whole RELs). seq_mapChangeMain stops with a message if an area REL ever outgrows it.
#include "ap/rel_buffer.h"
#define AP_REL_BUFFER_SIZE (AP_REL_BUFFER_KIB * 1024)

// Item ids the mod gives a new meaning
#define ITEM_AP_WALRUS_WHISKERS ITEM_STAR_STONE_UNUSED // 0x69: the item Sailor Bob-omb A's trouble asks for

// Offsets into APSettings for scripts (ap_evt_get_setting)
#define AP_SETTING_CUTSCENE_SKIP 0x1C
#define AP_SETTING_BOSS_RANDOMIZER 0x3B
#define AP_SETTING_EPILOGUE_SKIP 0x67
#define AP_SETTING_GOAL 0x29
#define AP_SETTING_DAZZLE 0x2B
#define AP_SETTING_BLUE_PIPE_TOGGLE 0x30
#define AP_SETTING_ENEMY_RANDOMIZER 0x31
#define AP_SETTING_TROUBLES 0x63
#define AP_SETTING_COOKSANITY 0x65

// The Crystal Stars Mario has (items 0x72 to 0x78): the mod's "chapters cleared"
static inline s32 apStarsOwned(void) {
    s32 n = 0;
    s32 i;
    for (i = 0; i < 7; i++) {
        if (pouchCheckItem(0x72 + i)) n++;
    }
    return n;
}

// The sum of the mod's progress bytes GSW(1700) to GSW(1720): the story progress the info shop, the
// fortune teller and the notice board rank their entries by
static inline s32 apProgressSum(void) {
    s32 n = 0;
    s32 i;
    for (i = 0; i <= 20; i++) n += swByteGet(AP_GSW(i));
    return n;
}
