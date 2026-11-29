// AP: the enemy and boss randomizers' per-unit tables (include/ap/unit_stats.h; ap/archive/PLAN-mod-port.md phase 8b).
// Ported from TTYDAP rel/source/ttyd/battle_unit.cpp and the inline helpers of rel/include/ttyd/battle_unit.h.

#include "ap/unit_stats.h"
#include <stddef.h>

static const ApChapterStats chapterStats[] = {
    {AP_REL_AJI, 9, 28},
    {AP_REL_BOM, 9, 26},
    {AP_REL_DOU, 8, 10},
    {AP_REL_EKI, 8, 23},
    {AP_REL_GON, 4, 8},
    {AP_REL_GRA, 6, 15},
    {AP_REL_HEI, 4, 7},
    {AP_REL_JIN, 6, 16},
    {AP_REL_LAS, 10, 30},
    {AP_REL_MOO, 9, 28},
    {AP_REL_MRI, 5, 11},
    {AP_REL_MUJ, 7, 20},
    {AP_REL_PIK, 8, 24},
    {AP_REL_TIK, 2, 6},
    {AP_REL_TOU, 6, 13},
    {AP_REL_TOU2, 6, 13},
    {AP_REL_WIN, 5, 10},
};

typedef struct AtkEntry {
    s32 unitType;
    s32 atk;
} AtkEntry;

static const AtkEntry bossAtk[] = {
    {0x06, 1}, {0x07, 3}, {0x08, 1}, {0x14, 1}, {0x17, 5}, {0x21, 1},
    {0x22, 2}, {0x3F, 3}, {0x40, 4}, {0x41, 4}, {0x4C, 4}, {0x4D, 4},
    {0x4F, 4}, {0x5D, 4}, {0x63, 3}, {0x6B, 5}, {0x79, 6}, {0x84, 8},
    {0x87, 6}, {0x90, 7}, {0x92, 7}, {0x94, 7}, {0x95, 7}, {0xAB, 8},
};

static const AtkEntry enemyAtk[] = {
    {0x01, 1}, {0x02, 1}, {0x03, 2}, {0x04, 1},
    {0x05, 1}, {0x07, 3}, {0x0B, 4}, {0x0C, 4},
    {0x0E, 2}, {0x0F, 2}, {0x10, 1}, {0x11, 2},
    {0x12, 1}, {0x13, 1}, {0x14, 1}, {0x15, 1},
    {0x16, 3}, {0x18, 2}, {0x19, 2}, {0x1A, 2},
    {0x1B, 2}, {0x1C, 3}, {0x1D, 2}, {0x24, 1},
    {0x25, 2}, {0x26, 2}, {0x27, 3}, {0x28, 2},
    {0x29, 3}, {0x2A, 2}, {0x2B, 2}, {0x2C, 2},
    {0x2D, 3}, {0x2E, 3}, {0x2F, 3}, {0x30, 3},
    {0x31, 4}, {0x33, 4}, {0x35, 4}, {0x37, 6},
    {0x38, 4}, {0x39, 2}, {0x3A, 3}, {0x3B, 5},
    {0x3C, 5}, {0x3D, 4}, {0x3E, 4}, {0x42, 2},
    {0x43, 2}, {0x44, 3}, {0x45, 2}, {0x46, 2},
    {0x47, 3}, {0x48, 3}, {0x49, 3}, {0x4A, 3},
    {0x4B, 3}, {0x54, 3}, {0x55, 4}, {0x56, 3},
    {0x57, 3}, {0x58, 3}, {0x59, 3}, {0x5B, 4},
    {0x5C, 2}, {0x67, 4}, {0x68, 4}, {0x69, 3},
    {0x6A, 5}, {0x70, 4}, {0x71, 5}, {0x72, 5},
    {0x73, 4}, {0x75, 3}, {0x76, 0}, {0x77, 4},
    {0x78, 5}, {0x7B, 4}, {0x7C, 5}, {0x7E, 6},
    {0x7F, 6}, {0x80, 5}, {0x81, 5}, {0x82, 5},
    {0x83, 5}, {0x99, 3}, {0x9A, 3}, {0x9B, 4},
    {0x9C, 4}, {0x9D, 4}, {0x9E, 5}, {0x9F, 5},
    {0xA0, 6}, {0xA1, 6}, {0xA2, 9}, {0xA3, 7},
    {0xA4, 7}, {0xA5, 8}, {0xA6, 8}, {0xA7, 6},
    {0xA8, 4}, {0xA9, 8},
};

#define COUNT(a) ((s32)(sizeof(a) / sizeof((a)[0])))

static s32 findAtk(const AtkEntry* table, s32 count, s32 unitType) {
    s32 i;

    for (i = 0; i < count; i++) {
        if (table[i].unitType == unitType) {
            return table[i].atk;
        }
    }
    return -1;
}

s32 ap_unit_stats_GetBossAtk(s32 unitType) {
    return findAtk(bossAtk, COUNT(bossAtk), unitType);
}

s32 ap_unit_stats_GetEnemyAtk(s32 unitType) {
    return findAtk(enemyAtk, COUNT(enemyAtk), unitType);
}

const ApChapterStats* ap_unit_stats_GetBattleStats(u32 rel) {
    s32 i;

    for (i = 0; i < COUNT(chapterStats); i++) {
        if (chapterStats[i].rel == rel) {
            return &chapterStats[i];
        }
    }
    return NULL;
}

f32 ap_unit_stats_GetEnemyYPosition(u8 id) {
    switch (id) {
        // Paragoombas: Paragoomba, H. Paragoomba, Paragloomba
        case 0x02:
        case 0x43:
        case 0x9A:
        // Paratroopas: Paratroopa, KP Paratroopa, S. Paratroopa, D. Paratroopa
        case 0x0F:
        case 0x26:
        case 0x30:
        case 0x9D:
        // Lakitus: Lakitu, Dark Lakitu
        case 0x28:
        case 0x9F:
        // Parabuzzies: Parabuzzy, S. Parabuzzy
        case 0x59:
        case 0x69:
        // Pider
        case 0x1B:
        // Puffs: Dark Puff, Ruff Puff, Ice Puff, Poison Puff
        case 0x18:
        case 0x67:
        case 0x70:
        case 0xA6:
        // Lava Bubble / Embers: Ember, Lava Bubble, Phantom Ember
        case 0x54:
        case 0x55:
        case 0x7C:
        // Yuxes: Yux, Z-Yux, X-Yux
        case 0x1D:
        case 0x73:
        case 0x75:
            return 40.0f;

        // Swoopers: Swooper, Swoopula, Swampire
        case 0x4A:
        case 0x7B:
        case 0xA7:
            return 130.0f;

        // Atomic Teresa
        case 0x4C:
            return 20.0f;

        // Smorg (moamoa)
        case 0x6B:
            return -20.0f;

        default:
            return 0.0f;
    }
}

f32 ap_unit_stats_GetEnemyXPosition(u8 id, f32 defaultX) {
    switch (id) {
        case 0x08: return 122.0f; // gesso
        case 0x14: return 125.0f; // gold_chorobon
        case 0x17: return 365.0f; // gonbaba
        case 0x21: return 55.0f;  // vivian
        case 0x4C: return 70.0f;  // atmic_teresa
        case 0x5D: return 146.0f; // cortez
        case 0x63: return 160.0f; // kanbu3
        case 0x64: return 80.0f;  // gundan_zako_group1
        case 0x6B: return 70.0f;  // moamoa
        case 0x84: return 365.0f; // bunbaba
        case 0x87: return 55.0f;  // rampell_las
        case 0xAB: return 365.0f; // zonbaba

        case 0x06: // kanbu1
        case 0x07: // monban
        case 0x22: // magnum_battender
        case 0x3F: // koopa_tou
        case 0x40: // champion
        case 0x41: // macho_gance
        case 0x4D: // ramper
        case 0x4F: // faker_mario
        case 0x79: // magnum_battender_mkII
        case 0x90: // koopa_las
        case 0x92: // batten_leader
        case 0x94: // black_peach_1
        case 0x95: // black_peach_2
            return 90.0f;

        default: return defaultX;
    }
}

const char* ap_unit_stats_GetBossMsgMap(u8 id) {
    switch (id) {
        // gor
        case 0x06: return "gor_00"; // kanbu1
        case 0x07: return "gor_02"; // monban

        // tik
        case 0x08:                  // gesso
        case 0x09:                  // gesso_left_arm
        case 0x0A: return "tik_02"; // gesso_right_arm

        // hei
        case 0x14:                  // gold_chorobon
        case 0x15: return "hei_10"; // chorobon_gundan

        // gon
        case 0x17: return "gon_11"; // gonbaba

        // win
        case 0x1F:                  // majolyne
        case 0x20:                  // marilyn
        case 0x21: return "win_00"; // vivian

        // mri
        case 0x22:                  // magnum_battender
        case 0x23: return "mri_01"; // rocket_punch

        // tou
        case 0x3D:                  // iron_sinemon
        case 0x3E:                  // iron_sinemon2
        case 0x3F:                  // koopa_tou
        case 0x40:                  // champion
        case 0x41: return "tou_03"; // macho_gance

        // jin
        case 0x4C: return "jin_00"; // atmic_teresa
        case 0x4D:
        case 0x4F: return "jin_04"; // rampell

        // muj
        case 0x5D:                  // cortez
        case 0x5E:                  // honeduka
        case 0x5F:                  // cortez_claw
        case 0x60:                  // cortez_rapier
        case 0x61:                  // cortez_sword
        case 0x62: return "muj_12"; // cortez_saber
        case 0x63:                  // kanbu3
        case 0x64:                  // gundan_zako_group1
        case 0x65:                  // gundan_zako_group2
        case 0x66: return "muj_00"; // gundan_zako_group3

        // rsh
        case 0x6B:                  // moamoa
        case 0x6C:                  // moamoa_tentacle_c
        case 0x6D:                  // moamoa_tentacle_b
        case 0x6E:                  // moamoa_tentacle_a
        case 0x6F: return "rsh_06"; // moamoa_mouth

        // aji
        case 0x79:                  // magnum_battender_mkII
        case 0x7A: return "aji_14"; // rocket_punch_mkII

        // las
        case 0x84: return "las_26"; // bunbaba
        case 0x85:                  // majolyne_las
        case 0x86:                  // marilyn_las
        case 0x87: return "las_09"; // rampell_las
        case 0x90:                  // koopa
        case 0x91:                  // kamec_obaba
        case 0x92:                  // batten_leader
        case 0x93: return "las_28"; // batten_satellite
        case 0x94:                  // black_peach
        case 0x95:                  // shadow_queen
        case 0x96:                  // shadow_hand_1
        case 0x97:                  // shadow_hand_2
        case 0x98: return "las_29"; // shadow_hand_small

        // jon
        case 0xAB: return "jon_06"; // zonbaba

        default: return NULL;
    }
}
