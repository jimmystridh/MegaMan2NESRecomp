/* mm2_ws_game.c - the game's own logic under the widescreen mod.
 *
 * Spawning: home/find_objects.asm keeps two table cursors per kind (enemies,
 * items) and brings an entry to life when its (screen, X) enters the window
 * [camera, camera + 255], the camera's screen and X in $20/$1F.  The window is
 * computed into $08-$0B and compared there; the hook at that point widens it
 * to the part of the stage the wide view shows, limited to the current
 * horizontal run (the screens a section scrolls through: $14-$15), so a
 * shaft or a boss room never spawns what lies beside it in the map. */
#include "mm2_ws.h"

#include <stdio.h>
#include <string.h>

#include "mod_function_hooks.h"

int g_mm2_view_width = 256;

static int s_enabled;
static uint64_t s_stat[8];
enum { ST_SPAWN_WIDE, ST_SPAWN_CLASSIC, ST_FRAMES_ENEMY, ST_FRAMES_WEAPON, ST_KILL_NATIVE, ST_KILL_MARGIN, ST_HIT_NATIVE, ST_HIT_MARGIN, ST_WEAPON_MARGIN };
static uint8_t s_was_killed[32], s_prev_hp[32];

uint64_t mm2_game_stat(int which) { return which >= 0 && which < 8 ? s_stat[which] : 0; }

void mm2_game_reset(void) { memset(s_stat, 0, sizeof s_stat); }
/* Evidence for the probes: enemies the player's weapons killed (the handler's
 * kill sets the type to $06, 'killed'), by whether they stood in the native
 * picture or beyond it. */
void mm2_game_frame_end(void) {
    int cam = camera16();
    for (int k = 0x10; k < 0x20; k++) {
        int killed = (RAM(RAM_aobject_flag + k) & 0x80) && RAM(RAM_aobject_pointer + k) == 0x06;
        if (killed && !s_was_killed[k]) {
            int rel = (RAM(RAM_aobject_screen + k) << 8 | RAM(RAM_aobject_xcoord + k)) - cam;
            s_stat[rel < 0 || rel >= 256 ? ST_KILL_MARGIN : ST_KILL_NATIVE]++;
        }
        s_was_killed[k] = (uint8_t)killed;
        int hp = RAM(0x06C0 + k);
        if ((RAM(RAM_aobject_flag + k) & 0x80) && s_prev_hp[k] && hp < s_prev_hp[k] && hp != 0x14) {
            int rel = (RAM(RAM_aobject_screen + k) << 8 | RAM(RAM_aobject_xcoord + k)) - cam;
            s_stat[rel < 0 || rel >= 256 ? ST_HIT_MARGIN : ST_HIT_NATIVE]++;
        }
        s_prev_hp[k] = (uint8_t)((RAM(RAM_aobject_flag + k) & 0x80) ? hp : 0);
    }
    for (int k = 2; k <= 9; k++) {
        if (!(RAM(RAM_aobject_flag + k) & 0x80)) continue;
        int rel = (RAM(RAM_aobject_screen + k) << 8 | RAM(RAM_aobject_xcoord + k)) - cam;
        if (rel < 0 || rel >= 256) s_stat[ST_WEAPON_MARGIN]++;
    }
}

/* The wide view's world span for the camera now: left inclusive, right inclusive. */
void mm2_game_view(int *left, int *right) {
    int cam = camera16();
    int w = g_mm2_view_width;
    int run_left = mm2_run_left(RAM(RAM_zstart_scrolling_mapset));
    int run_right = mm2_run_right(RAM(RAM_zend_scrolling_mapset));
    if (w <= 256 || cam < run_left || cam + 256 > run_right) {
        *left = cam;
        *right = cam + 255;
        return;
    }
    int nx0;
    int vl = mm2_view_left(cam, w, run_left, run_right, &nx0);
    int l = vl < run_left ? run_left : vl;
    int r = vl + w - 1;
    if (r > run_right - 1) r = run_right - 1;
    if (l > cam) l = cam;
    if (r < cam + 255) r = cam + 255;
    *left = l;
    *right = r;
}

static int find_objects_hook(uint16_t addr) {
    (void)addr;
    if (g_mm2_spawns != MM2_SPAWN_WIDENED || g_mm2_view_width <= 256) { s_stat[ST_SPAWN_CLASSIC]++; return 0; }
    int l, r;
    mm2_game_view(&l, &r);
    POKE(0x08, (uint8_t)r);
    POKE(0x09, (uint8_t)(r >> 8));
    POKE(0x0A, (uint8_t)l);
    POKE(0x0B, (uint8_t)(l >> 8));
    s_stat[ST_SPAWN_WIDE]++;
    return 0;
}

/* ---- objects beyond the 4:3 picture ----
 *
 * Every on-screen decision of the object phases is made in the camera's 8-bit
 * frame: the enemy loop (bank $0E $925B) computes, for slot X, $2E = X - camera
 * (8 bits) and $2F = its high byte before dispatching the handler; a nonzero
 * $2F deletes the object (home _check_items_object_set_flags_common), the
 * mover (_run_check_object_vertical_bool_oob_move) deletes it outside
 * [8, $F8) of the camera, and every hit test compares 8-bit values that wrap
 * at 256.  An object in the margin would be deleted, or hit what stands 256
 * pixels away from it.
 *
 * While the widened view is on, an object inside it but near or beyond the
 * native picture runs its handler in its own frame: the camera ($1F/$20) is
 * placed so the object stands at $80, Mega Man's $2D and every weapon's
 * collision X are expressed against it (saturated to +-127: farther than any
 * hit box), and $2F is zero.  Everything the handler computes is then the
 * vanilla computation of an object in the middle of the screen: no deletion,
 * no wrapped comparison.  An object outside the widened view keeps the real
 * camera and is deleted as in the original.  The loop's continuation
 * restores the camera and the values; an object deep inside the picture
 * (48-207) is never touched, so the original frame's behavior is bit exact
 * there.  The weapon loop (home $DCD0) does the same per weapon. */

enum { NEAR_LO = 48, NEAR_HI = 208 };
enum { OBJ_SLOTS = 32, WEAPON_CX = 0x06E0 };

static struct {
    int active;
    uint8_t cam_lo, cam_hi, z2d;
    uint8_t cx[16];
} s_e;                         /* the enemy handler running in its own frame */
static struct { int active; uint8_t cam_lo, cam_hi; } s_w;

static inline int obj16(int slot) { return RAM(RAM_aobject_screen + slot) << 8 | RAM(RAM_aobject_xcoord + slot); }
static inline int sat8(int d) { return 0x80 + (d < -127 ? -127 : d > 127 ? 127 : d); }
static inline int clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

/* The object is inside the widened view but not deep in the native picture. */
static int needs_frame(int slot) {
    if (!s_enabled || g_mm2_view_width <= 256) return 0;
    int e = obj16(slot), rel = e - camera16();
    if (rel >= NEAR_LO && rel < NEAR_HI) return 0;
    int wl, wr;
    mm2_game_view(&wl, &wr);
    return e >= wl && e <= wr;
}

static void set_camera(int cam) {
    POKE(RAM_zscreen_xcoord, (uint8_t)cam);
    POKE(RAM_zscreen_id, (uint8_t)(cam >> 8));
}

static int enemy_begin_hook(uint16_t addr) {
    (void)addr;
    s_e.active = 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    int slot = r.x & 0x1F;
    if (slot < 0x10 || !needs_frame(slot)) return 0;
    int e = obj16(slot), mm = obj16(0);
    s_e.cam_lo = RAM(RAM_zscreen_xcoord);
    s_e.cam_hi = RAM(RAM_zscreen_id);
    s_e.z2d = RAM(0x2D);
    for (int k = 2; k <= 9; k++) {
        s_e.cx[k] = RAM(WEAPON_CX + k);
        POKE(WEAPON_CX + k, (uint8_t)sat8(obj16(k) - e));
    }
    set_camera(e - 0x80);
    POKE(0x2D, (uint8_t)sat8(mm - e));
    POKE(0x2E, 0x80);
    POKE(0x2F, 0);
    s_e.active = 1;
    s_stat[ST_FRAMES_ENEMY]++;
    return 0;
}

static int enemy_next_hook(uint16_t addr) {
    (void)addr;
    if (!s_e.active) return 0;
    POKE(RAM_zscreen_xcoord, s_e.cam_lo);
    POKE(RAM_zscreen_id, s_e.cam_hi);
    POKE(0x2D, s_e.z2d);
    for (int k = 2; k <= 9; k++) POKE(WEAPON_CX + k, s_e.cx[k]);
    s_e.active = 0;
    return 0;
}

static int weapon_begin_hook(uint16_t addr) {
    (void)addr;
    s_w.active = 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    int slot = r.x & 0x0F;
    if (!needs_frame(slot)) return 0;
    s_w.cam_lo = RAM(RAM_zscreen_xcoord);
    s_w.cam_hi = RAM(RAM_zscreen_id);
    set_camera(obj16(slot) - 0x80);
    s_w.active = 1;
    s_stat[ST_FRAMES_WEAPON]++;
    return 0;
}

static int weapon_next_hook(uint16_t addr) {
    (void)addr;
    if (!s_w.active) return 0;
    POKE(RAM_zscreen_xcoord, s_w.cam_lo);
    POKE(RAM_zscreen_id, s_w.cam_hi);
    /* the weapon's collision X as the original frame has it (the enemy phase
     * rewrites it per enemy where an enemy runs in its own frame) */
    int slot = RAM(RAM_zsprites_pointer) & 0x0F;
    POKE(WEAPON_CX + slot, (uint8_t)clamp8(obj16(slot) - camera16()));
    s_w.active = 0;
    return 0;
}

static int init_checkpoint_hook(uint16_t addr) {
    (void)addr;
    mm2_world_reset();
    return 0;
}

static const char *SITES[] = {
    "mm2.widescreen.init-checkpoint",
    "mm2.widescreen.find-objects", "mm2.widescreen.enemy-a",  "mm2.widescreen.enemy-b",  "mm2.widescreen.enemy-next-a",
    "mm2.widescreen.enemy-next-b", "mm2.widescreen.weapon-a", "mm2.widescreen.weapon-b", "mm2.widescreen.weapon-next",
};

void mm2_game_configure(int enabled) {
    s_enabled = enabled;
    s_e.active = s_w.active = 0;
    for (size_t i = 0; i < sizeof SITES / sizeof SITES[0]; i++) nes_mod_set_function_hook_enabled(SITES[i], enabled);
}

int mm2_game_json(char *buf, int cap) {
    int used = 0, margin = 0, cam = camera16();
    for (int k = 0x10; k < 0x20; k++) {
        if (!(RAM(RAM_aobject_flag + k) & 0x80)) continue;
        used++;
        int rel = (RAM(RAM_aobject_screen + k) << 8 | RAM(RAM_aobject_xcoord + k)) - cam;
        if (rel < 0 || rel >= 256) margin++;
    }
    int n = snprintf(buf, (size_t)cap, "\"enemy_slots\":%d,\"enemy_margin\":%d,", used, margin);
    return n + snprintf(buf + n, (size_t)(cap - n), "\"hits_native\":%llu,\"hits_margin\":%llu,\"weapon_margin_frames\":%llu,\"kills_native\":%llu,\"kills_margin\":%llu,\"spawn_wide\":%llu,\"spawn_classic\":%llu,\"enemy_frames\":%llu,\"weapon_frames\":%llu",
                    (unsigned long long)s_stat[ST_HIT_NATIVE], (unsigned long long)s_stat[ST_HIT_MARGIN], (unsigned long long)s_stat[ST_WEAPON_MARGIN], (unsigned long long)s_stat[ST_KILL_NATIVE], (unsigned long long)s_stat[ST_KILL_MARGIN], (unsigned long long)s_stat[ST_SPAWN_WIDE], (unsigned long long)s_stat[ST_SPAWN_CLASSIC],
                    (unsigned long long)s_stat[ST_FRAMES_ENEMY], (unsigned long long)s_stat[ST_FRAMES_WEAPON]);
}

void mm2_game_register(void) {
    if (!nes_mod_register_function_entry_plugin("mm2.widescreen.find-objects", 0xD670, find_objects_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.init-checkpoint", 0xC4CD, init_checkpoint_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.enemy-a", 0x9281, enemy_begin_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.enemy-b", 0x92B8, enemy_begin_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.enemy-next-a", 0x9299, enemy_next_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.enemy-next-b", 0x92E7, enemy_next_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.weapon-a", 0xDCDD, weapon_begin_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.weapon-b", 0xDCF7, weapon_begin_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.weapon-next", 0xDCE9, weapon_next_hook))
        fprintf(stderr, "[Widescreen] Failed to register the game hooks\n");
}
