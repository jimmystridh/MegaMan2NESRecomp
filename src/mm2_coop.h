#pragma once
#include <stdint.h>
int mm2_coop_enabled(void);
int mm2_coop_seat(void);
int mm2_coop_character(int seat);
int mm2_coop_camera_seat(int seat);
int mm2_coop_dispatch(void);
int mm2_coop_contact(void);
void mm2_coop_after_run(void);
int mm2_coop_shared_left(int fallback, int width, int run_left, int run_right);
void mm2_coop_enemy_begin(int slot);
void mm2_coop_enemy_end(void);
int mm2_coop_busy(void);
void mm2_coop_draw(void);
void mm2_coop_tick(void);
int mm2_coop_read(int seat, uint16_t addr);
int mm2_coop_native_chr(uint16_t addr, uint8_t value);
uint32_t mm2_coop_color(int seat, int palette, int index, int flags);
void mm2_coop_hud_capture(void);
void mm2_coop_hud(uint32_t *out, int width, int height, int seat);
int mm2_coop_view(uint32_t *out, int width, int height);
int mm2_coop_shared_fallback(uint32_t *out, int width, int height);
int mm2_coop_view_mode(void);
void mm2_coop_view_register(void);
void mm2_coop_view_reset(void);
int mm2_coop_json(char *out, int cap);
int mm2_coop_view_json(char *out, int cap);
void mm2_coop_register(void);
const struct CycHostExtras *mm2_coop_extras(void);
