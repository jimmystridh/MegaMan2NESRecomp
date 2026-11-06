/* The widescreen mod's trusted plugin: the Mods screen's selection turns it
 * on with its options; the reset callback restores stock presentation first
 * on every launch (runner/include/mod_runtime.h). */
#include "mod_runtime.h"

#include <stdio.h>

void mm2_ws_set_mod_enabled(int enabled);
void mm2_ws_configure(const char *aspect, const char *spawns, const char *hud, const char *flicker);
void mm2_ws_register(void);

static const char PACKAGE[] = "mega-man-2-usa.enhancement.widescreen";

static void reset_widescreen(void) {
    mm2_ws_set_mod_enabled(0);
}

static void activate_widescreen(void) {
    char aspect[32] = "fit", spawns[32] = "widened", hud[32] = "edges", flicker[32] = "free";
    nes_mod_option_value(PACKAGE, "widescreen", "aspect", aspect, sizeof aspect);
    nes_mod_option_value(PACKAGE, "widescreen", "spawns", spawns, sizeof spawns);
    nes_mod_option_value(PACKAGE, "widescreen", "hud", hud, sizeof hud);
    nes_mod_option_value(PACKAGE, "widescreen", "flicker", flicker, sizeof flicker);
    mm2_ws_configure(aspect, spawns, hud, flicker);
    mm2_ws_set_mod_enabled(1);
}

NES_MOD_CONSTRUCTOR(register_mm2_widescreen_plugin) {
    mm2_ws_register();
    if (!nes_mod_register_reset_callback(reset_widescreen) ||
        !nes_mod_register_activation_plugin("mega-man-2-usa.widescreen", activate_widescreen))
        fprintf(stderr, "[Mods] Failed to register the Mega Man 2 widescreen plugin\n");
}
