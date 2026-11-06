/*
 * mm2_bp_slide.c - the Mega Man 4 slide in Mega Man 2.
 *
 * The slide runs on the game's own running state: while a slide is on, the
 * game's status stays "running" ($2C = 5) and its own handler moves Mega Man
 * (collisions, scrolling, conveyors, wind, ladders' absence, ground tests) with
 *   - the running speed table entry read as Mega Man 4's slide speed,
 *   - the terrain probes read as Mega Man 4's slide probes (low and wide),
 * both done by ROM read overrides (cyc_mod.h) that exist only while a slide
 * runs.  Hook sites do the rest: the dispatch site starts a slide (Down + A on
 * the ground), steers it (held direction, no shooting, jump-out and reverse
 * rules) and the after-run site counts it down and ends it (wall, timer,
 * stand-up test); the object-begin site draws Mega Man 4's slide pose in place
 * of the running frame; the sprites-done site draws the dust; the contact site
 * shrinks the enemy hurt box.
 *
 * Mega Man 4 reference (bank:address of the player's own image, verified in
 * docs/BACKPORTS.md): state 0 start 3C:8130, slide init 3C:8156, slide frame
 * 3C:8353, stand-up 3C:83C3; speed 2.5 px/frame for 26 frames (65 px); slide
 * Y = standing Y + 2; probes: feet y+10 at x-14/0/+14, sides x+-15 at y+0/+9.
 */
#include "mm2_bp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


/* ---- donor constants: where Mega Man 4 keeps them (payload bank:address) ---- */
enum {
    D_SLIDE_TIMER_B = 0x3C, D_SLIDE_TIMER_A = 0x8185,   /* LDA #$1A (26 frames) at 3C:8184 */
    D_SPR_B         = 0x0C, D_SPR_A         = 0x81D8,   /* sprite $1B: slide pose, 11 parts */
    D_OFFL_B        = 0x0C, D_OFFL_A        = 0x98EE,   /* part offsets (dy, dx), facing left */
    D_OFFR_B        = 0x0C, D_OFFR_A        = 0x9904,   /* ... facing right */
    D_TILE_B        = 0x00, D_TILE_A        = 0x8000,   /* tile t is at 8000 + 16 t in bank 0 */
};
enum { SLIDE_PARTS = 11, DUST_FRAMES = 26, SLIDE_FRAMES_MM4 = 26, HURT_FRAMES = 27, HURT_TILES = 15, POOL = SLIDE_PARTS + 3 + HURT_TILES };
/* the dust's three tiles and when each shows (8, 9, 9 frames) */
static const uint8_t DUST_TILE[3] = { 0x6C, 0x78, 0x79 };

/* ---- MM2 tile slots the slide borrows while it is on screen ----
 * Mega Man's ladder-climb poses (frameset 09/0A/15/16: tiles 3A 3B 3C 4A 4B 4C
 * 4D 59 5A 5B 5C) are drawn only by Mega Man himself and never while he
 * slides; the teleport beam's tiles (2F 30 31 ...) likewise.  The slide's 11
 * tiles and the dust's 3 take them, and the frame-end tile manager gives them
 * back as soon as no slide pose is in the OAM. */
static const uint8_t SLOT_SLIDE[SLIDE_PARTS] = { 0x3A, 0x3B, 0x3C, 0x4A, 0x4B, 0x4C, 0x4D, 0x59, 0x5A, 0x5B, 0x5C };
static const uint8_t SLOT_DUST[3] = { 0x2F, 0x30, 0x31 };
/* The hurt-in-slide poses (Mega Man 4 sprites $0D body and $0E sparks, 15 tiles) take Mega Man's other
 * pose-only tiles (never drawn while a slide pose is: Mega Man is the only user and the slide draws him). */
static const uint8_t SLOT_HURT[HURT_TILES] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x10 };

typedef struct { int8_t dy, dx; } Off;
typedef struct { int n; uint8_t slot[11]; uint8_t attr[11]; Off left[11], right[11]; } Pose;
typedef struct {
    Pose    hurt[2];               /* MM4 sprites $0D (body) and $0E (sparks); slots index SLOT_HURT */
    uint8_t hurt_pix[HURT_TILES][16];
    uint8_t tile[SLIDE_PARTS];     /* MM4 tile numbers, in part order */
    uint8_t attr[SLIDE_PARTS];
    Off     left[SLIDE_PARTS], right[SLIDE_PARTS];
    uint8_t pix[SLIDE_PARTS][16];  /* the 11 tiles' pixels, part order */
    uint8_t dust_pix[3][16];
    int     timer_frames;
    int     ok;
} SlideData;
static SlideData s_data;

/* ---- game ROM addresses (lsmmega/mm2; bank $0E at $8000, fixed bank at $C000) ---- */
enum {
    ROM_SPEED_INT    = 0x890C + 5,   /* megaman_status_xcoord_speed_table[5] */
    ROM_SPEED_FRAC   = 0x8917 + 5,
    ROM_HPROBE_Y0    = 0x8A7E,       /* check_horizontal_collision_ycoord_offset[0..2] */
    ROM_HPROBE_SCR0  = 0x8A81,       /* ... screen offsets [0..2] */
    ROM_HSIDE_RIGHT  = 0x896A,       /* ADC #$08: right probe */
    ROM_HSIDE_LEFT   = 0x89D6,       /* SBC #$08: left probe */
    ROM_VPROBE_X0    = 0x8CED,       /* check_vertical_collision_xcoord_offset[0..1] */
    ADDR_APPEAR_COLL = 0xCBA2,       /* _appearing_block_collision: probe a point */
};
typedef struct { uint16_t addr; uint8_t orig, slide; } Ovr;
static const Ovr OVR[] = {
    { ROM_SPEED_INT, 0x01, 0x02 }, { ROM_SPEED_FRAC, 0x60, 0x80 },             /* 2.5 px/frame */
    { ROM_HPROBE_Y0 + 0, 0xF4, 0x02 }, { ROM_HPROBE_Y0 + 1, 0xFC, 0x06 }, { ROM_HPROBE_Y0 + 2, 0x0B, 0x0B },
    { ROM_HPROBE_SCR0 + 0, 0xFF, 0x00 }, { ROM_HPROBE_SCR0 + 1, 0xFF, 0x00 },
    { ROM_HSIDE_RIGHT, 0x08, 0x0F }, { ROM_HSIDE_LEFT, 0x08, 0x0F },
    { ROM_VPROBE_X0 + 0, 0x07, 0x0E }, { ROM_VPROBE_X0 + 1, 0xF9, 0xF2 },
};
#define NOVR ((int)(sizeof OVR / sizeof OVR[0]))

static uint32_t prg_off(uint16_t a) { return a >= 0xC000 ? 0xFu * 0x4000 + (a - 0xC000u) : 0xEu * 0x4000 + (a - 0x8000u); }

static int s_ovr_on;
static void overrides(int on) {
    if (on == s_ovr_on) return;
    for (int i = 0; i < NOVR; i++) {
        if (on) cyc_mod_set_prg_read_override(prg_off(OVR[i].addr), OVR[i].orig, OVR[i].slide);
        else cyc_mod_remove_prg_read_override(prg_off(OVR[i].addr));
    }
    s_ovr_on = on;
}

/* ---- state (saved in the record) ---- */
typedef struct {
    uint8_t active, timer, dir;       /* dir: 1 right, 0 left */
    uint8_t stamp_dispatch;           /* dispatch ran this frame (pre done, post pending) */
    uint8_t x_before, scr_before;
    uint8_t pose_drawn;               /* the slide pose is in this frame's OAM */
    uint8_t tiles_in;                 /* slide tiles are in CHR RAM */
    uint8_t dust_on, dust_age, dust_flip, dust_scr, dust_x, dust_y;
    uint8_t hurt, hurt_age;           /* frames of Mega Man 4's crouched hurt left / elapsed */
    uint8_t backup[POOL][16];
    uint8_t bk_valid;
    uint8_t last_need;                /* the last frame's OAM page needed the slide tiles (kept through a frame with no sprite pass) */
} Slide;
static Slide S;
static int s_on;
static uint64_t s_stat[16];
enum { ST_START, ST_END_TIMER, ST_END_WALL, ST_END_FALL, ST_END_JUMP, ST_END_OTHER, ST_BLOCKED, ST_REVERSE, ST_HURT };

/* ---- isolated terrain probes: the game's own _appearing_block_collision ---- */
typedef struct { int x16; int y; } Pt;
static int probe_open(void) { return cyc_mod_isolate_begin(); }

static int probe_class(int x16, int y) { return mm2_bp_probe_class(x16, y); }
static int solid_h(int c) { return c == 1 || (c >= 5 && c <= 7); }

static int obj_x16(void) { return RAM(A_obj_screen) << 8 | RAM(A_obj_x); }
static int obj_y(void) { return RAM(A_obj_y); }

/* ---- donor extraction (mm2_slide_configure) ---- */
static void tiles_prepare(void);
/* a byte of the donor by CPU address while MM4 draws: bank $0C at $8000, $0D at $A000 */
static uint8_t mmb(unsigned a) { return mm4_byte(a < 0xA000 ? 0x0C : 0x0D, a); }
static int load_data(void) {
    if (!g_mm4.prg) return 0;
    SlideData *d = &s_data;
    memset(d, 0, sizeof *d);
    /* sprite $1B: [count-1][offset index] then (tile, attr) pairs */
    if (mm4_byte(D_SPR_B, D_SPR_A) != SLIDE_PARTS - 1) return 0;
    for (int i = 0; i < SLIDE_PARTS; i++) {
        d->tile[i] = mm4_byte(D_SPR_B, D_SPR_A + 2 + 2 * i);
        d->attr[i] = mm4_byte(D_SPR_B, D_SPR_A + 3 + 2 * i);
        d->left[i].dy = (int8_t)mm4_byte(D_OFFL_B, D_OFFL_A + 2 * i);
        d->left[i].dx = (int8_t)mm4_byte(D_OFFL_B, D_OFFL_A + 2 * i + 1);
        d->right[i].dy = (int8_t)mm4_byte(D_OFFR_B, D_OFFR_A + 2 * i);
        d->right[i].dx = (int8_t)mm4_byte(D_OFFR_B, D_OFFR_A + 2 * i + 1);
        for (int k = 0; k < 16; k++) d->pix[i][k] = mm4_byte(D_TILE_B, D_TILE_A + 16 * d->tile[i] + k);
    }
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 16; k++) d->dust_pix[i][k] = mm4_byte(D_TILE_B, D_TILE_A + 16 * DUST_TILE[i] + k);
    /* hurt in a slide: anim $11 = sprites $0D, $0E alternating (0D:$BE00/$BF00 -> record, B800/BA00 -> defs) */
    {
        unsigned ar = mm4_byte(0x0D, 0xBE00 + 0x11) | (unsigned)mm4_byte(0x0D, 0xBF00 + 0x11) << 8;
        uint8_t uniq[HURT_TILES];
        int nu = 0;
        if (mmb(ar + 1) != 2 || mmb(ar + 2) != 0x0D || mmb(ar + 3) != 0x0E) return 0;
        for (int s = 0; s < 2; s++) {
            unsigned sid = s == 0 ? 0x0D : 0x0E;
            unsigned dd = mm4_byte(0x0D, 0xB800 + sid) | (unsigned)mm4_byte(0x0D, 0xBA00 + sid) << 8;
            Pose *ps = &d->hurt[s];
            ps->n = mmb(dd) + 1;
            unsigned oi = mmb(dd + 1);
            if (ps->n > 11) return 0;
            for (int side = 0; side < 2; side++) {
                unsigned o = mm4_byte(0x0D, 0xBC00 + oi + (unsigned)side) | (unsigned)mm4_byte(0x0D, 0xBD00 + oi + (unsigned)side) << 8;
                for (int i = 0; i < ps->n; i++) {
                    Off *of = side ? &ps->right[i] : &ps->left[i];
                    of->dy = (int8_t)mmb(o + 2 * (unsigned)i);
                    of->dx = (int8_t)mmb(o + 2 * (unsigned)i + 1);
                }
            }
            for (int i = 0; i < ps->n; i++) {
                uint8_t tile = mmb(dd + 2 + 2 * (unsigned)i);
                ps->attr[i] = mmb(dd + 3 + 2 * (unsigned)i);
                int k = 0;
                while (k < nu && uniq[k] != tile) k++;
                if (k == nu) {
                    if (nu >= HURT_TILES) return 0;
                    uniq[nu++] = tile;
                }
                ps->slot[i] = (uint8_t)k;
            }
        }
        for (int k = 0; k < nu; k++)
            for (int b = 0; b < 16; b++) d->hurt_pix[k][b] = mm4_byte(D_TILE_B, D_TILE_A + 16 * uniq[k] + b);
    }
    /* the timer: LDA #$1A at 3C:8184 (operand at 8185) */
    d->timer_frames = mm4_byte(D_SLIDE_TIMER_B, D_SLIDE_TIMER_A);
    /* sanity: the first part is the face tile 2F, palette 1, and the timer is 26 */
    if (d->tile[0] != 0x2F || d->attr[0] != 0x01 || d->timer_frames != SLIDE_FRAMES_MM4) return 0;
    d->ok = 1;
    tiles_prepare();
    return 1;
}

/* ---- the tile manager (frame end) ---- */
static uint8_t s_slots[POOL];
static uint8_t s_allpix[POOL][16];
static void tiles_prepare(void) {
    for (int i = 0; i < SLIDE_PARTS; i++) { s_slots[i] = SLOT_SLIDE[i]; memcpy(s_allpix[i], s_data.pix[i], 16); }
    for (int i = 0; i < 3; i++) { s_slots[SLIDE_PARTS + i] = SLOT_DUST[i]; memcpy(s_allpix[SLIDE_PARTS + i], s_data.dust_pix[i], 16); }
    for (int i = 0; i < HURT_TILES; i++) { s_slots[SLIDE_PARTS + 3 + i] = SLOT_HURT[i]; memcpy(s_allpix[SLIDE_PARTS + 3 + i], s_data.hurt_pix[i], 16); }
}
static void tiles_give(void) {
    mm2_bp_tiles_take(s_slots, (const uint8_t (*)[16])s_allpix, POOL, S.backup, &S.bk_valid);
    S.tiles_in = 1;
}
static void tiles_return(void) {
    if (!S.tiles_in) return;
    mm2_bp_tiles_return(s_slots, (const uint8_t (*)[16])s_allpix, POOL, S.backup, S.bk_valid);
    S.tiles_in = 0;
}

/* ---- slide control ---- */

static void end_slide(int reason, int to_standing) {
    if (!S.active) return;
    S.active = 0;
    s_stat[reason]++;
    overrides(0);
    POKE(Z_slip, 0);
    POKE(Z_slip_frac, 0);
    if (to_standing) {
        /* Mega Man 4: state 0 (ground) the frame the slide ends */
        POKE(Z_status, 3);
        POKE(Z_hit_type, 0);
        POKE(A_obj_ptr, 0);
        POKE(A_anim_lo, 0);
        POKE(A_anim_hi, 0);
        POKE(A_xspd, 0);
        POKE(A_xspd_frac, 0);
    }
}

/* Mega Man 4 also refuses to stand up under a solid object (a platform or lift) that overlaps the standing box.
 * Mega Man 2's standable objects are the enemy-slot list ($160 half-width, $170 surface Y, objects $10-$1F) and
 * the item platforms ($5A0/$5A3 for objects 2-4); a standable object blocks when it is within the slider's width
 * and its body overlaps the standing head room (y-12 .. y+1).  The body is taken as surface Y .. surface Y +
 * 2 * (centre - surface), centre = the object's Y. */
static int solid_object_above(void) {
    int mx = (int)RAM(A_obj_x) + (int)RAM(A_obj_screen) * 256, my = obj_y();
    for (int pass = 0; pass < 2; pass++) {
        int n = pass == 0 ? 16 : 3;
        for (int i = 0; i < n; i++) {
            int half = RAM((uint16_t)((pass == 0 ? 0x160 : 0x5A0) + i));
            if (!half) continue;
            int slot = pass == 0 ? 0x10 + i : 2 + i;
            if (!(RAM((uint16_t)(A_obj_flag + slot)) & OBJ_EXISTS)) continue;
            int surf = RAM((uint16_t)((pass == 0 ? 0x170 : 0x5A3) + i)), cy = RAM((uint16_t)(A_obj_y + slot));
            int ox = RAM((uint16_t)(A_obj_x + slot)) + RAM((uint16_t)(A_obj_screen + slot)) * 256;
            if (abs(ox - mx) >= half + 14) continue;
            int bottom = surf + 2 * (cy - surf);
            if (bottom < surf) bottom = surf + 8;
            if (surf <= my + 1 && bottom >= my - 12) return 1;
        }
    }
    return 0;
}

/* stand-up: is the standing box above the slider free?  (Mega Man 4: probe y-14 at x-14/0/+14 in slide
 * coordinates; here the standing head line, y-12, at the same x spread.)  True when free. */
static int stand_free(void) {
    if (!probe_open()) return 1;
    int x = obj_x16(), y = obj_y(), ok = 1;
    static const int dx[3] = { -14, 0, 14 };
    for (int i = 0; i < 3 && ok; i++) {
        int c = probe_class(x + dx[i], y - 12);
        if (c != 0 && c != 4 && c != 2) ok = 0;    /* solid or spike above: blocked */
    }
    cyc_mod_isolate_end();
    return ok && !solid_object_above();
}

/* The same probe Mega Man 4 gates the jump-out on: the head clear of everything (type exactly 0). */
static int jump_free(void) {
    if (!probe_open()) return 1;
    int x = obj_x16(), y = obj_y(), ok = 1;
    static const int dx[3] = { -14, 0, 14 };
    for (int i = 0; i < 3 && ok; i++) {
        int c = probe_class(x + dx[i], y - 12);
        if (c != 0) ok = 0;
    }
    cyc_mod_isolate_end();
    return ok;
}

static int wall_ahead(int dir) {   /* Mega Man 4: one point at x+-15, y+4 */
    if (!probe_open()) return 0;
    int c = probe_class(obj_x16() + (dir ? 15 : -15), obj_y() + 4);
    cyc_mod_isolate_end();
    return solid_h(c);
}

static int can_start(void) {
    uint8_t st = RAM(Z_status);
    if (!(st == 3 || st == 4 || st == 5 || st == 7 || st == 8)) return 0;     /* on the ground */
    if (RAM(Z_ladder) > 1) return 0;               /* on a ladder's top ($35 = 1) Mega Man 4 slides as well */
    if (RAM(Z_out_of_screen)) return 0;
    if (RAM(Z_scroll_dir)) return 0;
    if (RAM(Z_boss_ai) == 0xFF) return 0;
    return (RAM(Z_joy_held) & BTN_DOWN) && (RAM(Z_joy_new) & BTN_A);
}

static void start_slide(void) {
    uint8_t held = RAM(Z_joy_held);
    int dir;
    if (held & BTN_RIGHT) dir = 1;
    else if (held & BTN_LEFT) dir = 0;
    else dir = (RAM(A_obj_flag) & OBJ_FACING_RIGHT) != 0;
    if (wall_ahead(dir)) { s_stat[ST_BLOCKED]++; return; }     /* no room: the A press is an ordinary jump */
    memset(&S.active, 0, offsetof(Slide, backup) - offsetof(Slide, active));
    S.active = 1;
    S.timer = (uint8_t)s_data.timer_frames;
    S.dir = (uint8_t)dir;
    s_stat[ST_START]++;
    overrides(1);
    POKE(Z_status, 5);
    /* the A press is not a jump */
    POKE(Z_joy_new, RAM(Z_joy_new) & (uint8_t)~BTN_A);
    /* dust: where Mega Man starts, facing the way he did before the slide */
    if (!S.dust_on) {
        S.dust_on = 1;
        S.dust_age = 0;
        S.dust_flip = (RAM(A_obj_flag) & OBJ_FACING_RIGHT) != 0;
        S.dust_scr = RAM(A_obj_screen);
        S.dust_x = RAM(A_obj_x);
        S.dust_y = (uint8_t)(RAM(A_obj_y) + 2);
    }
}

/* Hit while sliding (Mega Man 4: 3C:85DD): no knockback, the slide hit box and a hurt animation for 27 frames
 * (anim $11), then back to the slide state with its timer at 0, which stands up at once.  Mega Man 2's hit routine
 * has applied the damage, invincibility and the hit spark; the knockback it set is cancelled and the handler is
 * skipped for the hurt frames. */
static int hurt_hold(void) {
    POKE(Z_status, 5);
    POKE(Z_hit_type, 0);
    POKE(Z_scroll_dir, 0);
    POKE(A_xspd, 0);
    POKE(A_xspd_frac, 0);
    POKE(A_yspd, 0xFF);
    POKE(A_yspd_frac, 0xC0);
    S.hurt_age++;
    if (--S.hurt == 0) S.timer = 0;
    S.stamp_dispatch = 0;
    return 1;
}

/* before the game's handler this frame; nonzero = skip the handler */
static int slide_pre(void) {
    if (!S.active) {
        if (can_start()) start_slide();
        if (!S.active) return 0;
    } else if (S.hurt) {
        return hurt_hold();
    } else if (RAM(Z_status) == 2) {                       /* hit during the last frame */
        S.hurt = HURT_FRAMES;
        S.hurt_age = 0;
        s_stat[ST_HURT]++;
        return hurt_hold();
    } else {
        /* a slide in progress: the game must still think Mega Man runs */
        if (RAM(Z_status) != 5) { end_slide(ST_END_OTHER, 0); return 0; }
    }
    uint8_t held = RAM(Z_joy_held), fresh = RAM(Z_joy_new);
    uint8_t dirbit = S.dir ? BTN_RIGHT : BTN_LEFT, opp = S.dir ? BTN_LEFT : BTN_RIGHT;
    /* A: with Down held it is nothing; without, it jumps out when the head is clear */
    if (fresh & BTN_A) {
        if (!(held & BTN_DOWN) && jump_free()) { end_slide(ST_END_JUMP, 0); return 0; }
        fresh &= (uint8_t)~BTN_A;
    }
    /* reverse: the opposite direction turns the slide around and ends its timer */
    if ((held & opp) && !(held & dirbit)) {
        S.dir = !S.dir;
        S.timer = 0;
        s_stat[ST_REVERSE]++;
        dirbit = S.dir ? BTN_RIGHT : BTN_LEFT;
    }
    /* the game's turn/run code sees the slide direction held; no shooting while sliding; no climbing: Up/Down must
     * not reach the game's ladder code (Down at a ladder top climbs down) */
    held = (uint8_t)((held & ~(BTN_LEFT | BTN_RIGHT | BTN_B | BTN_UP | BTN_DOWN)) | dirbit);
    fresh &= (uint8_t)~(BTN_B | BTN_LEFT | BTN_RIGHT | BTN_UP | BTN_DOWN);
    fresh |= dirbit;
    POKE(Z_joy_held, held);
    POKE(Z_joy_new, fresh);
    POKE(Z_status, 5);
    POKE(Z_hit_type, 0);
    S.x_before = RAM(A_obj_x);
    S.scr_before = RAM(A_obj_screen);
    S.stamp_dispatch = 1;
    return 0;
}

/* after the game's handler this frame: wall, countdown, stand-up */
static void slide_post(void) {
    if (!S.active || !S.stamp_dispatch || S.hurt) return;
    S.stamp_dispatch = 0;
    if (RAM(Z_scroll_dir) && RAM(Z_status) == 5) {   /* a door or screen change: the game scrolls Mega Man itself */
        end_slide(ST_END_OTHER, 1);
        return;
    }
    uint8_t st = RAM(Z_status);
    if (st != 5) {                       /* no ground (it fell), a hit, a ladder... */
        end_slide(st == 6 ? ST_END_FALL : ST_END_OTHER, 0);
        return;
    }
    int hit_wall = RAM(A_obj_x) == S.x_before && RAM(A_obj_screen) == S.scr_before;
    if (!hit_wall && S.timer) S.timer--;
    if (S.timer && !hit_wall) return;
    if (stand_free()) end_slide(hit_wall ? ST_END_WALL : ST_END_TIMER, 1);
    else s_stat[ST_BLOCKED]++;           /* under a low ceiling: keep sliding */
}

/* ---- hook sites ---- */

int mm2_slide_dispatch(void) {   /* _run_megaman: status dispatch */
    slide_post();                /* a loop whose after-run site did not run (boss intros, Wily 5) */
    return slide_pre();
}

int mm2_slide_after_run(void) {  /* main loop: after _run_megaman */
    slide_post();
    return 0;
}

/* _object_common entered for the object in $2B: Mega Man 4's slide (or hurt) pose replaces his running frame */
int mm2_slide_object_begin(void) {
    if (!S.active || RAM(Z_sprite_slot) != 0) return 0;
    int z06 = RAM(0x06);
    const SlideData *d = &s_data;
    int right = (RAM(A_obj_flag) & OBJ_FACING_RIGHT) != 0;
    int x = bp_rel_x(RAM(A_obj_screen) << 8 | RAM(A_obj_x));      /* camera-relative, unclamped */
    int y = RAM(A_obj_y) + 2;                         /* Mega Man 4: slide Y = standing Y + 2 */
    int slot0 = z06 >> 2;
    CycModRegs r;
    cyc_mod_regs(&r);
    /* hurt: anim $11 alternates body ($0D) and sparks ($0E), 3 frames each */
    const Pose *hp = S.hurt ? &d->hurt[((S.hurt_age ? S.hurt_age - 1 : 0) / 3) & 1] : NULL;
    int n = hp ? hp->n : SLIDE_PARTS;
    for (int i = 0; i < n; i++) {
        const Off *o = hp ? (right ? &hp->right[i] : &hp->left[i]) : (right ? &d->right[i] : &d->left[i]);
        int px = x + o->dx;
        int py = y + o->dy;
        uint8_t tile = hp ? SLOT_HURT[hp->slot[i]] : SLOT_SLIDE[i];
        uint8_t attr = hp ? hp->attr[i] : d->attr[i];
        if (px < 0 || px > 255) {                     /* the game hides a part off the screen without using a slot */
            BP_WIDE_PART(px, py, tile, attr ^ (right ? 0x40 : 0), -1, slot0);
            continue;
        }
        if (z06 > 0xFC) { r.p |= 1; cyc_mod_set_regs(&r); return 1; }   /* OAM full: carry set */
        BP_WIDE_PART(px, py, tile, attr ^ (right ? 0x40 : 0), z06 >> 2, z06 >> 2);
        POKE((uint16_t)(A_oam + z06 + 0), (uint8_t)py);
        POKE((uint16_t)(A_oam + z06 + 1), tile);
        POKE((uint16_t)(A_oam + z06 + 2), (uint8_t)(attr ^ (right ? 0x40 : 0)));
        POKE((uint16_t)(A_oam + z06 + 3), (uint8_t)px);
        z06 += 4;
    }
    POKE(0x06, (uint8_t)z06);
    S.pose_drawn = 1;
    r.p &= (uint8_t)~1;                               /* CLC: drawn */
    cyc_mod_set_regs(&r);
    return 1;                                         /* handled: returns like the routine's RTS */
}

/* end of _sprites: the slide's dust */
int mm2_slide_sprites_done(void) {
    if (!S.dust_on) return 0;
    int z06 = RAM(0x06);
    int frame = S.dust_age < 9 ? 0 : S.dust_age < 18 ? 1 : 2;
    int x = bp_rel_x((int)S.dust_scr << 8 | S.dust_x);
    int dx = S.dust_flip ? -12 : 4;
    int px = x + dx;
    int dattr = 0x01 ^ (S.dust_flip ? 0x40 : 0);
    BP_SET_OBJECT(BP_OBJECT_DUST);       /* the dust is drawn after the last object: not Mega Man's */
    if (z06 != 0 && z06 <= 0xFC && (px < 0 || px > 255)) BP_WIDE_PART(px, S.dust_y + 4, SLOT_DUST[frame], dattr, -1, z06 >> 2);
    if (px >= 0 && px <= 255 && z06 != 0 && z06 <= 0xFC) {
        BP_WIDE_PART(px, S.dust_y + 4, SLOT_DUST[frame], dattr, z06 >> 2, z06 >> 2);
        POKE(A_oam + z06 + 0, (uint8_t)(S.dust_y + 4));
        POKE(A_oam + z06 + 1, SLOT_DUST[frame]);
        POKE(A_oam + z06 + 2, (uint8_t)(0x01 ^ (S.dust_flip ? 0x40 : 0)));
        POKE(A_oam + z06 + 3, (uint8_t)px);
        POKE(0x06, (uint8_t)(z06 + 4));
        S.pose_drawn = 1;
    }
    BP_SET_OBJECT(-1);
    return 0;
}

/* _object_hit, the vertical compare: A = |Mega Man y - enemy y|.  The slide hurt box is Mega Man 4's:
 * centred 2 lower and 8 shorter. */
int mm2_slide_contact(void) {
    if (!S.active) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    int ey = RAM((uint16_t)(A_obj_y + r.x));
    int dy = (RAM(A_obj_y) + 2) - ey;
    if (dy < 0) dy = -dy;
    dy += 8;
    r.a = (uint8_t)(dy > 255 ? 255 : dy);
    cyc_mod_set_regs(&r);
    return 0;
}

int mm2_slide_active(void) { return S.active; }

/* ---- host glue ---- */

void mm2_slide_configure(int enabled) {
    if (enabled && !load_data()) {
        fprintf(stderr, "[Mods] slide: the Mega Man 4 image does not hold the expected slide data\n");
        enabled = 0;
    }
    if (!enabled && s_on) {
        end_slide(ST_END_OTHER, 0);
        tiles_return();
        overrides(0);
    }
    s_on = enabled;
    g_bp.slide = enabled;
}

void mm2_slide_reset(void) {
    memset(&S, 0, sizeof S);
    memset(s_stat, 0, sizeof s_stat);
    overrides(0);
}

/* The pose was drawn this frame, or the game ran no sprite pass (a lag frame sends the last page again) and that page needed them. */
static int need_now(void) {
    if (S.pose_drawn) return 1;
    return S.last_need && !mm2_bp_pass_done();
}

void mm2_slide_frame_end(void) {
    /* The slide pose or its dust is in the OAM the next NMI sends: have their tiles in CHR RAM; otherwise give
     * the borrowed slots back.  Done between frames so the PPU never draws a half-changed table. */
    int need = need_now();
    S.last_need = (uint8_t)need;
    S.pose_drawn = 0;
    if (S.dust_on) {
        if (++S.dust_age >= DUST_FRAMES + 1) S.dust_on = 0;
    }
    if (need && !S.tiles_in) tiles_give();
    else if (!need && S.tiles_in) tiles_return();
}

/* The next frame's tiles are about to be written into CHR RAM at this frame's end (mm2_slide_frame_end): the host
 * composes the widescreen picture first (src/mm2_host.c), which reads CHR as this frame used it. */
int mm2_slide_tiles_pending(void) { return need_now() != (S.tiles_in != 0); }

/* A CHR tile id the slide (pose, dust, hurt poses) may hold in CHR RAM: other borrowers must stay off it. */
int mm2_slide_owns_tile(int id) {
    for (int i = 0; i < SLIDE_PARTS; i++) if (SLOT_SLIDE[i] == id) return 1;
    for (int i = 0; i < 3; i++) if (SLOT_DUST[i] == id) return 1;
    for (int i = 0; i < HURT_TILES; i++) if (SLOT_HURT[i] == id) return 1;
    return 0;
}

int mm2_slide_state_get(uint8_t *buf, int cap) {
    if ((size_t)cap < sizeof S) return -1;
    memcpy(buf, &S, sizeof S);
    return (int)sizeof S;
}

int mm2_slide_state_set(const uint8_t *buf, int len) {
    if (len != (int)sizeof S) return 0;
    memcpy(&S, buf, sizeof S);
    overrides(S.active);     /* host policy is not in the machine state */
    return 1;
}

int mm2_slide_json(char *buf, int cap) {
    return snprintf(buf, (size_t)cap, "\"slide\":{\"on\":%d,\"active\":%d,\"timer\":%d,\"dir\":%d,\"tiles\":%d,\"dust\":%d,\"hurt\":%d,\"starts\":%llu,\"blocked\":%llu,\"hurts\":%llu}",
                    s_on, S.active, S.timer, S.dir, S.tiles_in, S.dust_on, S.hurt, (unsigned long long)s_stat[ST_START],
                    (unsigned long long)s_stat[ST_BLOCKED], (unsigned long long)s_stat[ST_HURT]);
}
