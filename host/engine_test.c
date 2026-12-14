/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's engine on the host, alone (app/dsp/sfm*.c).
 *   cc -O2 -std=c99 -I app/dsp host/engine_test.c app/dsp/sfm*.c -lm -o build/engine_test
 *   build/engine_test [-w dir] [patch.fxp ...]
 * 1. Surge's Init Saw (the Classic oscillator, no filter): for each note, the strongest bin's pitch error (cents) and
 *    the energy off the harmonic series (dB below the total), against a naive saw at the same pitch.
 * 2. Every .fxp named: loaded with SurgeFM's loader, played (a three-note chord for 1.5 s, then 1.5 s of release),
 *    checked for NaN, for silence and for clipping, and timed. With -w, each one is written as a WAV into dir.
 * Exit 1 on a failure: pitch past 10 cents, the saw's off-harmonic energy above -25 dB or less than 12 dB under the
 * naive saw's, or a patch giving NaN. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "sfm.h"
#include "sfm_fxp.h"

#define N 16384
#define FS 8388607.0f
static int32_t lr[2 * 3 * 44100];
static double x[N];
static uint8_t comb[SFM_ARENA_BYTES];
static sfm_patch_t pa;
static sfm_fxp_t fx;

static void dft_stats(const double *s, double f0, double *cents, double *off_db)
{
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
        if (pw[k] > best)
            best = pw[k], bk = k;
    }
    {
        double a = log(pw[bk - 1] + 1e-30), b = log(pw[bk] + 1e-30), c = log(pw[bk + 1] + 1e-30);
        double d = 0.5 * (a - c) / (a - 2 * b + c);
        *cents = 1200.0 * log2((bk + d) * 44100.0 / N / f0);
    }
    for (k = 1; k < N / 2; k++) {
        double f = k * 44100.0 / N, h = f / f0, near = fabs(h - floor(h + 0.5)) * f0;
        if (h >= 0.5 && near <= 4.0 * 44100.0 / N)
            harm += pw[k];
    }
    *off_db = 10.0 * log10((total - harm) / total + 1e-30);
}

static int16_t wtstage[SFM_WT_RAM / 2];  /* where a patch's wavetables come in (the FM-1: the arena, parked) */

static void load(const sfm_patch_t *p)
{
    int i;
    sfm_load(p);
    sfm_render(lr, 32, FS);
    for (i = 0; i < 20 && !sfm_loaded(); i++) {  /* its tables: built on the main loop while the render waits */
        sfm_poll();
        sfm_render(lr, 32, FS);
    }
}

static int saw_test(void)
{
    static const int notes[] = { 45, 69, 81, 93, 100 };
    int i, n, fail = 0;
    printf("Init Saw (Classic)\nnote   f0 Hz   cents  off-harm dB | naive saw: off-harm dB\n");
    for (i = 0; i < (int)(sizeof notes / sizeof notes[0]); i++) {
        double f0 = 440.0 * pow(2.0, (notes[i] - 69) / 12.0), c, od, oc, on;
        sfm_patch_init(&pa);
        pa.v[SC_A + S_FILT + F_TYPE] = FT_NONE;
        pa.v[SC_A + S_FILT + F_N + F_TYPE] = FT_NONE;
        pa.v[SC_A + S_DRIFT] = 0.0f;
        pa.v[SC_A + S_ENV + E_A] = -8.0f;
        pa.v[SC_A + S_VCA_VELSENSE] = 0.0f;
        load(&pa);
        sfm_note_on(0, notes[i], 127);
        sfm_render(lr, 4096, FS);
        sfm_render(lr, N, FS);
        for (n = 0; n < N; n++)
            x[n] = lr[2 * n] / 8388608.0;
        dft_stats(x, f0, &c, &od);
        for (n = 0; n < N; n++)
            x[n] = 2 * fmod(n * f0 / 44100.0, 1.0) - 1;
        dft_stats(x, f0, &oc, &on);
        printf("%4d %8.1f %+7.2f   %8.1f    | %8.1f\n", notes[i], f0, c, od, on);
        if (fabs(c) > 10.0 || od > on - 12.0 || od > -25.0)  /* polyBLEP: 12 dB under the naive saw at least */
            fail = 1;
        sfm_all_off();
    }
    return fail;
}

static void wav(const char *path, const int32_t *s, int frames)
{
    FILE *f = fopen(path, "wb");
    int i;
    unsigned char h[44] = "RIFF....WAVEfmt \x10\0\0\0\x01\0\x02\0\x44\xac\0\0\x10\xb1\x02\0\x04\0\x10\0data....";
    unsigned d = (unsigned)frames * 4u, r = d + 36u;
    if (!f)
        return;
    memcpy(h + 4, &r, 4);
    memcpy(h + 40, &d, 4);
    fwrite(h, 1, 44, f);
    for (i = 0; i < 2 * frames; i++) {
        short v = (short)(s[i] >> 8);
        fwrite(&v, 2, 1, f);
    }
    fclose(f);
}

static int patch_test(const char *path, const char *wdir, double *secs)
{
    static unsigned char buf[1 << 17];
    FILE *f = fopen(path, "rb");
    long len, i;
    int r, nan = 0, frames = 3 * 44100;
    double pk = 0, rms = 0;
    clock_t t0;
    if (!f)
        return -1;
    len = (long)fread(buf, 1, sizeof buf, f);
    fclose(f);
    sfm_fxp_begin(&fx, &pa);
    sfm_fxp_tables(&fx, wtstage, sizeof wtstage / 2, SFM_WT_MAX0);
    for (i = 0; i < len; i += 640)
        sfm_fxp_feed(&fx, buf + i, (uint32_t)(len - i < 640 ? len - i : 640));
    r = sfm_fxp_end(&fx);
    if (r != FXP_DONE)
        return -2;
    load(&pa);
    t0 = clock();
    sfm_note_on(0, 48, 100);
    sfm_note_on(0, 55, 100);
    sfm_note_on(0, 64, 100);
    sfm_render(lr, 66150, FS);
    sfm_note_off(0, 48, 0);
    sfm_note_off(0, 55, 0);
    sfm_note_off(0, 64, 0);
    sfm_render(lr + 2 * 66150, 66150, FS);
    *secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    sfm_all_off();
    for (i = 0; i < 2 * frames; i++) {
        double v = lr[i] / 8388608.0;
        if (v != v)
            nan = 1;
        if (fabs(v) > pk)
            pk = fabs(v);
        rms += v * v;
    }
    rms = sqrt(rms / (2 * frames));
    if (wdir) {
        char out[512];
        const char *b = strrchr(path, '/');
        snprintf(out, sizeof out, "%s/%s.wav", wdir, b ? b + 1 : path);
        wav(out, lr, frames);
    }
    printf("%-40.40s %-14.14s peak %5.2f rms %6.1f dB  %5.0f%% of real time  %s%s\n", pa.name, pa.category, pk,
           20 * log10(rms + 1e-12), 100.0 * *secs / 3.0, nan ? "NaN " : "", pa.limited ? "limited" : "");
    return nan ? 1 : (pk < 1e-4 ? 2 : 0);
}

int main(int argc, char **argv)
{
    int i, fail, n = 0, nanp = 0, quiet = 0, a = 1;
    const char *wdir = 0;
    double t, tmax = 0, tsum = 0;
    sfm_init(comb, sizeof comb);
    fail = saw_test();
    if (argc > 2 && !strcmp(argv[1], "-w"))
        wdir = argv[2], a = 3;
    for (i = a; i < argc; i++) {
        int r = patch_test(argv[i], wdir, &t);
        if (r < 0) {
            printf("%s: not loaded (%d)\n", argv[i], r);
            continue;
        }
        n++;
        nanp += r == 1;
        quiet += r == 2;
        tsum += t;
        if (t > tmax)
            tmax = t;
    }
    if (n)
        printf("%d patches: %d NaN, %d silent; host time mean %.1f%%, max %.1f%% of real time\n", n, nanp, quiet,
               100.0 * tsum / n / 3.0, 100.0 * tmax / 3.0);
    fail |= nanp > 0;
    puts(fail ? "FAIL" : "ok");
    return fail;
}
