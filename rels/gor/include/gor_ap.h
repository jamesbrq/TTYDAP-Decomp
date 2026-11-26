// The gor area's AP code (rels/gor/ap/*.cpp, GCC; ap/tools/build_area_obj.py) and
// AP data, for the area's C sources.

#pragma once

#include "ap/mod.h"

/** The area's battle groups for the enemy and boss randomizers (ap/tools/area_groups.py). */
extern const ApAreaGroups ap_gor_area_groups;

// rels/gor/ap/gor_ap.cpp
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
// cooksanity: "dispatch: A | B" (ap/tools/verify_area.py accepts A or B where the subrel wrote B)
USER_FUNC(ap_gor_CookMakeTbl);    // dispatch: make_item_tbl | apMakeIngredientTbl
USER_FUNC(ap_gor_CookEmptyMsg);   // dispatch: evt_msg_print_add | apCookEmptyMsg
USER_FUNC(ap_gor_CookChk);        // dispatch: cook_chk | apCookChk
USER_FUNC(ap_gor_CookChk2);       // dispatch: cook_chk2 | apCookChk2
USER_FUNC(ap_gor_CookRemove);     // dispatch: evt_pouch_remove_item_index | apCookRemove
USER_FUNC(ap_gor_CookingFlag);    // dispatch: cooking_flag | apCookingFlag
USER_FUNC(ap_gor_CookItemSelect); // dispatch: evt_win_item_select
USER_FUNC(ap_gor_TrunksItem);
