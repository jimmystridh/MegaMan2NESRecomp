#pragma once
void mm2_coop_overflow_reset(void);
void mm2_coop_overflow_sync(void);
void mm2_coop_overflow_actor(int slot);
void mm2_coop_overflow_abort(void);
int mm2_coop_overflow_next(unsigned short site);
int mm2_coop_overflow_wait(int slot);
void mm2_coop_overflow_draw(void);
void mm2_coop_overflow_register(void);
int mm2_coop_overflow_json(char *out, int cap);
