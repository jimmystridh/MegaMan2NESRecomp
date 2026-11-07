#include "mm2_net.h"
/*
 * mm2_slowdown.c - the slowdown reduction (extra CPU time per frame) and the lag meter.
 *
 * Mega Man 2 slows down (authentic "lag") when its game frame needs more CPU time than one NTSC frame:
 * the main loop is still busy when the NMI arrives, so the NMI skips its whole update (OAM DMA, scroll,
 * palette, tile uploads; home/nmi.asm: `LDA znmi_wait / BEQ @yes / JMP @no`) and the picture of the frame
 * before is shown again while the game logic stalls.  The engine's CPU-budget enhancement
 * (cyc_set_extra_scanlines, runner/cyc/PROJECTS.md) adds blank scanlines before the NMI with the APU
 * paused, so the main loop finishes inside the window; the picture, sound pitch and the 60 Hz pace are
 * unchanged.  This module selects it (mod feature, developer option) and measures lag.
 *
 *   lag frame   a frame the NMI is about to skip: znmi_wait ($1D) is nonzero when the frame ends (the
 *               NMI body runs only when the main loop has reached its wait, which clears $1D).
 *   game frame  cost: CPU cycles from an NMI that ran its update to the main loop's next write of 0 to $1D
 *               (the NMI handler plus the game's frame work).  A frame lags when this exceeds the frame.
 *
 * The lag counters are always on (a compare per frame); the per-cycle cost observer exists only with
 * --mm2-lag-cost (it enables the engine's cycle trace, like the Mega Man 3 frame statistics).
 */
#include "cyc_host_extras.h"
#include "cyc_core.h"
#include "cyc_trace.h"
#ifdef CYC_WITH_SDL
#include "cyc_tcp.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mm2_slowdown.h"

enum { Z_NMI_FRAME = 0x1C, Z_NMI_WAIT = 0x1D, Z_PPU_MASK = 0xF8, Z_STAGE = 0x2A, Z_STATUS = 0x2C };

static unsigned s_lines;                 /* extra scanlines wanted (the mod / option's selection) */
static uint64_t s_frames, s_lag, s_lag_render;
static FILE *s_log;

/* ---- cost observer (--mm2-lag-log) ---- */
static uint32_t s_nmi_at;                /* cycle index of the last NMI that ran its update */
static int      s_have_nmi;
static unsigned s_skipped;               /* NMIs that skipped their update since the last frame end */
static uint32_t s_cost_max, s_cost_sum;
static unsigned s_cost_n;

static void observe(const CycTraceCycle *c) {
    if (c->dma) return;
    const uint8_t *ram = cyc_cpu_ram();
    if (c->kind == 'R' && c->addr == 0xFFFA) {
        if (ram[Z_NMI_WAIT]) s_skipped++;          /* the main loop is not waiting: the NMI skips its update */
        else { s_nmi_at = c->index; s_have_nmi = 1; }
    } else if (c->kind == 'W' && c->addr == Z_NMI_WAIT && c->value == 0 && s_have_nmi) {
        uint32_t cost = c->index - s_nmi_at;        /* the main loop is ready to wait again */
        if (cost > s_cost_max) s_cost_max = cost;
        s_cost_sum += cost;
        s_cost_n++;
        s_have_nmi = 0;
    }
}

/* ---- selection ---- */
unsigned mm2_slowdown_lines(void) { return s_lines; }

static void apply(void) {
    if (cyc_extra_scanlines() == s_lines) return;
    if (!cyc_set_extra_scanlines(s_lines))
        fprintf(stderr, "[Mods] slowdown reduction: the cartridge does not support extra CPU time\n");
    else
        fprintf(stderr, "[Mods] slowdown reduction: %u extra scanlines per frame%s\n", s_lines, s_lines ? "" : " (stock timing)");
}

void mm2_slowdown_set(unsigned lines) {
    if(mm2_net_locked())return;
    s_lines = lines > 262 ? 262 : lines;
    apply();
}

/* ---- host callbacks ---- */
static void x_power_on(void *ctx) {
    (void)ctx;
    s_frames = s_lag = s_lag_render = 0;
    s_skipped = 0;
    s_have_nmi = 0;
    apply();
}

static void x_state_loaded(void *ctx) {
    (void)ctx;
    apply();     /* the selection is host policy: a state saved without (or with another) setting does not change it */
    s_have_nmi = 0;
    s_skipped = 0;
}

static void x_frame_end(void *ctx) {
    (void)ctx;
    const uint8_t *ram = cyc_cpu_ram();
    int lag = ram[Z_NMI_WAIT] != 0;
    int render = (ram[Z_PPU_MASK] & 0x18) != 0;
    s_frames++;
    if (lag) { s_lag++; if (render) s_lag_render++; }
    if (s_log) {
        fprintf(s_log, "%llu,%d,%d,%u,%u,%u,%u,%u,%u\n", (unsigned long long)s_frames, lag, render, ram[Z_STAGE], ram[Z_STATUS], s_skipped,
                s_cost_n ? s_cost_max : 0, s_cost_n ? s_cost_sum / s_cost_n : 0, s_cost_n);
    }
    s_skipped = 0; s_cost_max = s_cost_sum = 0; s_cost_n = 0;
}

void mm2_slowdown_stats(uint64_t *frames, uint64_t *lag, uint64_t *lag_render) {
    *frames = s_frames; *lag = s_lag; *lag_render = s_lag_render;
}

static void close_log(void) { if (s_log) fclose(s_log); s_log = NULL; }

static const CycHostOption OPTIONS[] = {
    { "--mm2-slowdown", true, "on | off | N: extra CPU time per frame in blank scanlines (0 = stock, on = the default amount; overrides Mods)" },
    { "--mm2-lag-log", true, "FILE: per frame CSV (frame,lag,render,stage,status,skipped_nmis,cost_max,cost_avg,games); the costs need --mm2-lag-cost" },
    { "--mm2-lag-cost", false, "measure each game frame's CPU cost for --mm2-lag-log (enables the cycle trace: slower)" },
};

static bool x_option(void *ctx, const char *name, const char *value) {
    (void)ctx;
    if (!strcmp(name, "--mm2-slowdown")) {
        unsigned n;
        if (!strcmp(value, "on")) n = MM2_SLOWDOWN_LINES;
        else if (!strcmp(value, "off")) n = 0;
        else {
            char *end;
            long v = strtol(value, &end, 10);
            if (*value == 0 || *end || v < 0 || v > 262) return false;
            n = (unsigned)v;
        }
        mm2_slowdown_set(n);
        return true;
    }
    if (!strcmp(name, "--mm2-lag-log")) {
        s_log = fopen(value, "w");
        if (!s_log) return false;
        fputs("frame,lag,render,stage,status,skipped_nmis,cost_max,cost_avg,games\n", s_log);
        atexit(close_log);
        return true;
    }
    if (!strcmp(name, "--mm2-lag-cost")) {
        cyc_trace_enabled = true;
        cyc_trace_cycle_hook = observe;
        return true;
    }
    return false;
}

#ifdef CYC_WITH_SDL
static void tcp_slowdown(int id, const char *line) {
    bool enabled;
    if (cyc_tcp_bool(line, "enabled", &enabled)) {
        if(mm2_net_locked()){cyc_tcp_err(id,"session profile is sealed");return;}
        if (!cyc_set_extra_scanlines(enabled ? MM2_SLOWDOWN_LINES : 0u)) { cyc_tcp_err(id, "CPU budget enhancement unavailable"); return; }
        s_lines = enabled ? MM2_SLOWDOWN_LINES : 0u;
    }
    char f[192];
    snprintf(f, sizeof f, "\"extra_scanlines\":%u,\"frames\":%llu,\"lag\":%llu,\"lag_rendering\":%llu", cyc_extra_scanlines(),
             (unsigned long long)s_frames, (unsigned long long)s_lag, (unsigned long long)s_lag_render);
    cyc_tcp_ok(id, f);
}
static void x_tcp_setup(void *ctx) {
    (void)ctx;
    cyc_tcp_register("mm2_slowdown", "query/set {enabled: bool} the slowdown reduction; lag frame counters", tcp_slowdown);
}
#endif

static const CycHostExtras EXTRAS = {
    .ctx = NULL,
    .power_on = x_power_on,
    .frame_end = x_frame_end,
    .state_loaded = x_state_loaded,
    .options = OPTIONS,
    .option_count = sizeof OPTIONS / sizeof OPTIONS[0],
    .option = x_option,
#ifdef CYC_WITH_SDL
    .tcp_setup = x_tcp_setup,
#endif
};

const CycHostExtras *mm2_slowdown_extras(void) { return &EXTRAS; }
