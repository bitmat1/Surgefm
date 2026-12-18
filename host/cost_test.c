/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Each patch's CPU on the host, to rank patches by how many voices they would play (the FM-1's own numbers come from
 * its debug log: this only orders them). For each .fxp: 2 s with no note (the patch's base: effects, scene work),
 * then 2 s with an 8-note chord held; the cost of a voice is the difference over the voices sounding (one in a mono mode). Both as % of real time on this
 * machine, with the firmware's own guess of a voice (sfm_voice_guess, % of an FM-1 block).
 *   cc -O2 -std=c99 -I app/dsp host/cost_test.c app/dsp/sfm*.c -lm -o build/cost_test
 *   build/cost_test patch.fxp ... > costs.tsv      (path, limited, base %, voice %, guess %, voices) */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "sfm.h"
#include "sfm_fxp.h"

#define FS 8388607.0f
#define SECS 2
static int32_t lr[2 * 44100 * SECS];
static uint8_t comb[SFM_ARENA_BYTES];
static sfm_patch_t pa;
static sfm_fxp_t fx;
static int16_t wtstage[SFM_WT_RAM / 2];
static unsigned char buf[1 << 18];

static double timed(void)               /* % of real time for SECS seconds */
{
    clock_t t0 = clock();
    sfm_render(lr, 44100u * SECS, FS);
    return 100.0 * (double)(clock() - t0) / CLOCKS_PER_SEC / SECS;
}

int main(int argc, char **argv)
{
    static const int chord[8] = {48, 52, 55, 59, 60, 64, 67, 71};
    int a, i;
    sfm_init(comb, sizeof comb);
    sfm_voice_cap(SFM_VOICES);
    for (a = 1; a < argc; a++) {
        FILE *f = fopen(argv[a], "rb");
        long len, k;
        double base, eight;
        int v;
        if (!f)
            continue;
        len = (long)fread(buf, 1, sizeof buf, f);
        fclose(f);
        sfm_fxp_begin(&fx, &pa);
        sfm_fxp_tables(&fx, wtstage, sizeof wtstage / 2, SFM_WT_MAX0);
        for (k = 0; k < len; k += 640)
            sfm_fxp_feed(&fx, buf + k, (uint32_t)(len - k < 640 ? len - k : 640));
        if (sfm_fxp_end(&fx) != FXP_DONE)
            continue;
        sfm_load(&pa);
        sfm_render(lr, 32, FS);
        for (i = 0; i < 20 && !sfm_loaded(); i++) {
            sfm_poll();
            sfm_render(lr, 32, FS);
        }
        sfm_render(lr, 4410, FS);
        base = timed();
        for (i = 0; i < 8; i++)
            sfm_note_on(0, chord[i], 100);
        sfm_render(lr, 4410, FS);
        eight = timed();
        v = sfm_active();
        sfm_all_off();
        sfm_render(lr, 44100, FS);
        printf("%s\t%u\t%.3f\t%.3f\t%.2f\t%d\n", argv[a], (unsigned)pa.limited, base,
               (eight - base) / (v > 0 ? v : 1), sfm_voice_guess() / 256.0, v);
        fflush(stdout);
    }
    return 0;
}
