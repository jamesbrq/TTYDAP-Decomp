// The gon area's AP code (rels/gon/src/gon_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_gon_area_groups;

// rels/gon/src/gon_ap.c. "dispatch: A | B": a native that picks, by the seed's settings, what the subrel
// chose when the area loaded.
USER_FUNC(ap_gon_HooktailReplaced);
USER_FUNC(ap_gon_HooktailRoar);           // dispatch: evt_snd_sfxon_3d_ex | SkipPreviewEvent
USER_FUNC(ap_gon_HooktailShake);          // dispatch: evt_cam3d_evt_set | SkipPreviewEvent
USER_FUNC(ap_gon_HooktailGeometry);       // dispatch: evt_mapobj_flag_onoff | HooktailPreviewGeometry
USER_FUNC(ap_gon_HooktailCameraRestore);  // dispatch: evt_cam3d_evt_set | RestoreHooktailPreviewCamera
