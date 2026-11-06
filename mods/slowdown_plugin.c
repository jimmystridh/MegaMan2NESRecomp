/*
 * The slowdown reduction's trusted plugin.  The Mods screen's selection turns it on; the reset callback restores the
 * console's own timing first on every launch (runner/include/mod_runtime.h).  The mechanism is the engine's CPU-budget
 * enhancement (cyc_set_extra_scanlines), selected in src/mm2_slowdown.c.
 *
 * It changes the guest's timing, so every peer would have to run it for a match to agree: while it is on the session is
 * local only (the same rule as the other Mega Man 2 mods).
 */
#include "mod_runtime.h"

#include <stdio.h>

#include "mm2_slowdown.h"

static void reset_slowdown(void) {
    mm2_slowdown_set(0);
}

static void activate_slowdown(void) {
    mm2_slowdown_set(MM2_SLOWDOWN_LINES);
    nes_mod_set_local_only("Mega Man 2 slowdown reduction", 1);   /* guest timing: not negotiated for netplay */
}

NES_MOD_CONSTRUCTOR(register_mm2_slowdown_plugin) {
    if (!nes_mod_register_reset_callback(reset_slowdown) ||
        !nes_mod_register_activation_plugin("mega-man-2-usa.slowdown", activate_slowdown))
        fprintf(stderr, "[Mods] Failed to register the Mega Man 2 slowdown plugin\n");
}
