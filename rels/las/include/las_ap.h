// The las area's AP code (rels/las/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */
extern const ApAreaGroups ap_las_area_groups;

// rels/las/ap/las_ap.cpp. "dispatch: A | B": a native that picks, by the seed's settings, what the subrel
// chose when the area loaded (ap/tools/verify_area.py accepts it where the subrel wrote A or B).
USER_FUNC(ap_las_GloomtailRoar);       // dispatch: evt_snd_sfxon_3d_ex | SkipGloomtailRoar
USER_FUNC(ap_las_GloomtailCamera);     // dispatch: SceneCamera | GloomtailPreviewCamera
USER_FUNC(ap_las_GloomtailArch);       // dispatch: evt_mapobj_flag_onoff | RestoreGloomtailPreviewGeometry
USER_FUNC(ap_las_sqPhase1BattleResult);
USER_FUNC(ap_las_GrodusDialogue);
USER_FUNC(ap_las_BowserReveal);
USER_FUNC(ap_las_BowserApproach);
USER_FUNC(ap_las_SirensApproach);
USER_FUNC(ap_las_Queen1Reveal);
USER_FUNC(ap_las_Queen2Reveal);
USER_FUNC(ap_las_QueenDefeated);

// battle_database_las.c
void ap_las_link(BOOL on); // las_17's groups for the mod while las is loaded
