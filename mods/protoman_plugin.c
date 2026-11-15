#include "mm2_proto.h"
#include "mm2_coop.h"
#include "mod_runtime.h"
#include <stdio.h>
#include <string.h>

static const char PACKAGE[] = "mega-man-2-usa.character.protoman";
static void reset(void) { mm2_coop_configure(0,0,0,0,0,1);mm2_proto_set(0,0);mm2_proto_start_as(1); }
static void activate(void) {
    char why[160];
    if (!mm2_proto_load(NULL, why, sizeof why)) {
        fprintf(stderr, "[Mods] Proto Man: %s\n", why); return;
    }
    char start[16]="protoman";
    nes_mod_option_value(PACKAGE,"protoman","start",start,sizeof start);
    mm2_proto_start_as(!strcmp(start,"protoman"));
    char mode[16]="megaman";
    nes_mod_option_value(PACKAGE,"protoman","mode",mode,sizeof mode);
    mm2_proto_set(1,!strcmp(mode,"protoman"));
    nes_mod_set_local_only("Proto Man", 1);
}
NES_MOD_CONSTRUCTOR(register_mm2_protoman) {
    mm2_proto_register();
    if (!nes_mod_register_reset_callback(reset) ||
        !nes_mod_register_activation_plugin("mega-man-2-usa.character.protoman", activate))
        fprintf(stderr, "[Mods] Failed to register Proto Man\n");
}
