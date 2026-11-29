// The gor area's AP code (rels/gor/src/gor_ap*.c, in AP builds; configure.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/area_api.h"

/** The area's battle groups for the enemy and boss randomizers. */
extern const ApAreaGroups ap_gor_area_groups;

// rels/gor/src/gor_ap.c (both RELs) and gor_ap_01.c (gor.rel: the cooking and the iri16 gate)
extern s32 ap_gor_apCookIngredientTbl[];
USER_FUNC(ap_gor_apCookChk);
USER_FUNC(ap_gor_apCookChk2);
USER_FUNC(ap_gor_apCookingFlag);
USER_FUNC(ap_gor_apSetCookMode);
USER_FUNC(ap_gor_apMakeIngredientTbl);
USER_FUNC(ap_gor_apCookEmptyMsg);
USER_FUNC(ap_gor_apCookRemove);
USER_FUNC(ap_gor_iri16BadgeGateBgm);
USER_FUNC(ap_gor_checkChapterClears);
USER_FUNC(ap_gor_iraiSetStartFlag);
USER_FUNC(ap_gor_iraiGetStartFlag);
USER_FUNC(ap_gor_iraiClearStartFlag);
USER_FUNC(ap_gor_getMonosiriItem);
USER_FUNC(ap_gor_monosiri_check);
// cooksanity: "dispatch: A | B" (by the seed's settings; the subrel wrote B)
USER_FUNC(ap_gor_CookMakeTbl);    // dispatch: make_item_tbl | apMakeIngredientTbl
USER_FUNC(ap_gor_CookEmptyMsg);   // dispatch: evt_msg_print_add | apCookEmptyMsg
USER_FUNC(ap_gor_CookChk);        // dispatch: cook_chk | apCookChk
USER_FUNC(ap_gor_CookChk2);       // dispatch: cook_chk2 | apCookChk2
USER_FUNC(ap_gor_CookRemove);     // dispatch: evt_pouch_remove_item_index | apCookRemove
USER_FUNC(ap_gor_CookingFlag);    // dispatch: cooking_flag | apCookingFlag
USER_FUNC(ap_gor_CookItemSelect); // dispatch: evt_win_item_select
USER_FUNC(ap_gor_TrunksItem);
