/* mm2_ws_sprites.c - the wide sprite list.
 *
 * The game's object drawing (home/sprites.asm _object_common) computes each
 * sprite part's X as 8 bits: (object X - camera X) + the part's offset, and
 * hides a part whose sum carries.  An object beyond the native screen would
 * wrap to the opposite side, and one only partly inside loses its outside
 * parts.  The hook sites record every part of every object with its true
 * world-relative X from the object's 16-bit position; at the OAM DMA the list
 * is latched with the OAM page and the camera.  The compositor draws from
 * that list (plus the slots no object wrote: the health bars, READY).  A part
 * the game would have written at a wrapped position is hidden in its OAM
 * (without using a slot) so the 64-slot budget is not spent on phantoms. */
#include "mm2_ws.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mod_function_hooks.h"
#include "mod_savestate.h"

Mm2Frame g_mm2_frame;
static int s_scene_stage;

typedef struct {
    Mm2Part parts[MM2_MAX_PARTS];
    int     count;
    int     owner[64];        /* OAM slot -> part index, -1 none */
    uint8_t objslot[MM2_MAX_PARTS];   /* the object (slot $2B) that drew the part */
    int     hud_start[4], hud_count;
    int     cam;              /* world X of the camera this page was drawn with */
    int     object_rel;       /* current object's world X - camera X */
    int     cur;              /* current part index, -1 none */
    uint8_t z00;
    int     z00_restore;
} PageState;
static PageState s_b;

static int s_enabled;
static uint64_t s_stat[8]; /* 0 parts, 1 phantoms hidden, 2 overflow, 3 latches, 4 hud parts, 5 foreign */

enum { ST_PARTS, ST_PHANTOMS, ST_OVERFLOW, ST_LATCHES, ST_HUD, ST_FOREIGN };

/* Mega Man (object slot 0) at the last latch: parts the game wrote to OAM, parts in the wide list, and the OAM
 * slots whose entry differs from the part that claims them (tile, attribute, Y or an in-range X). */
static int s_mm_emit, s_mm_total, s_mism;
void mm2_sprites_pose(int *emit, int *total, int *mism) { *emit = s_mm_emit; *total = s_mm_total; *mism = s_mism; }

uint64_t mm2_sprites_stat(int which) { return which >= 0 && which < 8 ? s_stat[which] : 0; }

void mm2_sprites_reset(void) {
    s_scene_stage = 0;
    memset(&s_b, 0, sizeof s_b);
    for (int i = 0; i < 64; i++) s_b.owner[i] = -1;
    s_b.cur = -1;
    memset(&g_mm2_frame, 0, sizeof g_mm2_frame);
    g_mm2_frame.version = 5;
    memset(s_stat, 0, sizeof s_stat);
}

static void page_reset(void) {
    s_b.count = 0;
    s_b.hud_count = 0;
    for (int i = 0; i < 64; i++) s_b.owner[i] = -1;
    s_b.cur = -1;
    s_b.z00_restore = 0;
}

/* ---- hook sites (game.toml) ---- */

static int sprites_init_hook(uint16_t addr) {
    (void)addr;
    page_reset();
    return 0;
}

static int s_sprites_calls;
int  mm2_scene_get(void) { return s_scene_stage; }
void mm2_scene_set(int on) { s_scene_stage = on != 0; }

/* The scene is a stage from the stage's start ($80AB) or any _sprites call (all callers are stage code:
 * the main loop, scrolling, item pickups, the teleport beam, bosses, death) until the game enters a
 * scene of its own: stage select, the pause menu, the Wily castle, the title, game over, the weapon
 * get, the ending or the credits (the jump tables of banks $0D and $09).  Water frames that skip
 * _sprites keep the scene; the pause menu ends it until the next _sprites. */
static int scene_on_hook(uint16_t addr) {
    (void)addr;
    s_scene_stage = 1;
    return 0;
}
static int scene_off_hook(uint16_t addr) {
    (void)addr;
    s_scene_stage = 0;
    return 0;
}

static int sprites_hook(uint16_t addr) {
    (void)addr;
    s_sprites_calls++;
    s_scene_stage = 1;
    return 0;
}

static int object_begin_hook(uint16_t addr) {
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    int slot = r.x & 0x1F;
    int obj = RAM(RAM_aobject_screen + slot) << 8 | RAM(RAM_aobject_xcoord + slot);
    s_b.cam = camera16();
    s_b.object_rel = obj - s_b.cam;
    s_b.cur = -1;
    return 0;
}

static int part_hook(uint16_t addr) {
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    int slot_off = r.x, offset = (int8_t)r.a;
    if (s_b.count >= MM2_MAX_PARTS) {
        s_stat[ST_OVERFLOW]++;
        s_b.cur = -1;
        return 0;
    }
    Mm2Part *p = &s_b.parts[s_b.count];
    int rel = s_b.object_rel + offset;
    p->rel = (int16_t)rel;
    p->tile = RAM(RAM_OAM + 1 + slot_off);
    p->y = RAM(RAM_OAM + slot_off);
    p->attr = RAM(RAM_OAM + 2 + slot_off);
    p->key = (uint8_t)(slot_off >> 2);
    p->flags = 0;
    s_b.objslot[s_b.count] = RAM(RAM_zsprites_pointer) & 0x1F;
    s_b.cur = s_b.count++;
    s_stat[ST_PARTS]++;
    /* The game writes x = (object X - camera X) & 255 + offset if that does not
     * carry.  If that lands anywhere but the true column, force its hidden
     * path (offset +127, X 255: carry), so no phantom takes an OAM slot.  Only with widened spawns:
     * with 4:3 spawns the guest's OAM is the stock game's, phantoms included (the compositor draws
     * the parts list, not the OAM). */
    uint8_t z00 = RAM(0x00);
    int native = z00 + offset;
    if (g_mm2_spawns == MM2_SPAWN_WIDENED && g_mm2_view_width > 256 && native >= 0 && native <= 255 && native != rel) {
        s_b.z00 = z00;
        s_b.z00_restore = 1;
        POKE(0x00, 0xFF);
        r.a = 0x7F;
        r.p &= (uint8_t)~0x80;      /* the BMI after CLC tests N of the offset just loaded */
        cyc_mod_set_regs(&r);
        s_stat[ST_PHANTOMS]++;
    }
    return 0;
}

static int part_emit_hook(uint16_t addr) {
    (void)addr;
    if (s_b.cur < 0) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    s_b.parts[s_b.cur].flags |= MM2_PART_EMITTED;
    if ((r.x >> 2) < 64) s_b.owner[r.x >> 2] = s_b.cur;
    return 0;
}

static int part_join_hook(uint16_t addr) {
    (void)addr;
    if (s_b.z00_restore) {
        POKE(0x00, s_b.z00);
        s_b.z00_restore = 0;
    }
    return 0;
}

static int hud_bar_hook(uint16_t addr) {
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (s_b.hud_count < 4) s_b.hud_start[s_b.hud_count++] = r.x >> 2;
    return 0;
}

static int s_add_obj = -1;
void mm2_sprites_set_object(int slot) { s_add_obj = slot; }
int mm2_sprites_add_native(int rel, int y, int tile, int attr, int oam_slot, int key) {
    if (!s_enabled || cyc_mod_isolated()) return -1;     /* never from an isolated call (the 4:3-spawn previews) */
    if (s_b.count >= MM2_MAX_PARTS) {
        s_stat[ST_OVERFLOW]++;
        return -1;
    }
    Mm2Part *p = &s_b.parts[s_b.count];
    p->rel = (int16_t)rel;
    p->y = (uint8_t)y;
    p->tile = (uint8_t)tile;
    p->attr = (uint8_t)attr;
    p->key = (uint8_t)key;
    p->flags = oam_slot >= 0 ? MM2_PART_EMITTED : 0;
    s_b.objslot[s_b.count] = (uint8_t)(s_add_obj >= 0 ? s_add_obj : RAM(RAM_zsprites_pointer) & 0x1F);
    if (oam_slot >= 0 && oam_slot < 64) s_b.owner[oam_slot] = s_b.count;
    s_b.count++;
    s_stat[ST_PARTS]++;
    return s_b.count - 1;
}

void mm2_sprites_set_part_tile(int part, int tile) {
    if (!s_enabled || part < 0 || part >= s_b.count) return;
    s_b.parts[part].tile = (uint8_t)tile;
}

static int cmp_key(const void *a, const void *b) {
    const Mm2Part *p = a, *q = b;
    if (p->key != q->key) return p->key < q->key ? -1 : 1;
    return 0;
}

/* The OAM page is final: latch it with the list, the camera and the run. */
static int oam_dma_hook(uint16_t addr) {
    (void)addr;
    Mm2Frame *f = &g_mm2_frame;
    f->valid = 1;
    f->stage = RAM(RAM_zcurrent_stage);
    f->scroll_direction = RAM(RAM_zscroll_direction);
    f->cam = camera16();
    f->run_start = RAM(RAM_zstart_scrolling_mapset);
    f->run_end = RAM(RAM_zend_scrolling_mapset);
    f->scroll_index = RAM(0x38);
    f->gameplay = s_sprites_calls > 0;
    f->stage_on = (uint8_t)s_scene_stage;
    s_sprites_calls = 0;
    { int cl, cr; mm2_world_component(f->stage, f->scroll_index, f->run_start, f->run_end, &cl, &cr); f->comp_left = (uint8_t)cl; f->comp_right = (uint8_t)cr; }
    f->next_comp_left = f->comp_left;
    f->next_comp_right = f->comp_right;
    f->next_start = f->run_start;
    f->next_end = f->run_end;
    f->next_screen = (uint8_t)(f->cam >> 8);
    if (f->scroll_direction & 1) {
        int ns, ne, sc;
        if (mm2_world_vertical_target(f->stage, f->scroll_index, f->scroll_direction == 3 ? 3 : 1, f->cam >> 8,
                                      f->run_start, f->run_end, &ns, &ne, &sc)) {
            f->next_start = (uint8_t)ns;
            f->next_end = (uint8_t)ne;
            f->next_screen = (uint8_t)sc;
            { int cl, cr; mm2_world_component(f->stage, f->scroll_index + (sc < f->run_start ? -1 : 1), ns, ne, &cl, &cr); f->next_comp_left = (uint8_t)cl; f->next_comp_right = (uint8_t)cr; }
        }
    }
    memcpy(f->oam, mm2_ram + RAM_OAM, 256);
    int n = 0;
    for (int i = 0; i < s_b.count && n < MM2_MAX_PARTS; i++) f->parts[n++] = s_b.parts[i];
    /* slots no object routine wrote: the health bars, READY, ... */
    uint8_t hud[64] = { 0 };
    for (int h = 0; h < s_b.hud_count; h++)
        for (int k = 0; k < 7; k++) if (s_b.hud_start[h] + k < 64) hud[s_b.hud_start[h] + k] = 1;
    uint16_t phantoms = 0;
    for (int s = 0; s < 64 && n < MM2_MAX_PARTS; s++) {
        if (s_b.owner[s] >= 0) continue;
        const uint8_t *o = f->oam + s * 4;
        if (o[0] >= 0xEF) continue;
        Mm2Part *p = &f->parts[n++];
        p->y = o[0];
        p->tile = o[1];
        p->attr = o[2];
        p->rel = o[3];
        p->key = (uint8_t)s;
        p->flags = hud[s] ? MM2_PART_HUD : MM2_PART_FOREIGN;
        s_stat[hud[s] ? ST_HUD : ST_FOREIGN]++;
    }
    f->count = (uint16_t)n;
    f->phantoms = phantoms;
    s_mm_emit = s_mm_total = s_mism = 0;
    for (int i = 0; i < s_b.count; i++)
        if (s_b.objslot[i] == 0) { s_mm_total++; if (s_b.parts[i].flags & MM2_PART_EMITTED) s_mm_emit++; }
    for (int s = 0; s < 64; s++) {
        int pi = s_b.owner[s];
        if (pi < 0) continue;
        const uint8_t *o = f->oam + s * 4;
        Mm2Part *p = &s_b.parts[pi];
        /* the attribute can still change after the part hook (the behind-background bit of some stages): the page
         * the PPU gets is the truth for what the part looks like; the copy already in f->parts is updated too */
        p->attr = o[2];
        if (pi < n) f->parts[pi].attr = o[2];        /* f->parts[0..s_b.count) is s_b.parts in order */
        if (o[0] != p->y || o[1] != p->tile || o[2] != p->attr || (p->rel >= 0 && p->rel <= 255 && o[3] != (uint8_t)p->rel)) s_mism++;
    }
    qsort(f->parts, (size_t)n, sizeof f->parts[0], cmp_key);
    s_stat[ST_LATCHES]++;
    return 0;
}

/* ---- configuration ---- */

static const struct { const char *id; } SITES[] = {
    { "mm2.widescreen.sprites-init" }, { "mm2.widescreen.sprites" }, { "mm2.widescreen.object-begin" },
    { "mm2.widescreen.part" },         { "mm2.widescreen.part-emit" }, { "mm2.widescreen.part-join" },
    { "mm2.widescreen.hud-bar" },      { "mm2.widescreen.oam-dma" },
    { "mm2.widescreen.scene-on" },     { "mm2.widescreen.scene-stage-select" }, { "mm2.widescreen.scene-menu" },
    { "mm2.widescreen.scene-castle" }, { "mm2.widescreen.scene-intro" },        { "mm2.widescreen.scene-game-over" },
    { "mm2.widescreen.scene-ending" }, { "mm2.widescreen.scene-get-weapon" },   { "mm2.widescreen.scene-staff-roll" },
    { "mm2.widescreen.scene-credit-init" }, { "mm2.widescreen.scene-credit" },
};

void mm2_sprites_configure(int enabled) {
    s_enabled = enabled;
    for (size_t i = 0; i < sizeof SITES / sizeof SITES[0]; i++) nes_mod_set_function_hook_enabled(SITES[i].id, enabled);
}

/* ---- save states: the latched frame the next picture is drawn from ---- */

/* The record: the latched frame and the page being built.  A frame boundary can fall inside _sprites (a lag
 * frame), between two parts of an object, so the page (current object, parts so far, the $00 the part hook
 * changed) is part of the state: a loaded state must make the same hide-or-emit decisions as the run it came from. */
typedef struct {
    Mm2Frame  frame;
    PageState page;
    int32_t   sprites_calls;
    uint32_t  magic;
} FrameRecord;
enum { FRAME_RECORD_MAGIC = 0x50473032 };

static int save_frame(uint8_t *data, int cap) {
    if (cap < (int)sizeof(FrameRecord)) return -1;
    static FrameRecord r;
    memset(&r, 0, sizeof r);
    g_mm2_frame.z00_restore = (uint8_t)s_b.z00_restore;
    g_mm2_frame.z00 = s_b.z00;
    r.frame = g_mm2_frame;
    r.page = s_b;
    r.sprites_calls = s_sprites_calls;
    r.magic = FRAME_RECORD_MAGIC;
    memcpy(data, &r, sizeof r);
    return (int)sizeof r;
}
/* A record of another layout (a state saved by an earlier build of the mod) loads as an empty
 * frame: the first picture after it is the native one and the next OAM DMA latches a real one. */
static int validate_frame(const uint8_t *data, int len) {
    (void)data;
    (void)len;
    return 1;
}
static int load_frame(const uint8_t *data, int len) {
    uint32_t version = 0;
    memset(&g_mm2_frame, 0, sizeof g_mm2_frame);
    g_mm2_frame.version = 5;
    page_reset();
    s_sprites_calls = 0;
    if (len == (int)sizeof(FrameRecord)) {
        static FrameRecord r;
        memcpy(&r, data, sizeof r);
        memcpy(&version, &r.frame, sizeof version);
        if (version == 5 && r.magic == FRAME_RECORD_MAGIC) {
            g_mm2_frame = r.frame;
            s_b = r.page;
            s_sprites_calls = r.sprites_calls;
            return 1;
        }
    } else if (len == (int)sizeof g_mm2_frame) {
        memcpy(&version, data, sizeof version);
        if (version == 5) memcpy(&g_mm2_frame, data, sizeof g_mm2_frame);
    }
    s_b.z00_restore = g_mm2_frame.z00_restore;   /* a state taken inside a part the hook had changed */
    s_b.z00 = g_mm2_frame.z00;
    return 1;
}

void mm2_sprites_register(void) {
    if (!nes_mod_register_function_entry_plugin("mm2.widescreen.sprites-init", 0xCC6C, sprites_init_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.sprites", 0xCC77, sprites_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.object-begin", 0xCE69, object_begin_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.part", 0xCECE, part_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.part-emit", 0xCEE2, part_emit_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.part-join", 0xCEED, part_join_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.hud-bar", 0xCFA8, hud_bar_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.oam-dma", 0xD019, oam_dma_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-on", 0x80AB, scene_on_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-stage-select", 0x8000, scene_off_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-menu", 0x8003, scene_off_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-castle", 0x8006, scene_off_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-intro", 0x8009, scene_off_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-game-over", 0x800C, scene_off_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-ending", 0x800F, scene_off_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-get-weapon", 0x8012, scene_off_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-staff-roll", 0x8603, scene_off_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-credit-init", 0x8606, scene_off_hook) ||
        !nes_mod_register_function_entry_plugin("mm2.widescreen.scene-credit", 0x8609, scene_off_hook) ||
        !nes_mod_register_savestate_hook("mm2.widescreen.frame", save_frame, load_frame) ||
        !nes_mod_register_savestate_validator("mm2.widescreen.frame", validate_frame))
        fprintf(stderr, "[Widescreen] Failed to register the sprite hooks\n");
}

/* The page being built, read by the backports' tile allocator (src/mm2_bp_tiles.c): it keeps its CHR tile ids off every
 * part of the page, also the parts in the margins that have no OAM slot. */
int mm2_sprites_part_count(void) { return s_enabled ? s_b.count : 0; }
int mm2_sprites_part_tile(int part) { return s_enabled && part >= 0 && part < s_b.count ? s_b.parts[part].tile : -1; }
