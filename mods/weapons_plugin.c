#include "mm2_weapons.h"
#include "mod_runtime.h"
static void reset(void) { mm2_weapons_set(0); }
static void activate(void) { mm2_weapons_set(1); }
NES_MOD_CONSTRUCTOR(register_mm2_weapons) {
    mm2_weapons_register();
    nes_mod_register_reset_callback(reset);
    nes_mod_register_activation_plugin("mega-man-2-usa.weapons", activate);
}
