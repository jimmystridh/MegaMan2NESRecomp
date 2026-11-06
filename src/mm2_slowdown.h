/* mm2_slowdown.h - the slowdown reduction (extra CPU time) and lag meter; see mm2_slowdown.c. */
#pragma once
#include <stdint.h>

/* Extra blank scanlines per frame when the reduction is on (the engine's cyc_set_extra_scanlines; 262 is its maximum: the
 * busiest measured scene, Wood Man's stage with widened spawns, needs 165 lines, Mega Man 3 uses 128 for its lighter load). */
#define MM2_SLOWDOWN_LINES 262u

struct CycHostExtras;
const struct CycHostExtras *mm2_slowdown_extras(void);
void     mm2_slowdown_set(unsigned lines);          /* 0 = stock; applies at once (between frames) */
unsigned mm2_slowdown_lines(void);                  /* the selected amount */
void     mm2_slowdown_stats(uint64_t *frames, uint64_t *lag, uint64_t *lag_render);
