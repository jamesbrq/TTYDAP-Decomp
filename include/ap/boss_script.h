// AP: the boss randomizer's script patches for scaled HP (src/ap/ap_boss_script.c, ported from TTYDAP
// rel/source/boss_script.cpp). The unit pack of the boss being patched is loaded (its battle has started).
// The names stay unprefixed: the mod's C++ (OWR.cpp) calls them through extern "C" until phase 8.

#pragma once

#include <dolphin/types.h>

struct BattleUnitKind;

void GoldChorobonPatches(int scaledHp);
void FuzzyHordePatches(int scaledHp);
void HooktailPatches(int scaledHp);
void MagnumBattenderPatches(int scaledHp);
void FakerMarioPatches(int scaledHp);
void Kanbu3Patches(int scaledHp);
void MagnumBattenderMKIIPatches(int scaledHp);

/** Lord Crump (boss_kanbu1) without his tutorial (the unit's pack has just been loaded). */
void TutorialCrumpPatches(struct BattleUnitKind* kind);
