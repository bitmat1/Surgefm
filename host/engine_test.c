/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's engine on the host, alone: pitch and aliasing of the Modern oscillator (dsp/sfm.c).
 *   cc -O2 -std=c99 -I app/dsp host/engine_test.c app/dsp/sfm.c -lm -o build/engine_test && build/engine_test
 * For each note: the strongest bin's pitch error (cents) and the energy off the harmonic series (dB below the total),
 * for the DPW saw and for a naive saw at the same pitch (what the DPW is there to remove). Exit 1 on a failure:
 * pitch past 10 cents, or the DPW saw's off-harmonic energy above -30 dB. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "sfm.h"

#define N 16384
static int32_t lr[2 * N];
static double x[N];

static void dft_stats(const double *s, double f0, double *cents, double *off_db)
{
    /* a Hann window, then the power at every bin up to Nyquist */
    static double pw[N / 2];
    double total = 0, harm = 0, best = 0;
    int k, n, bk = 1;
    for (k = 1; k < N / 2; k++) {
        double re = 0, im = 0;
        for (n = 0; n < N; n++) {
            double w = 0.5 - 0.5 * cos(2 * M_PI * n / (N - 1));
            re += s[n] * w * cos(2 * M_PI * k * n / N);
            im -= s[n] * w * sin(2 * M_PI * k * n / N);
        }
        pw[k] = re * re + im * im;
        total += pw[k];
        if (pw[k] > best) {
            best = pw[k];
            bk = k;
        }
    }
    /* the peak's frequency, from a parabola through its bin and its neighbours */
    {
        double a = log(pw[bk - 1] + 1e-30), b = log(pw[bk] + 1e-30), c = log(pw[bk + 1] + 1e-30);
        double d = 0.5 * (a - c) / (a - 2 * b + c);
        double f = (bk + d) * 44100.0 / N;
        *cents = 1200.0 * log2(f / f0);
    }
    for (k = 1; k < N / 2; k++) {
        double f = k * 44100.0 / N, h = f / f0, near = fabs(h - floor(h + 0.5)) * f0;
        if (h >= 0.5 && near <= 4.0 * 44100.0 / N)
            harm += pw[k];
    }
    *off_db = 10.0 * log10((total - harm) / total + 1e-30);
}

int main(void)
{
    static const int notes[] = {45, 69, 81, 93, 100};
    int i, n, fail = 0;
    printf("note   f0 Hz   DPW: cents  off-harm dB | naive: off-harm dB\n");
    for (i = 0; i < (int)(sizeof notes / sizeof notes[0]); i++) {
        double f0 = 440.0 * pow(2.0, (notes[i] - 69) / 12.0), c, od, oc, on;
        sfm_init();
        sfm_p.cutoff = 70.0f;           /* the filter wide open */
        sfm_p.reso = 0.0f;
        sfm_p.fenv = 0.0f;
        sfm_p.ktrack = 0.0f;
        sfm_p.aeg.a = -8.0f;
        sfm_p.aeg.s = 1.0f;
        sfm_p.vel_amp = 0.0f;
        sfm_p.volume = 0.3f;            /* below the soft clip */
        sfm_note_on(notes[i], 127);
        sfm_render(lr, 4096, 8388607.0f);   /* past the attack */
        sfm_render(lr, N, 8388607.0f);
        for (n = 0; n < N; n++)
            x[n] = lr[2 * n] / 8388608.0;
        dft_stats(x, f0, &c, &od);
        for (n = 0; n < N; n++) {       /* the naive saw at f0 */
            double p = fmod(n * f0 / 44100.0, 1.0);
            x[n] = 2 * p - 1;
        }
        dft_stats(x, f0, &oc, &on);
        printf("%4d %8.1f   %+8.2f   %8.1f    | %8.1f\n", notes[i], f0, c, od, on);
        if (fabs(c) > 10.0 || od > -30.0)
            fail = 1;
    }
    puts(fail ? "FAIL" : "ok");
    return fail;
}
