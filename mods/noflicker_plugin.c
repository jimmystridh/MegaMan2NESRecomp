/*
 * The No sprite flicker feature's trusted plugin.  The Mods screen's selection turns it on (it is on by default);
 * the reset callback restores the machine's own sprite output first on every launch (runner/include/mod_runtime.h).
 *
 * Presentation only: the guest's RAM, CPU and hardware state are exactly the stock game's, so a session with it on
 * agrees with one without it and no netplay negotiation is needed (it is not "local only").  The mechanism is
 * src/mm2_ws_sprites.c (the parts of every stage frame) and src/mm2_ws.c (the compositor at any width).
 */
#include "mod_runtime.h"

#include <stdio.h>

void mm2_noflicker_set(int enabled);

static void reset_noflicker(void) {
    mm2_noflicker_set(0);
}

static void activate_noflicker(void) {
    mm2_noflicker_set(1);
}

NES_MOD_CONSTRUCTOR(register_mm2_noflicker_plugin) {
    if (!nes_mod_register_reset_callback(reset_noflicker) ||
        !nes_mod_register_activation_plugin("mega-man-2-usa.noflicker", activate_noflicker))
        fprintf(stderr, "[Mods] Failed to register the Mega Man 2 no-flicker plugin\n");
}
