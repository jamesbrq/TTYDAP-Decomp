// AP: randomized field enemies (src/ap/ap_field_enemy.c, ported from TTYDAP rel/source/FieldEnemy.cpp;
// ap/archive/PLAN-mod-port.md phase 5).
//
// With the enemy randomizer, a field enemy whose battle group the randomizer rewrote takes the look and the field AI
// of its group's first enemy: its tribe (model, size, sounds), its AI events and their parts (slave NPCs). The
// replacement happens as the room's NPCs are set up (evt_npc_setup, npcExecAllInitEvt) and, for enemies a script
// gives a battle later, each frame. Boss-scene NPCs (include/ap/boss_preview.h) and puzzle enemies are left alone.

#pragma once

#include <dolphin/types.h>

struct BattleGroupSetup;
struct EventEntry;
struct NpcEntry;

/** The randomizer rewrote this group: its field enemies may be replaced (OWR.cpp, as an area's groups apply). */
void ap_field_enemy_RegisterGroup(struct BattleGroupSetup* group);
/** A new area: no groups, no records. */
void ap_field_enemy_ResetGroups(void);
/** A new map: the replaced NPCs' records (NPC addresses are reused). */
void ap_field_enemy_ResetMap(void);
/** Per frame (the mod's update): enemies a script set up or gave a battle after the room's setup. */
void ap_field_enemy_Update(void);
/** A script positioned an enemy after its setup (the Pit): the replacement at its own height, home there. */
void ap_field_enemy_PlaceScriptedSpawn(struct NpcEntry* npc);

// In AP builds these are the game's (evt_npc.c, npcdrv.c), around its own bodies (<name>_vanilla)
s32 ap_field_enemy_NpcSetup(struct EventEntry* event, BOOL isFirstCall);  // evt_npc_setup
s32 ap_field_enemy_SetTribe(struct EventEntry* event, BOOL isFirstCall);  // evt_npc_set_tribe
s32 ap_field_enemy_SlaveEntry(struct EventEntry* event, BOOL isFirstCall); // evt_npc_slave_entry
s32 ap_field_enemy_SetAnim(struct EventEntry* event, BOOL isFirstCall);   // evt_npc_set_anim
void ap_field_enemy_ExecAllInitEvt(void);                                 // npcExecAllInitEvt
// Called first by the game's (npcdrv.c)
BOOL ap_field_enemy_WaitAllInitEvtEnd(void);      // npcWaitAllInitEvtEnd: FALSE while a deferred batch isn't ready
void ap_field_enemy_Delete(struct NpcEntry* npc);      // npcDelete: the randomizer forgets the NPC
void ap_field_enemy_DeleteGroup(struct NpcEntry* npc); // npcDeleteGroup: and the group
