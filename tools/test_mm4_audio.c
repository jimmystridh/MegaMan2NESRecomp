/* Standalone check of src/mm2_bp_audio.c (the donor sound driver on a small 6502 core):
 *   test_mm4_audio "Mega Man 4 (USA).nes" trace SFX FRAMES   - per-tick APU writes
 *   test_mm4_audio "Mega Man 4 (USA).nes" wav SFX SECONDS out.wav
 * Not part of the game build. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mm2_bp.h"
void mm2_audio_selftest_dump(FILE *f, int sfx, int frames);
void mm2_audio_selftest_render(int sfx, int16_t *out, size_t n);
int g_bp_log;
void cyc_mod_set_apu_audio_mute(unsigned char m) { (void)m; }
int g_bp_audio_enabled = 1;
int g_bp_audio_mute = 1;
int main(int argc, char **argv) {
    char why[200];
    if (argc < 5 || !mm4_donor_load(argv[1], why, sizeof why)) { fprintf(stderr, "usage / %s\n", argc >= 2 ? why : ""); return 2; }
    int sfx = (int)strtol(argv[3], NULL, 16);
    if (!strcmp(argv[2], "trace")) { mm2_audio_selftest_dump(stdout, sfx, atoi(argv[4])); return 0; }
    size_t n = (size_t)(atof(argv[4]) * 48000);
    int16_t *pcm = (int16_t *)calloc(n, 2);
    mm2_audio_selftest_render(sfx, pcm, n);
    FILE *f = fopen(argv[5], "wb");
    uint32_t bytes = (uint32_t)(n * 2), rate = 48000, br = rate * 2, fmt = 16;
    uint16_t pcmfmt = 1, ch = 1, al = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); uint32_t sz = 36 + bytes; fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt, 4, 1, f); fwrite(&pcmfmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f);
    fwrite(&al, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f); fwrite(pcm, 2, n, f);
    fclose(f);
    return 0;
}
