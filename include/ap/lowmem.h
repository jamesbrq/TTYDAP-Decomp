// AP: the fixed low-memory contract shared by the AP code in main.dol, the apworld's Rom.py (patch time) and the
// AP client (run time). These addresses are the one fixed layout of the AP build (ap/GUIDELINES.md 1): the rest
// of main.dol and the RELs move freely. Keep them in step with Rom.py, TTYDClient.py / dol_symbols.py and the
// mod (TTYDAP rel/, while ap/archive/PLAN-mod-port.md runs).

#pragma once

#include <dolphin/types.h>

// A compile-time check (C89: a negative array size fails the build)
#define AP_STATIC_ASSERT(name, cond) typedef char ap_static_assert_##name[(cond) ? 1 : -1]

// --- written by Rom.py into main.dol's .init padding (file offset = address - 0x80003000) ---
#define AP_MOD_PROTOCOL_ADDR   0x800031F8 // u32: the mod protocol the client checks (3)
#define AP_PLAYER_NAME_ADDR    0x80003200 // player name (length at 0x800031FF)
#define AP_SEED_ADDR           0x80003210 // 16 bytes: the seed name, XOR-obfuscated (protocol 2)
#define AP_SETTINGS_ADDR       0x80003220 // APSettings (include/ap/ap.h), 0x84 bytes
#define AP_CLIENT_TABLE_ADDR   0x800032A4 // "APSY" + the client's main.dol symbols (dol_symbols.client_table)
#define AP_CLIENT_TABLE_SIZE   0x14
#define AP_MANIAC_ITEMS_ADDR   0x80003400 // u16[]: the Trouble Center / maniac items
#define AP_TATTLE_ITEMS_ADDR   0x80003B00 // u16[]: the tattle items (one per unit id - 1)

// --- run-time mailboxes the client and the AP code exchange ---
#define AP_RECEIVED_LENGTH_ADDR 0x80000FFC // u32: received items written by the client
#define AP_RECEIVED_ITEMS_ADDR  0x80001000 // u16[]: the received item ids
#define AP_RECV_RING_ADDR       0x80004600 // the received-item flag ring (head, tail, events)
#define AP_SENDER_RING_ADDR     0x80004700 // 16 slots x 16 bytes: sender names for the item feed (protocol 3)
#define AP_TELEPORT_BOX_ADDR    0x80004800 // "TTWP": client teleport requests (ClientTeleport)
#define AP_BOSS_BOX_ADDR        0x80004850 // "TTBT": boss-target requests
#define AP_TEST_BATTLE_BOX_ADDR 0x800048C0 // "TTBF": test-battle requests

// The client table must end before .init's code resumes (0x80003354) and must not overlap APSettings
AP_STATIC_ASSERT(client_table_after_settings, AP_CLIENT_TABLE_ADDR >= AP_SETTINGS_ADDR + 0x84);
AP_STATIC_ASSERT(client_table_before_init_code, AP_CLIENT_TABLE_ADDR + AP_CLIENT_TABLE_SIZE <= 0x80003354);
