// AP: access to the mod's shared state for the C port (ap/PLAN-mod-port.md, include/ap/state.h).
// Until phase 8 the mod's C++ owns the state (mod::owr::gState, include/ap/mod.h ap_gState); C code goes
// through these so the switch to a C-owned state later changes one file.

#include "ap/state.h"
#include "ap/mod.h"

/** The mod's state, or NULL before the mod has set it up (boot, before ap_boot's mod::main). */
ApState* ap_state(void) {
    return ap_gState;
}

/** The seed's settings (Rom.py's block at AP_SETTINGS_ADDR). */
APSettings* ap_settings(void) {
    return (APSettings*)AP_SETTINGS_ADDR;
}
