#include "mm2_net.h"
#ifdef NESRECOMP_NET
#include "cyc_net.h"
#include "nes_netplay.h"
#endif
/*
 * mm2_bp_core.c - the backports' configuration, host callbacks and records.
 *
 * Two independent features (slide, charge) share this glue: activation
 * plugins (mods/backports_plugin.c) call mm2_bp_set_feature(); the host
 * callbacks (power_on, frame_begin, frame_end, audio_mix, options, TCP) are
 * exposed as one CycHostExtras fragment, which mm2_host.c merges with the
 * other mods' fragments into the game's single cyc_host_extras().
 */
#include "mm2_bp.h"
#include "mm2_proto.h"
#include "mm2_weapons.h"
#include "mm2_coop.h"
#include "mm2_coop_menu.h"
#include "mm2_coop_weapons.h"

#include "cyc_host_extras.h"
#include "mod_runtime.h"
#include "mod_function_hooks.h"
#include "mod_savestate.h"
#ifdef CYC_WITH_SDL
#include "cyc_tcp.h"
#endif

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const uint8_t *mm2_bp_ram;
Mm2BpConfig g_bp;
int g_bp_log;
int g_bp_audio_enabled = 1;
int g_bp_audio_mute = 1;

static uint64_t s_frame;
static uint64_t s_hits[8];
static uint64_t s_hit_sites[6];     /* the damage sites, by address: E666 E669 E66C A611 A612 A615 */
static void count_hit(uint16_t a) {
    static const uint16_t A[6] = { 0xE666, 0xE669, 0xE66C, 0xA611, 0xA612, 0xA61E };
    for (int i = 0; i < 6; i++) if (A[i] == a) s_hit_sites[i]++;
}
static FILE *s_log;
static long s_chr_dump_frame = -1;
static const char *s_chr_dump_path;
static long s_scan_frame = -1;
static const char *s_scan_path;

uint64_t mm2_bp_frame(void) { return s_frame; }

void mm2_bp_logf(const char *fmt, ...) {
    if (!s_log) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(s_log, fmt, ap);
    va_end(ap);
}

bool mm2_bp_chr_upload(uint16_t ppu_addr, const uint8_t *tile16) {
    for (int i = 0; i < 16; i++)
        if (!cyc_mod_chr_poke((uint16_t)(ppu_addr + i), tile16[i])) return false;
    return true;
}

/* ---- terrain probes ---- */

int mm2_bp_probe_class(int x16, int y) {
    CycModRegs r;
    cyc_mod_regs(&r);
    int hi = y >> 8;     /* arithmetic: a negative offset borrows from the screen byte */
    cyc_mod_poke(0x08, (uint8_t)x16);
    cyc_mod_poke(0x09, (uint8_t)(x16 >> 8));
    cyc_mod_poke(0x0A, (uint8_t)y);
    cyc_mod_poke(0x0B, (uint8_t)(RAM(Z_out_of_screen) + hi));
    if (!cyc_mod_call(0xCBA2 /* _appearing_block_collision */, &r)) return -1;
    return cyc_mod_peek(0x00);
}

/* Developer scan: the class of every 8x8 tile of the stage (screens 0-31, y 0-239) as rows of digits. */
int mm2_bp_scan_stage(const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return 0;
    if (!cyc_mod_isolate_begin()) { fclose(f); return 0; }
    fprintf(f, "stage %d\n", RAM(Z_stage));
    for (int col = 0; col < 32 * 32; col++) {
        char row[31];
        for (int ty = 0; ty < 30; ty++) {
            int c = mm2_bp_probe_class(col * 8, ty * 8);
            row[ty] = c < 0 ? '?' : (char)('0' + c);
        }
        row[30] = 0;
        fprintf(f, "%04X %s\n", col * 8, row);
    }
    cyc_mod_isolate_end();
    fclose(f);
    return 1;
}

/* ---- features ---- */

static int s_requested[2];
int mm2_bp_player_feature(int which) {
    return which>=0 && which<2 && s_requested[which];
}
static void features_apply(void) {
    mm2_slide_configure(s_requested[0]);
    mm2_charge_configure(s_requested[1]);
    mm2_bp_refresh_hooks();
}

void mm2_bp_set_feature(int which, int enabled) {
    if(mm2_net_locked())return;
    if (which < 0 || which > 1) return;
    s_requested[which] = enabled != 0;
    features_apply();
}

void mm2_bp_reset_features(void) {
    if(mm2_net_locked())return;
    memset(s_requested, 0, sizeof s_requested);
    mm2_slide_configure(0);
    mm2_charge_configure(0);
    memset(&g_bp, 0, sizeof g_bp);
    mm2_bp_refresh_hooks();
}

/* ---- the mods' savestate record ---- */

/* BP04: header and three length-prefixed blobs: slide, charge, tile allocator.
 * The allocator includes mutable personal weapon tile definitions. Older
 * snapshots are rejected; save states are specific to a build. */
static int put_blob(uint8_t *buf, int cap, int n, int len) {
    (void)cap;
    buf[n] = (uint8_t)len;
    buf[n + 1] = (uint8_t)(len >> 8);
    return n + 2 + len;
}

static int record_get(uint8_t *buf, int cap) {
    int n = 8, k;
    if (cap < 8) return -1;
    memcpy(buf, "BP04", 4);
    buf[4] = (uint8_t)g_bp.slide;
    buf[5] = (uint8_t)g_bp.charge;
    buf[6] = buf[7] = 0;
    if (cap - n < 2 || (k = mm2_slide_state_get(buf + n + 2, cap - n - 2)) < 0) return -1;
    n = put_blob(buf, cap, n, k);
    if (cap - n < 2 || (k = mm2_charge_state_get(buf + n + 2, cap - n - 2)) < 0) return -1;
    n = put_blob(buf, cap, n, k);
    if (cap - n < 2 || (k = mm2_tp_state_get(buf + n + 2, cap - n - 2)) < 0 || k > 65535) return -1;
    return put_blob(buf, cap, n, k);
}

static int record_valid(const uint8_t *buf, int len) {
    if (!buf || len == 0) return 1;                  /* a state from before the mods: nothing to restore */
    if (len < 12 || memcmp(buf, "BP04", 4)) return 0;
    /* a state saved with a feature on needs it on now: its hooks drive guest state */
    if (buf[4] != (uint8_t)g_bp.slide || buf[5] != (uint8_t)g_bp.charge) return 0;
    return 1;
}

static int record_set(const uint8_t *buf, int len) {
    if (!record_valid(buf, len)) return 0;
    mm2_tp_reset();
    if (len == 0) { mm2_slide_reset(); mm2_charge_reset(); return 1; }
    int n = 8;
    int a = buf[n] | buf[n + 1] << 8;
    if (n + 2 + a + 2 > len) return 0;
    if (!mm2_slide_state_set(buf + n + 2, a)) return 0;
    n += 2 + a;
    int b = buf[n] | buf[n + 1] << 8;
    if (n + 2 + b > len) return 0;
    if (!mm2_charge_state_set(buf + n + 2, b)) return 0;
    n += 2 + b;
    if (n + 2 > len) return 0;
    int c = buf[n] | buf[n + 1] << 8;
    if (n + 2 + c > len) return 0;
    return mm2_tp_state_set(buf + n + 2, c);
}

/* ---- host callbacks ---- */

static void x_power_on(void *ctx) {
    (void)ctx;
    mm2_bp_ram = cyc_cpu_ram();
    s_frame = 0;
    mm2_tp_reset();
    mm2_slide_reset();
    mm2_charge_reset();
    mm2_audio_reset();
}

static void log_state(void);

/* The sprite pass finished this frame (OAM built).  A frame the game did not run (a lag frame: the NMI came before the
 * main loop finished) has none: the page of the frame before is sent again, so a feature whose tiles that page needs
 * keeps them in CHR RAM. */
static int s_pass_done;
int mm2_bp_pass_done(void) { return s_pass_done; }

/* Mega Man's OAM entries this frame, as the game counts them: $06 (the next OAM index) before his object is drawn
 * and when the next object (or the end of the pass) is reached.  -1: his object was not drawn. */
static int s_mm_start = -1, s_mm_native = -1, s_mm_last = -1;
static void mm_close(void) {
    if (s_mm_start < 0) return;
    int z = RAM(0x06), n = 0;
    /* the health bar (tile $87) is drawn after the last object: not Mega Man's */
    for (int o = s_mm_start; o != (z & 0xFF); o = (o + 4) & 0xFF)
        if (RAM((uint16_t)(A_oam + o + 1)) != 0x87) n++;
    s_mm_native = n;
    s_mm_start = -1;
}

int mm2_bp_tiles_pending(void) {
    return (g_bp.slide || g_bp.charge || mm2_proto_composing()) && mm2_tp_pending();
}

static void toggles_apply(void);
#ifdef MM2_HAS_WIDESCREEN
void mm2_ws_set_mod_enabled(int enabled);
void mm2_noflicker_set(int enabled);
void mm2_sprites_pose(int *emit, int *total, int *mism);
#endif
static void x_frame_end(void *ctx) {
    (void)ctx;
    s_frame++;
    toggles_apply();
    if (!mm2_coop_busy() && !mm2_coop_menu_active()) {
        if (g_bp.slide) mm2_slide_frame_end();
        if (g_bp.charge) mm2_charge_frame_end();
    }
    mm2_coop_tick();
    if (g_bp.slide || g_bp.charge || mm2_proto_composing() || mm2_coop_enabled()) mm2_tp_frame_end(); /* the final page */
    s_pass_done = 0;
    mm2_audio_frame_end();
    s_mm_last = s_mm_native;
    s_mm_native = -1;
    if (s_log) log_state();
    if (s_scan_path && (long)s_frame == s_scan_frame) mm2_bp_scan_stage(s_scan_path);
    if (s_chr_dump_path && (long)s_frame == s_chr_dump_frame) {
        size_t n = 0;
        const uint8_t *chr = cyc_chr_ram(&n);
        FILE *f = chr ? fopen(s_chr_dump_path, "wb") : NULL;
        if (f) { fwrite(chr, 1, n, f); fclose(f); }
    }
}

static void x_audio_mix(void *ctx, int16_t *samples, size_t count) {
    (void)ctx;
    if (g_bp.slide || g_bp.charge) mm2_audio_mix(samples, count);
}

static void x_state_loaded(void *ctx) {
    (void)ctx;
    mm2_audio_reset();
}

static const CycHostOption OPTIONS[] = {
    { "--mm2bp-log", true, "FILE: one JSON line per frame (the backports' state; probes)" },
    { "--mm2bp-chr-dump", true, "FRAME:FILE: write CHR RAM after that frame (probes)" },
    { "--slide", true, "on | off: the MM4 slide backport (overrides Mods; needs --mm4-rom)" },
    { "--charge", true, "on | off: the MM4 charged buster backport (overrides Mods; needs --mm4-rom)" },
    { "--mm2bp-scan", true, "FRAME:FILE: write the stage's terrain classes after that frame (probes)" },
    { "--mm2bp-audio", true, "on | off | nomute: MM4's sound effects overlay (default on; off, or on without taking the channel, for A/B probes)" },
    { "--mm4-rom", true, "FILE: the Mega Man 4 (USA) image the backports read" },
    { "--mm2bp-toggle", true, "FRAME:slide|charge|widescreen|noflicker:on|off: switch a mod at that frame's end (repeatable; mid-session probes)" },
};

/* --mm2bp-toggle: a mod switched on or off in a running session (what the Mods screen does), at a frame's end. */
static struct { long frame; int what, on, done; } s_toggle[8];
static int s_toggles;
static void toggles_apply(void) {
    for (int i = 0; i < s_toggles; i++) {
        if (s_toggle[i].done || (long)s_frame < s_toggle[i].frame) continue;
        s_toggle[i].done = 1;
        if (s_toggle[i].what == 2) {
#ifdef MM2_HAS_WIDESCREEN
            mm2_ws_set_mod_enabled(s_toggle[i].on);
#endif
        } else if (s_toggle[i].what == 3) {
#ifdef MM2_HAS_WIDESCREEN
            mm2_noflicker_set(s_toggle[i].on);
#endif
        } else if (!s_toggle[i].on || g_mm4.prg) mm2_bp_set_feature(s_toggle[i].what, s_toggle[i].on);
        fprintf(stderr, "[Mods] frame %ld: %s %s\n", (long)s_frame, s_toggle[i].what == 0 ? "slide" : s_toggle[i].what == 1 ? "charge" : s_toggle[i].what == 2 ? "widescreen" : "noflicker", s_toggle[i].on ? "on" : "off");
    }
}

static bool x_option(void *ctx, const char *name, const char *value) {
    (void)ctx;
    if (!strcmp(name, "--mm2bp-log")) {
        s_log = fopen(value, "w");
        return s_log != NULL;
    }
    if (!strcmp(name, "--mm2bp-chr-dump")) {
        char *colon = strchr((char *)value, ':');
        if (!colon) return false;
        s_chr_dump_frame = atol(value);
        s_chr_dump_path = colon + 1;
        return s_chr_dump_frame > 0;
    }
    if (!strcmp(name, "--mm2bp-scan")) {
        char *colon = strchr((char *)value, ':');
        if (!colon) return false;
        s_scan_frame = atol(value);
        s_scan_path = colon + 1;
        return s_scan_frame > 0;
    }
    if (!strcmp(name, "--mm2bp-toggle")) {
        char what[16], st[8];
        long fr;
        if (s_toggles >= 8 || sscanf(value, "%ld:%15[a-z]:%7s", &fr, what, st) != 3) return false;
        int w = !strcmp(what, "slide") ? 0 : !strcmp(what, "charge") ? 1 : !strcmp(what, "widescreen") ? 2 : !strcmp(what, "noflicker") ? 3 : -1;
        if (w < 0 || (strcmp(st, "on") && strcmp(st, "off"))) return false;
        s_toggle[s_toggles].frame = fr; s_toggle[s_toggles].what = w; s_toggle[s_toggles].on = !strcmp(st, "on");
        s_toggles++;
        return true;
    }
    if (!strcmp(name, "--mm2bp-audio")) {
        if (strcmp(value, "on") && strcmp(value, "off") && strcmp(value, "nomute")) return false;
        g_bp_audio_enabled = strcmp(value, "off") != 0;
        g_bp_audio_mute = strcmp(value, "nomute") != 0;
        return true;
    }
    if (!strcmp(name, "--mm4-rom")) {
        char why[160];
        if (!mm4_donor_load(value, why, sizeof why)) { fprintf(stderr, "--mm4-rom: %s\n", why); return false; }
        return true;
    }
    if (!strcmp(name, "--slide") || !strcmp(name, "--charge")) {
        int on;
        if (!strcmp(value, "on")) on = 1;
        else if (!strcmp(value, "off")) on = 0;
        else return false;
        if (on && !g_mm4.prg) { fprintf(stderr, "%s on needs --mm4-rom FILE first\n", name); return false; }
        mm2_bp_set_feature(!strcmp(name, "--slide") ? 0 : 1, on);
        return true;
    }
    return false;
}

static void log_state(void) {
    char buf[8192];
    int n = snprintf(buf, sizeof buf, "{\"frame\":%llu,\"status\":%u,\"x\":%u,\"y\":%u,\"flag\":%u,\"hp\":%u,\"bhp\":%u,\"ai\":%u,\"scr\":%u,\"sx\":%u,\"lad\":%u,", (unsigned long long)s_frame,
                     RAM(Z_status), RAM(A_obj_x), RAM(A_obj_y), RAM(A_obj_flag), RAM(A_obj_hp), RAM(A_obj_hp + 1), RAM(Z_boss_ai), RAM(A_obj_screen), (unsigned)((RAM(A_obj_x) - RAM(Z_scroll_x)) & 255), RAM(Z_ladder));
#ifdef NESRECOMP_NET
    n += snprintf(buf+n,(size_t)sizeof buf-n,"\"net\":[%u,%d],",nes_netplay_sim_tick(),(int)cyc_net_replaying());
#endif
    n += mm2_slide_json(buf + n, (int)sizeof buf - n);
    buf[n++] = ',';
    n += mm2_charge_json(buf + n, (int)sizeof buf - n);
    buf[n++] = ',';
    n += mm2_tp_json(buf + n, (int)sizeof buf - n);
    buf[n++] = ',';
    n += mm2_proto_json(buf + n, (int)sizeof buf - n);
    buf[n++] = ',';
    n += mm2_weapons_json(buf + n, (int)sizeof buf - n);
    buf[n++] = ',';
    n += mm2_coop_json(buf + n, (int)sizeof buf - n);
    buf[n++] = ',';
    n += mm2_coop_menu_json(buf + n, (int)sizeof buf - n);
    buf[n++] = ',';
    n += mm2_coop_weapons_json(buf + n, (int)sizeof buf - n);
    n += snprintf(buf + n, sizeof buf - (size_t)n, ",\"hits\":[%llu,%llu,%llu,%llu,%llu],\"hitsites\":[%llu,%llu,%llu,%llu,%llu,%llu]", (unsigned long long)s_hits[0],
                  (unsigned long long)s_hits[1], (unsigned long long)s_hits[2], (unsigned long long)s_hits[3], (unsigned long long)s_hits[4], (unsigned long long)s_hit_sites[0], (unsigned long long)s_hit_sites[1],
                  (unsigned long long)s_hit_sites[2], (unsigned long long)s_hit_sites[3], (unsigned long long)s_hit_sites[4], (unsigned long long)s_hit_sites[5]);
#ifdef MM2_HAS_WIDESCREEN
    {
        int e, tt, m;
        mm2_sprites_pose(&e, &tt, &m);
        n += snprintf(buf + n, sizeof buf - (size_t)n, ",\"mm\":{\"native\":%d,\"emit\":%d,\"total\":%d,\"mism\":%d}", s_mm_last, e, tt, m);
    }
#else
    n += snprintf(buf + n, sizeof buf - (size_t)n, ",\"mm\":{\"native\":%d}", s_mm_last);
#endif
    fprintf(s_log, "%.*s}\n", n, buf);
}

#ifdef CYC_WITH_SDL
static void tcp_state(int id, const char *line) {
    (void)line;
    char f[8192];
    int n = snprintf(f, sizeof f, "\"slide_on\":%d,\"charge_on\":%d,\"player\":[%u,%u],", g_bp.slide, g_bp.charge,RAM(A_obj_x),RAM(A_obj_y));
    n += mm2_slide_json(f + n, (int)sizeof f - n);
    f[n++] = ',';
    n += mm2_charge_json(f + n, (int)sizeof f - n);
    f[n++] = ',';
    n += mm2_coop_json(f + n, (int)sizeof f - n);
    f[n++] = ',';
    n += mm2_weapons_json(f + n, (int)sizeof f - n);
    f[n++] = ',';
    n += mm2_coop_view_json(f + n, (int)sizeof f - n);
    f[n++] = ',';
    n += mm2_coop_menu_json(f + n, (int)sizeof f - n);
    f[n++] = ',';
    n += mm2_coop_weapons_json(f + n, (int)sizeof f - n);
    f[n] = 0;
    cyc_tcp_ok(id, f);
}

static void x_tcp_setup(void *ctx) {
    (void)ctx;
    cyc_tcp_register("mm2_bp_state", "MM4 backports: slide and charge state", tcp_state);
}
#endif

static const CycHostExtras EXTRAS = {
    .ctx = NULL,
    .power_on = x_power_on,
    .frame_end = x_frame_end,
    .options = OPTIONS,
    .option_count = sizeof OPTIONS / sizeof OPTIONS[0],
    .option = x_option,
    .audio_mix = x_audio_mix,
    .state_loaded = x_state_loaded,
#ifdef CYC_WITH_SDL
    .tcp_setup = x_tcp_setup,
#endif
};

const CycHostExtras *mm2_bp_extras(void) { return &EXTRAS; }

/* ---- hook sites ----
 * One plugin id per site (game.toml [[mod_function_hook]]); a site is enabled while a feature that
 * uses it is on.  Callbacks return nonzero when they handled the routine (see cyc_hooks.h). */
enum { USE_SLIDE = 1, USE_CHARGE = 2, USE_CHARACTER = 4, USE_WEAPONS = 8 };
typedef struct { const char *id; uint16_t addr; int (*cb)(uint16_t); int use; } Site;

static int h_dispatch(uint16_t a) {
    (void)a;
    s_hits[0]++;
    int coop=mm2_coop_dispatch();
    if(coop)return coop==1;
    if (mm2_proto_dispatch()) return 1;
    mm2_weapons_dispatch();
    mm2_coop_stop_controller();
    if (s_requested[1]) mm2_charge_dispatch();
    return s_requested[0] ? mm2_slide_dispatch() : 0;
}
static int h_after_run(uint16_t a) {
    (void)a;
    s_hits[1]++;
    if (s_requested[0]) mm2_slide_after_run();
    if (s_requested[1]) mm2_charge_after_run();
    mm2_coop_after_run();
    return 0;
}
static int h_object_begin(uint16_t a) {
    (void)a;
    s_hits[2]++;
    mm_close();
    if (RAM(Z_sprite_slot) == 0) s_mm_start = RAM(0x06);
    if (mm2_proto_item_draw()) return 1;
    if (mm2_proto_composing() && mm2_proto_draw()) return 1;
    if (g_bp.slide && mm2_slide_object_begin()) return 1;
    if (g_bp.charge && mm2_charge_object_begin()) return 1;
    return 0;
}
static int h_sprites_done(uint16_t a) {
    (void)a;
    s_hits[3]++;
    s_pass_done = 1;
    mm_close();
    mm2_coop_draw();
    if (g_bp.slide) mm2_slide_sprites_done();
    if (g_bp.charge) mm2_charge_sprites_done();
    return 0;
}
static int h_contact(uint16_t a) { (void)a; s_hits[4]++; return g_bp.slide ? mm2_slide_contact() : 0; }
static int h_hit_scale(uint16_t a) { count_hit(a); return g_bp.charge ? mm2_charge_hit_scale() : 0; }
static int h_hit_rec_enemy(uint16_t a) { count_hit(a); return g_bp.charge ? mm2_charge_hit_record_enemy() : 0; }
static int h_hit_rec_boss(uint16_t a) { count_hit(a); return g_bp.charge ? mm2_charge_hit_record_boss() : 0; }
static int h_hit_restore(uint16_t a) { count_hit(a); return g_bp.charge ? mm2_charge_hit_restore() : 0; }

static const Site SITES[] = {
    { "mm2.bp.dispatch",     0x84F9, h_dispatch,     USE_SLIDE | USE_CHARGE | USE_CHARACTER | USE_WEAPONS },
    { "mm2.bp.after-run",    0x8187, h_after_run,    USE_SLIDE | USE_CHARGE | USE_CHARACTER },
    { "mm2.bp.after-run-b",  0x823C, h_after_run,    USE_SLIDE | USE_CHARGE | USE_CHARACTER },
    { "mm2.bp.after-run-c",  0xC822, h_after_run,    USE_SLIDE | USE_CHARGE | USE_CHARACTER },
    { "mm2.bp.object-begin", 0xCE69, h_object_begin, USE_SLIDE | USE_CHARGE | USE_CHARACTER },
    { "mm2.bp.sprites-done", 0xCCE5, h_sprites_done, USE_SLIDE | USE_CHARGE | USE_CHARACTER },
    { "mm2.bp.contact",      0xE58A, h_contact,      USE_SLIDE },
    { "mm2.bp.hit-enemy-dmg",     0xE666, h_hit_scale,      USE_CHARGE },
    { "mm2.bp.hit-enemy-destroy", 0xE669, h_hit_rec_enemy,  USE_CHARGE },
    { "mm2.bp.hit-enemy-after",   0xE66C, h_hit_restore,    USE_CHARGE },
    { "mm2.bp.hit-boss-dmg",      0xA611, h_hit_scale,      USE_CHARGE },
    { "mm2.bp.hit-boss-destroy",  0xA612, h_hit_rec_boss,   USE_CHARGE },
    { "mm2.bp.hit-boss-final",    0xA61E, h_hit_restore,    USE_CHARGE },
};

void mm2_bp_refresh_hooks(void) {
    int on = (g_bp.slide ? USE_SLIDE : 0) | (g_bp.charge ? USE_CHARGE : 0) |
          ((mm2_proto_available() || mm2_coop_enabled()) ? USE_CHARACTER : 0) | (mm2_weapons_enabled() ? USE_WEAPONS : 0);
    for (size_t i = 0; i < sizeof SITES / sizeof SITES[0]; i++)
        nes_mod_set_function_hook_enabled(SITES[i].id, (SITES[i].use & on) != 0);
}

void mm2_bp_register(void) {
    mm2_coop_register();
    for (size_t i = 0; i < sizeof SITES / sizeof SITES[0]; i++)
        nes_mod_register_function_entry_plugin(SITES[i].id, SITES[i].addr, SITES[i].cb);
    mm2_charge_register();
    nes_mod_register_savestate_hook("mm2.backports", record_get, record_set);
    nes_mod_register_savestate_validator("mm2.backports", record_valid);
}
