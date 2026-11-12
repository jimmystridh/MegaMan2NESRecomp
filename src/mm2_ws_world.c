#include "mm2_coop.h"
/* mm2_ws_world.c - the stage map as the game streams it, and the visible window.
 *
 * Each stage lives in the switchable bank (stage & 7): 256 32x32 blocks of four
 * 16x16 entries (top-left, bottom-left, top-right, bottom-right; the low six
 * bits times four are the entry's first tile, tiles within an entry running
 * down then right) at $8000, one attribute byte per block at $8400, then the
 * map at $8500: 64 bytes per 256x256 screen, eight blocks per column, eight
 * columns.  The game draws these into the nametables one block per four
 * scrolled pixels (draw_mapset.asm, scrolling.asm); here the same data is read
 * for any world column so the margins show what the camera will reach. */
#include "mm2_ws.h"
#include "cyc_render.h"
#include "mod_savestate.h"

#include <stdlib.h>
#include <string.h>

enum { BANK_SIZE = 0x4000, STAGE_BANKS = 8, MAP_OFFSET = 0x500 };

static uint8_t *s_prg;
static size_t   s_prg_size;

bool mm2_world_init(void) {
    size_t need = cyc_mod_copy_cart_payload(NULL, 0);
    if (need < (size_t)STAGE_BANKS * BANK_SIZE) return false;
    free(s_prg);
    s_prg = (uint8_t *)malloc(need);
    if (!s_prg || cyc_mod_copy_cart_payload(s_prg, need) != need) {
        free(s_prg);
        s_prg = NULL;
        return false;
    }
    s_prg_size = need;
    return true;
}

bool mm2_world_ready(void) { return s_prg != NULL; }

/* What the native picture showed for a world tile, remembered so a margin
 * shows terrain as the player left it (a wall the Crash Bomber broke, a door)
 * and not as the stage data has it.  Only tiles the native window has covered
 * since the last checkpoint load are overridden; the rest decode from the map. */
enum { SH_SCREENS = 0x28, SH_COLS = SH_SCREENS * 32 };
static uint8_t s_sh_tile[SH_COLS][30];
static uint8_t s_sh_pal[SH_COLS][30];
static uint8_t s_sh_seen[SH_COLS];       /* column fully synced at least once */
static int     s_sh_stage = -1;

static uint64_t s_gen;
uint64_t mm2_world_generation(void) { return s_gen; }
void mm2_world_invalidate_presentation(void){s_gen++;}

void mm2_world_reset(void) {
    s_gen++;
    memset(s_sh_seen, 0, sizeof s_sh_seen);
    memset(s_sh_tile, 0, sizeof s_sh_tile);
    memset(s_sh_pal, 0, sizeof s_sh_pal);
    s_sh_stage = -1;
}

void mm2_world_sync(int stage, int cam) {
    if (stage != s_sh_stage) { memset(s_sh_seen, 0, sizeof s_sh_seen); s_sh_stage = stage; }
    for (int c = 0; c < 32; c++) {
        int wx = cam + c * 8;
        int col = wx >> 3;
        if (col < 0 || col >= SH_COLS) continue;
        uint16_t base = (uint16_t)(0x2000 + ((wx >> 8) & 1) * 0x400);
        int ntcol = (wx >> 3) & 31;
        for (int r = 0; r < 30; r++) {
            s_sh_tile[col][r] = cyc_render_nametable((uint16_t)(base + r * 32 + ntcol));
            uint8_t at = cyc_render_nametable((uint16_t)(base + 0x3C0 + (r >> 2) * 8 + (ntcol >> 2)));
            s_sh_pal[col][r] = (uint8_t)((at >> (((r >> 1) & 1) * 4 + ((ntcol >> 1) & 1) * 2)) & 3);
        }
        s_sh_seen[col] = 1;
    }
}

bool mm2_world_shadow_tile(int stage, int wx, int wy, uint8_t *tile, uint8_t *palette) {
    int col = wx >> 3, row = wy >> 3;
    if (stage == s_sh_stage && col >= 0 && col < SH_COLS && row >= 0 && row < 30 && s_sh_seen[col]) {
        *tile = s_sh_tile[col][row];
        *palette = s_sh_pal[col][row];
        return true;
    }
    return mm2_world_tile(stage, wx, wy, tile, palette);
}

bool mm2_world_tile(int stage, int wx, int wy, uint8_t *tile, uint8_t *palette) {
    if (!s_prg || wx < 0 || wy < 0 || wy > 255 || stage < 0) return false;
    const uint8_t *bank = s_prg + (size_t)(stage & 7) * BANK_SIZE;
    int screen = wx >> 8;
    /* Wily 1 continues through screen $2A, beyond the remembered prefix. */
    if (screen > 0x3F) return false;
    int col = (wx >> 5) & 7, row = wy >> 5;
    int block = bank[MAP_OFFSET + screen * 64 + col * 8 + row];
    int qx = (wx >> 4) & 1, qy = (wy >> 4) & 1;
    int entry = bank[block * 4 + qx * 2 + qy];
    *tile = (uint8_t)(((entry << 2) & 0xFF) + ((wx >> 3) & 1) * 2 + ((wy >> 3) & 1));
    *palette = (uint8_t)((bank[0x400 + block] >> (2 * (qy * 2 + qx))) & 3);
    return true;
}

bool mm2_world_tile_screen(int stage, int screen, int x, int wy, uint8_t *tile, uint8_t *palette) {
    return mm2_world_tile(stage, screen * 256 + (x & 255), wy, tile, palette);
}

void mm2_world_component(int stage, int scroll_index, int cur_start, int cur_end, int *left, int *right) {
    int l = cur_start, r = cur_end;
    *left = l;
    *right = r;
    if (!s_prg || scroll_index < 0 || scroll_index > 0x3F0) return;
    const uint8_t *tbl = s_prg + (size_t)(stage & 7) * BANK_SIZE + 0x3400;
    for (int i = scroll_index; i > 0 && (tbl[i - 1] & 0xE0) == 0x20; i--) {   /* doors on the left */
        l = l - 1 - (tbl[i - 1] & 0x1F);
    }
    for (int i = scroll_index; (tbl[i] & 0xE0) == 0x20 && tbl[i + 1] != 0xFF && i < 0x3F0; i++)   /* doors on the right */
        r += 1 + (tbl[i + 1] & 0x1F);
    if (l < 0) l = cur_start;
    if (r > 0x3F) r = cur_end;
    *left = l;
    *right = r;
}

uint8_t mm2_world_bank_byte(int stage, uint16_t addr) {
    if (!s_prg || addr < 0x8000 || addr >= 0xC000) return 0xFF;
    return s_prg[(size_t)(stage & 7) * BANK_SIZE + (addr - 0x8000)];
}

/* A byte of PRG bank `bank` (0-15) at its switched-in CPU address ($8000-$BFFF). */
uint8_t mm2_world_prg_byte(int bank, uint16_t addr) {
    if (!s_prg || bank < 0 || bank > 15 || addr < 0x8000 || addr >= 0xC000) return 0xFF;
    size_t o = (size_t)bank * BANK_SIZE + (addr - 0x8000);
    return o < s_prg_size ? s_prg[o] : 0xFF;
}

bool mm2_world_vertical_target(int stage, int scroll_index, int dir, int cam_screen, int cur_start, int cur_end,
                               int *start, int *end, int *screen) {
    if (!s_prg || scroll_index < 0 || scroll_index > 0x3FE) return false;
    const uint8_t *tbl = s_prg + (size_t)(stage & 7) * BANK_SIZE + 0x3400;
    /* _check_scroll tests the run's start first: the previous entry's flag for the opposite
     * direction (scroll_down $40 for up, scroll_up $80 for down) sends the camera back */
    if (cam_screen == cur_start && scroll_index > 0 && (tbl[scroll_index - 1] & (dir == 1 ? 0x40 : 0x80))) {
        *end = cur_start - 1;
        *start = *end - (tbl[scroll_index - 1] & 0x1F);
        *screen = cam_screen - 1;
        return *start >= 0;
    }
    uint8_t e = tbl[scroll_index + 1];
    if (e == 0xFF || e == 0 || cam_screen != cur_end) return false;
    *start = cur_end + 1;
    *end = *start + (e & 0x1F);
    *screen = cam_screen + 1;
    return *end <= 0x3F;
}

/* The second half of a vertical transition: the camera's screen id has already moved on to the screen scrolled
 * into (INC/DEC zscreen_id after the scroll), while the run ($14/$15) and the scroll index ($38) change only when
 * _end_/_start_scrolling_mapset finishes (they still name the run being left).  The run the camera is in then. */
bool mm2_world_vertical_arrived(int stage, int scroll_index, int dir, int cam_screen, int cur_start, int cur_end,
                                int *start, int *end) {
    if (!s_prg || scroll_index < 0 || scroll_index > 0x3FE) return false;
    const uint8_t *tbl = s_prg + (size_t)(stage & 7) * BANK_SIZE + 0x3400;
    if (dir == 3) {
        uint8_t e = tbl[scroll_index + 1];
        if (cam_screen != cur_end + 1 || e == 0xFF || e == 0) return false;
        *start = cam_screen;
        *end = *start + (e & 0x1F);
        return *end <= 0x3F;
    }
    if (cam_screen != cur_start - 1 || scroll_index <= 0) return false;
    *end = cam_screen;
    *start = *end - (tbl[scroll_index - 1] & 0x1F);
    return *start >= 0;
}

int mm2_view_left(int cam, int width, int run_left, int run_right, int *native_x0) {
    int left;
    if (run_right - run_left <= width) {
        /* a run no wider than the canvas (a shaft, a boss room): centered, black around */
        left = run_left - (width - (run_right - run_left)) / 2;
    } else {
        left = cam - (width - 256) / 2;
        if (left < run_left) left = run_left;
        if (left > run_right - width) left = run_right - width;
    }
    int x0 = cam - left;
    if (x0 < 0) { left = cam; x0 = 0; }
    if (x0 > width - 256) { left = cam - (width - 256); x0 = width - 256; }
    if (native_x0) *native_x0 = x0;
    return left;
}

typedef struct {
    char magic[4];int32_t stage;
    uint8_t tile[SH_COLS][30],pal[SH_COLS][30],seen[SH_COLS];
} WorldRecord;
static int world_get(uint8_t *out,int cap) {
    if(cap<sizeof(WorldRecord))return -1;
    static WorldRecord r;memset(&r,0,sizeof r);memcpy(r.magic,"WT01",4);r.stage=-1;
    if(mm2_coop_enabled()){r.stage=s_sh_stage;memcpy(r.tile,s_sh_tile,sizeof s_sh_tile);memcpy(r.pal,s_sh_pal,sizeof s_sh_pal);memcpy(r.seen,s_sh_seen,sizeof s_sh_seen);}
    memcpy(out,&r,sizeof r);return sizeof r;
}
static int world_valid(const uint8_t *in,int len) {
    if(!in||len!=sizeof(WorldRecord))return 0;
    static WorldRecord copy;memcpy(&copy,in,sizeof copy);const WorldRecord *r=&copy;
    if(memcmp(r->magic,"WT01",4)||r->stage < -1||r->stage>15)return 0;
    for(int c=0;c<SH_COLS;c++) {
        if(r->seen[c]>1||(r->stage<0&&r->seen[c]))return 0;
        for(int y=0;y<30;y++)if(r->pal[c][y]>3)return 0;
    }
    return 1;
}
static int world_set(const uint8_t *in,int len) {
    if(!world_valid(in,len))return 0;static WorldRecord copy;memcpy(&copy,in,sizeof copy);const WorldRecord *r=&copy;
    s_sh_stage=r->stage;memcpy(s_sh_tile,r->tile,sizeof s_sh_tile);memcpy(s_sh_pal,r->pal,sizeof s_sh_pal);memcpy(s_sh_seen,r->seen,sizeof s_sh_seen);return 1;
}
void mm2_world_register_state(void) {
    nes_mod_register_savestate_hook("mm2.world",world_get,world_set);
    nes_mod_register_savestate_validator("mm2.world",world_valid);
}
