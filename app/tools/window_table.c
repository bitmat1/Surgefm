/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Writes app/dsp/sfm_window.h: the Window oscillator's tables (Surge's WindowOscillator.cpp):
 *  - Surge's windows.wt (resources/surge-shared: 9 windows of 1024 int16 samples) with its mipmaps, made by SurgeFM's
 *    own sfm_wt_mips (Surge's half-band mipmaps), level after level as sfm_wt_level_at lays them out;
 *  - sinctableI16 (sst-basic-blocks SincTableProvider.h): 257 phases of 8 taps, a Blackman-windowed sinc at 1/16384.
 * A host tool (double, libm):
 *   cc -O2 -std=c99 -I app/dsp app/tools/window_table.c app/dsp/sfm_wt.c -lm -o build/window_table
 *   build/window_table SURGE/resources/surge-shared/windows.wt app/dsp/sfm_window.h
 * Surge XT is Copyright 2018-2024 its authors. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "sfm_patch.h"

static double sincf(double x) { return x == 0 ? 1 : sin(M_PI * x) / (M_PI * x); }
static double symmetric_blackman(double i, int n)
{
    i -= (n / 2);
    return 0.42 - 0.5 * cos(2 * M_PI * i / n) + 0.08 * cos(4 * M_PI * i / n);
}

int main(int argc, char **argv)
{
    FILE *f, *o;
    unsigned char h[12];
    int size, frames, flags, i, j, n, words;
    int16_t *t;
    if (argc < 3 || !(f = fopen(argv[1], "rb")) || fread(h, 1, 12, f) != 12 || h[0] != 'v' || h[3] != 't') {
        fprintf(stderr, "window_table WINDOWS.wt OUT.h\n");
        return 1;
    }
    size = h[4] | h[5] << 8 | h[6] << 16 | h[7] << 24;
    frames = h[8] | h[9] << 8;
    flags = h[10] | h[11] << 8;
    if (!(flags & WTF_INT16) || size != 1024 || frames != 9) {
        fprintf(stderr, "window_table: expected 9 int16 windows of 1024 (size %d frames %d flags %d)\n", size,
                frames, flags);
        return 1;
    }
    words = (int)sfm_wt_words(size, frames);
    t = calloc((size_t)words, 2);
    for (i = 0; i < size * frames; i++) {
        unsigned char b[2];
        if (fread(b, 1, 2, f) != 2)
            return 1;
        t[i] = (int16_t)(b[0] | b[1] << 8);
        if (flags & WTF_INT16_16)
            t[i] = (int16_t)(t[i] >> 1);   /* (to 1/16384, as SurgeFM's tables) */
    }
    fclose(f);
    sfm_wt_mips(t, size, frames, 0);
    n = sfm_wt_levels(size);
    if (!(o = fopen(argv[2], "w")))
        return 1;
    fprintf(o, "/* SPDX-License-Identifier: GPL-3.0-or-later */\n/* The Window oscillator's tables (Surge's "
               "WindowOscillator.cpp), written by app/tools/window_table.c\n * from Surge's windows.wt: do not edit. "
               "*/\n#define WIN_SIZE %d\n#define WIN_N %d\n#define WIN_LEVELS %d\n", size, frames, n);
    fprintf(o, "static const int16_t win_table[%d] = {", words);
    for (i = 0; i < words; i++)
        fprintf(o, "%s%d,", i % 16 ? " " : "\n    ", t[i]);
    fprintf(o, "\n};\n/* sinctableI16: 257 phases x 8 taps */\nstatic const int16_t win_sinc[257 * 8] = {");
    for (j = 0; j < 257; j++)
        for (i = 0; i < 8; i++) {
            double tt = -(double)i + 8 / 2.0 + (double)j / 256.0 - 1.0;
            double val = (float)(symmetric_blackman(tt, 8) * 1.0 * sincf(1.0 * tt));
            fprintf(o, "%s%d,", (j * 8 + i) % 16 ? " " : "\n    ", (short)((float)val * 16384.f));
        }
    fprintf(o, "\n};\n");
    fclose(o);
    printf("window_table: %d windows of %d, %d levels, %d words; sinc 257 x 8\n", frames, size, n, words);
    return 0;
}
