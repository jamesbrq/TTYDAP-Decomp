// gon (Hooktail Castle): the AP mod's code for this area (was the gon subrel's).
// C names (ap_gon_*) for the area's scripts: rels/gon/include/gon_ap.h.

#include "OWR.h"
#include "ttyd/evt_cam.h"
#include "ttyd/evt_map.h"
#include "ttyd/evtmgr_cmd.h"

#include <cstdint>
#include <initializer_list>

using namespace ttyd;
using mod::owr::gState;

extern "C" int32_t evt_snd_sfxon_3d_ex(evtmgr::EvtEntry *evt, bool firstCall);

namespace
{
    // Hooktail's replacement is not a dragon (Hooktail, Gloomtail, Bonetail): what the subrel
    // decided when the area loaded (the loadouts don't change during play).
    bool HooktailReplaced()
    {
        const uint8_t replacement = gState->bossLoadouts[1].enemyIds[0];
        return gState->apSettings->bossRandomizer && replacement != 0x17 && replacement != 0x84 &&
               replacement != 0xab;
    }

    int32_t HooktailPreviewGeometry(evtmgr::EvtEntry *evt, bool firstCall)
    {
        // Called on the native wall restore: keep it hidden until battle so the
        // closer angled shots cannot cross the entrance wall or foreground door.
        auto *original = evt->evtArguments;
        int32_t args[] = {original[0], 1, original[2], original[3]};
        evt->evtArguments = args;
        const int32_t result = evt_map::evt_mapobj_flag_onoff(evt, firstCall);
        evt->evtArguments = original;
        return result;
    }

    int32_t RestoreHooktailPreviewCamera(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (firstCall)
        {
            auto *original = evt->evtArguments;
            for (const char *name : {"door10", "kesu"})
            {
                int32_t args[] = {1, 0, PTR(name), 1};
                evt->evtArguments = args;
                evt_map::evt_mapobj_flag_onoff(evt, true);
            }
            evt->evtArguments = original;
        }
        return evt_cam::evt_cam3d_evt_set(evt, firstCall);
    }
} // namespace

extern "C"
{
    // USER_FUNC(ap_gon_HooktailReplaced, out): 1 if a non-dragon replaces Hooktail (shorter waits)
    int32_t ap_gon_HooktailReplaced(evtmgr::EvtEntry *evt, bool)
    {
        evtmgr_cmd::evtSetValue(evt, evt->evtArguments[0], HooktailReplaced() ? 1 : 0);
        return 2;
    }

    // SFX_STG1_GNB_ROAR2 belongs only to dragon replacements
    int32_t ap_gon_HooktailRoar(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (HooktailReplaced())
            return 2;
        return evt_snd_sfxon_3d_ex(evt, firstCall);
    }

    // The 15 ms shake commands interrupt the preceding 4500 ms move.
    // Non-dragons keep the framing steady until that move completes.
    int32_t ap_gon_HooktailShake(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (HooktailReplaced())
            return 2;
        return evt_cam::evt_cam3d_evt_set(evt, firstCall);
    }

    int32_t ap_gon_HooktailGeometry(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (HooktailReplaced())
            return HooktailPreviewGeometry(evt, firstCall);
        return evt_map::evt_mapobj_flag_onoff(evt, firstCall);
    }

    int32_t ap_gon_HooktailCameraRestore(evtmgr::EvtEntry *evt, bool firstCall)
    {
        if (HooktailReplaced())
            return RestoreHooktailPreviewCamera(evt, firstCall);
        return evt_cam::evt_cam3d_evt_set(evt, firstCall);
    }
}
