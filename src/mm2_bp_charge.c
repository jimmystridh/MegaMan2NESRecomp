#include "mm2_bp.h"
#include <stdio.h>
static int s_on;
void mm2_charge_register(void) {}
int mm2_charge_dispatch(void) { return 0; }
int mm2_charge_after_run(void) { return 0; }
int mm2_charge_object_begin(void) { return 0; }
int mm2_charge_sprites_done(void) { return 0; }
void mm2_charge_configure(int e) { s_on = e; g_bp.charge = e; }
void mm2_charge_reset(void) {}
void mm2_charge_frame_end(void) {}
int mm2_charge_state_get(uint8_t *b, int c) { (void)b; (void)c; return 0; }
int mm2_charge_state_set(const uint8_t *b, int l) { (void)b; (void)l; return 1; }
int mm2_charge_json(char *b, int c) { return snprintf(b, (size_t)c, "\"charge\":{\"on\":%d}", s_on); }
