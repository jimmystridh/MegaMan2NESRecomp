#pragma once
#include <stdint.h>
int mm2_coop_menu_active(void);
void mm2_coop_menu_register(void);
void mm2_coop_menu_draw(uint32_t *out, int width, int height, int seat);
int mm2_coop_menu_json(char *out, int capacity);
const struct CycHostExtras *mm2_coop_menu_extras(void);
