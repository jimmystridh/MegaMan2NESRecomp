/*
 * The Mega Man 4 backports' trusted plugins.  The Mods screen's selection
 * turns a feature on; the reset callback restores stock behaviour first on
 * every launch (runner/include/mod_runtime.h).  Both features read the
 * player's own Mega Man 4 (USA) image (manifest [[external_rom]]).
 */
#include "mod_runtime.h"

#include <stdio.h>

#include "mm2_bp.h"

void mm2_bp_set_feature(int which, int enabled);
void mm2_bp_reset_features(void);
void mm2_bp_register(void);

static const char PACKAGE[] = "mega-man-2-usa.backport.mm4";

static void reset_backports(void) {
    mm2_bp_reset_features();
}

static int load_donor(const char *feature) {
    const char *path = nes_mod_external_rom_path(PACKAGE, feature, "mm4-usa");
    char why[160];
    if (!mm4_donor_load(path, why, sizeof why)) {
        fprintf(stderr, "[Mods] Mega Man 4 backport (%s): %s\n", feature, why);
        return 0;
    }
    return 1;
}

static void activate_slide(void) {
    if (!load_donor("slide")) return;
    mm2_bp_set_feature(0, 1);
    nes_mod_set_local_only("Mega Man 4 slide", 1);   /* host state outside the rollback machine */
}

static void activate_charge(void) {
    if (!load_donor("charge")) return;
    mm2_bp_set_feature(1, 1);
    nes_mod_set_local_only("Mega Man 4 charged buster", 1);
}

NES_MOD_CONSTRUCTOR(register_mm2_backport_plugins) {
    mm2_bp_register();
    if (!nes_mod_register_reset_callback(reset_backports) ||
        !nes_mod_register_activation_plugin("mega-man-2-usa.backport.slide", activate_slide) ||
        !nes_mod_register_activation_plugin("mega-man-2-usa.backport.charge", activate_charge))
        fprintf(stderr, "[Mods] Failed to register the Mega Man 2 backport plugins\n");
}
