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

bool mm2_world_tile(int stage, int wx, int wy, uint8_t *tile, uint8_t *palette) {
    if (!s_prg || wx < 0 || wy < 0 || wy > 255 || stage < 0) return false;
    const uint8_t *bank = s_prg + (size_t)(stage & 7) * BANK_SIZE;
    int screen = wx >> 8;
    if (screen > 0x27) return false;
    int col = (wx >> 5) & 7, row = wy >> 5;
    int block = bank[MAP_OFFSET + screen * 64 + col * 8 + row];
    int qx = (wx >> 4) & 1, qy = (wy >> 4) & 1;
    int entry = bank[block * 4 + qx * 2 + qy];
    *tile = (uint8_t)(((entry << 2) & 0xFF) + ((wx >> 3) & 1) * 2 + ((wy >> 3) & 1));
    *palette = (uint8_t)((bank[0x400 + block] >> (2 * (qy * 2 + qx))) & 3);
    return true;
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
