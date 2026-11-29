// AP: data tables the AP code shares (ported from TTYDAP rel/source/asm/asm_main.s, ap/archive/PLAN-mod-port.md phase 1).

#include <dolphin/types.h>

/**
 * Frankly's trash can (gor_01) tattle entries, one per missable tattle, as {sw, enemy, threshold}:
 * sw is a GSW byte below 0x1000, else a GSWF flag; enemy is the tattle's unit (remapped for the enemy and boss
 * randomizers); the entry is offered once sw reaches threshold. Read by the gor REL (rels/gor/src/gor_ap.c
 * ap_gor_monosiri_check) and the tattle remapping (src/ap/ap_tattle.c). Order and count are fixed: both index it.
 */
s32 monosiriSWArr[45][3] = {
    {0x17A8, 0x08, 1},
    {0x06A5, 0x12, 6},
    {0x06A5, 0x14, 9},
    {0x1110, 0x11, 1},
    {0x06A5, 0x12, 6},
    {0x06A5, 0x13, 7},
    {0x06AF, 0x16, 5},
    {0x1110, 0x16, 1},
    {0x06AF, 0x17, 8},
    {0x06B1, 0x1D, 11},
    {0x06B1, 0x1E, 11},
    {0x06B0, 0x21, 2},
    {0x06B1, 0x22, 11},
    {0x06A7, 0x25, 5},
    {0x06A7, 0x26, 5},
    {0x06A7, 0x2C, 5},
    {0x06A7, 0x2D, 5},
    {0x06A7, 0x40, 14},
    {0x06A7, 0x41, 20},
    {0x06B5, 0x5D, 10},
    {0x06B5, 0x63, 17},
    {0x06AA, 0x6B, 36},
    {0x06AB, 0x75, 16},
    {0x06AB, 0x76, 16},
    {0x06AB, 0x1C, 16},
    {0x06A6, 0x1C, 1},
    {0x06AB, 0x78, 16},
    {0x06AB, 0x77, 16},
    {0x06AB, 0x79, 16},
    {0x06AC, 0x83, 18},
    {0x06AC, 0x84, 16},
    {0x06B3, 0x4D, 2},
    {0x06AC, 0x87, 9},
    {0x06AC, 0x90, 16},
    {0x06AC, 0x92, 16},
    {0x06A4, 0x06, 5},
    {0x06B3, 0x4F, 8},
    {0x06B3, 0x3F, 11},
    {0x06AC, 0x94, 16},
    {0x06AC, 0x95, 16},
    // E40/E41: Glitz Pit bottom-seed teams (btlgrp_tou_tou_add_1/add_2, vanilla
    // Swoopers / Spinia+Spania). Only in the first-climb roster (fighterDt); the
    // post-champion roster (fighterDt_re) drops them. Vanilla rankingInit switches
    // rosters at GSW(0) 172 ("after leaving Glitz Pit"); with GSW(0) removed the
    // mod patches that check to GSW(1703) >= 28 (tou main.cpp) - gate the same way.
    {0x06A7, 0x4A, 20},
    {0x06A7, 0x04, 20},
    // E42: Spania - vanilla add_2 is Spinia/Spania mixed, and the static fallback
    // grant on E41 only covers slot 0 (Spinia). Same roster-switch gate.
    {0x06A7, 0x05, 20},
    // E43/E44: Beldam and Marilyn, on Vivian's gate (GSW(1712) >= 2, after
    // the ch2 Shadow Sirens fight). Their ch8 rematch can be shuffled away.
    {0x06B0, 0x1F, 2},
    {0x06B0, 0x20, 2},
};

// Map-marker name prefixes for the pause map's fast-travel markers (the mod's init/OWR.cpp)
const char ap_marker_prefix_tattle[] = "tattle";
const char ap_marker_prefix_cook[] = "cook";
