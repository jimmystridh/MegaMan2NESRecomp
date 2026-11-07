#pragma once
int mm2_weapons_refresh_graphics(void);
int mm2_weapons_enabled(void);
void mm2_weapons_set(int enabled);
void mm2_weapons_register(void);
void mm2_weapons_dispatch(void);
int mm2_weapons_json(char *out, int cap);
const struct CycHostExtras *mm2_weapons_extras(void);
