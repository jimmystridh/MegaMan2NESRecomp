#pragma once
int mm2_coop_stop_owner(void);
int mm2_coop_stop_blocks(void);
void mm2_coop_stop_request(unsigned mask);
void mm2_coop_stop_controller(void);
void mm2_coop_stop_observe(int projectile);
void mm2_coop_stop_restore(void);
void mm2_coop_stop_cancel(int seat);
void mm2_coop_stop_tick(void);
void mm2_coop_weapons_reset(void);
void mm2_coop_item_stood(int rider,int owner);
void mm2_coop_weapons_register(void);
int mm2_coop_weapons_json(char *out,int capacity);
