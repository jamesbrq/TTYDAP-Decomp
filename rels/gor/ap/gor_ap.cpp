// gor (Rogueport): the AP mod's code both Rogueport RELs use (gor.rel and gor2.rel; was the gor subrel's).
// C names (ap_gor_*) for the area's scripts and C: rels/gor/include/gor_ap.h; gor_01's cooking: gor_ap_01.cpp.

#include "AP/rel_patch_definitions.h"
#include "OWR.h"
#include "boss_script.h"
#include "ttyd/common_types.h"
#include "ttyd/evt_msg.h"
#include "ttyd/evt_pouch.h"
#include "ttyd/evt_snd.h"
#include "ttyd/evtmgr_cmd.h"
#include "ttyd/mario_pouch.h"
#include "ttyd/swdrv.h"

#include <cstdint>

using namespace mod;
using namespace mod::ap_cooking;
using namespace ttyd;
using namespace ttyd::common;

extern "C"
{
int32_t partyChkJoin(int32_t partyId);
// the mod's tattle table and remaps (main.dol: asm_main.s, AP/main.cpp)
struct MonosiriEntry
{
    int32_t sw;        // a byte (GSW) below 0x1000, else a flag (GSWF)
    int32_t enemy;     // the tattle's enemy id (remapped for the enemy/boss randomizers)
    int32_t threshold; // the sw value from which the tattle is offered
};
extern MonosiriEntry monosiriSWArr[45];
int monosiriRemapWord1(int idx, int curWord1);
int monosiriRemapStatic(int vanilla);
}

namespace
{
constexpr int32_t kTattleFlagBase = 4474; // GSWF(4474 + enemy): tattle known
// Gus, Bonetail, Atomic Boo after the table: the tattle is known, or Goombella isn't there
bool ExtraTattleSkip(int vanilla)
{
    if (swdrv::swGet(monosiriRemapStatic(vanilla) + kTattleFlagBase))
        return true;
    return partyChkJoin(1) != 1;
}
} // namespace

extern "C"
{
int32_t ap_gor_checkChapterClears(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    (void)isFirstCall;

    int8_t count = 0;
    for (int i = 114; i <= 120; i++)
    {
        if (ttyd::mario_pouch::pouchCheckItem(i) > 0)
            count++;
    }
    ttyd::evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], count);
    return 2;
}

int32_t ap_gor_iraiSetStartFlag(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    (void)isFirstCall;

    ttyd::swdrv::swByteSet(1730 + ttyd::evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]), 1);
    return 2;
}

int32_t ap_gor_iraiGetStartFlag(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    (void)isFirstCall;
    ttyd::evtmgr_cmd::evtSetValue(evt,
                                  evt->evtArguments[1],
                                  ttyd::swdrv::swByteGet(1730 + ttyd::evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0])));
    return 2;
}

int32_t ap_gor_iraiClearStartFlag(evtmgr::EvtEntry *evt, bool isFirstCall)
{
    (void)isFirstCall;

    ttyd::swdrv::swByteSet(1730 + ttyd::evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]), 0);
    return 2;
}

int32_t ap_gor_getMonosiriItem(evtmgr::EvtEntry *evt, bool isFirstCall)
{
	(void)isFirstCall;
	evtmgr_cmd::evtSetValue(evt, evt->evtArguments[1], owr::gState->tattleItems[evtmgr_cmd::evtGetValue(evt, evt->evtArguments[0]) - 1]);
	return 2;
}

// --- the tattle check (gor_02 monosiri_check; was the mod's bMonosiri* asm hooks) ---
// The next tattle Mario can learn: the mod's 45-entry table (an entry counts from its sw value on,
// only with Goombella in the party), then Gus, Bonetail and the Atomic Boo (remapped).
int32_t ap_gor_monosiri_check(evtmgr::EvtEntry *evt, bool)
{
    int32_t *args = evt->evtArguments;
    for (int i = 0; i < 45; i++)
    {
        MonosiriEntry *e = &monosiriSWArr[i];
        e->enemy = monosiriRemapWord1(i, e->enemy);
        int32_t value = e->sw >= 0x1000 ? swdrv::swGet(e->sw) : swdrv::swByteGet(e->sw);
        if (partyChkJoin(1) != 1)
            value = 0;
        if (value < e->threshold)
            continue;
        if (!swdrv::swGet(e->enemy + kTattleFlagBase))
        {
            evtmgr_cmd::evtSetValue(evt, args[0], 1);
            evtmgr_cmd::evtSetValue(evt, args[1], e->enemy);
            return 2;
        }
    }
    const struct { int32_t flag; int vanilla; } extras[] = {{1213, 7}, {5085, 171}, {2226, 76}};
    for (const auto &x : extras)
    {
        if (swdrv::swGet(x.flag) && !ExtraTattleSkip(x.vanilla))
        {
            evtmgr_cmd::evtSetValue(evt, args[0], 1);
            evtmgr_cmd::evtSetValue(evt, args[1], monosiriRemapStatic(x.vanilla));
            return 2;
        }
    }
    evtmgr_cmd::evtSetValue(evt, args[0], 0);
    evtmgr_cmd::evtSetValue(evt, args[1], 0);
    return 2;
}

// USER_FUNC(ap_gor_TrunksItem, out): the trunks job's item: 0x51 (its AP stand-in) with
// troublesanity, else the Battle Trunks (the subrel patched kuribo4_talk's item words when the area loaded)
int32_t ap_gor_TrunksItem(evtmgr::EvtEntry *evt, bool)
{
    evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], mod::owr::gState->apSettings->troubles ? 0x51 : 107);
    return 2;
}

}
