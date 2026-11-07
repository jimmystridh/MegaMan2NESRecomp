#include "mm2_proto.h"
#include "mm2_coop.h"
#include "mod_runtime.h"
#include <stdio.h>
#include <string.h>

static const char PACKAGE[] = "mega-man-2-usa.character.protoman";
static int flag(const char *name) {
    char value[16];
    return !nes_mod_option_value(PACKAGE, "protoman", name, value, sizeof value) ||
        !strcmp(value, "true") || !strcmp(value, "1");
}
static void reset(void) { mm2_coop_configure(0,0,0,0);mm2_proto_set(0,1,2,2,2); }
static void activate(void) {
    const char *sheet = nes_mod_external_rom_path(PACKAGE, "protoman", "character-sheet");
    const char *donor = nes_mod_external_rom_path(PACKAGE, "protoman", "mm4-usa");
    char why[160];
    if (!mm2_proto_load(sheet, donor, why, sizeof why)) {
        fprintf(stderr, "[Mods] Proto Man: %s\n", why); return;
    }
    mm2_proto_set(1, flag("shield"),
        nes_mod_get_option_int(PACKAGE, "protoman", "damage", 2),
        nes_mod_get_option_int(PACKAGE, "protoman", "recoil", 2),
        nes_mod_get_option_int(PACKAGE, "protoman", "shots", 2));
    char co[16]="false",view[16]="shared",p1[16]="megaman";
    nes_mod_option_value(PACKAGE,"protoman","two-player",co,sizeof co);
    nes_mod_option_value(PACKAGE,"protoman","coop-view",view,sizeof view);
    nes_mod_option_value(PACKAGE,"protoman","player-one",p1,sizeof p1);
    int mode=!strcmp(view,"split")?1:!strcmp(view,"p1")?2:!strcmp(view,"p2")?3:0;
    mm2_coop_configure(!strcmp(co,"true")||!strcmp(co,"1"),mode!=0,!strcmp(p1,"protoman"),mode);
    nes_mod_set_local_only("Proto Man", 1);
}
NES_MOD_CONSTRUCTOR(register_mm2_protoman) {
    mm2_proto_register();
    if (!nes_mod_register_reset_callback(reset) ||
        !nes_mod_register_activation_plugin("mega-man-2-usa.character.protoman", activate))
        fprintf(stderr, "[Mods] Failed to register Proto Man\n");
}
