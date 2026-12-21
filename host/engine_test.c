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
    static unsigned char buf[1 << 23];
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

/* The comparison's test phrase (docs/TESTING.md section 1; host/compare/phrase.py has the same table): seconds, note
 * (negative: its note off), velocity. 14 s: C3 held 2 s and its release; C-E-G 2 s; C5 soft 1 s; a run of eight */
static const struct { float t; int note, vel; } phrase[] = {
    {0.0f, 48, 100}, {2.0f, -48, 0},
    {4.0f, 48, 100}, {4.0f, 52, 100}, {4.0f, 55, 100}, {6.0f, -48, 0}, {6.0f, -52, 0}, {6.0f, -55, 0},
    {8.0f, 72, 40}, {9.0f, -72, 0},
    {10.0f, 60, 100}, {10.2f, -60, 0}, {10.25f, 62, 100}, {10.45f, -62, 0}, {10.5f, 64, 100}, {10.7f, -64, 0},
    {10.75f, 65, 100}, {10.95f, -65, 0}, {11.0f, 67, 100}, {11.2f, -67, 0}, {11.25f, 69, 100}, {11.45f, -69, 0},
    {11.5f, 71, 100}, {11.7f, -71, 0}, {11.75f, 72, 100}, {11.95f, -72, 0},
};
#define PHRASE_S 14
static int phrase_s = PHRASE_S;           /* --secs: longer, to hear a tail out (the phrase ends at 12 s) */

/* engine_test --wav OUT --phrase PATCH.fxp [--wt-max N | --secs S]: the phrase through the FM-1's own engine, into OUT (16-bit stereo) */
static uint32_t phrase_wt_max = SFM_WT_MAX0;   /* --wt-max: each table shrunk to this (the bank's mkbank --wt-max) */

static int phrase_wav(const char *out, const char *path)
{
    static unsigned char buf[1 << 23];   /* (a patch with big tables is megabytes) */
    int32_t *s = calloc(2u * (unsigned)phrase_s * 44100u, sizeof(int32_t));
    FILE *f = fopen(path, "rb");
    long len, i;
    int at = 0, k = 0, end = phrase_s * 44100;
    if (!f || !s)
        return 1;
    len = (long)fread(buf, 1, sizeof buf, f);
    fclose(f);
    sfm_fxp_begin(&fx, &pa);
    sfm_fxp_tables(&fx, wtstage, sizeof wtstage / 2, phrase_wt_max);
    for (i = 0; i < len; i += 640)
        sfm_fxp_feed(&fx, buf + i, (uint32_t)(len - i < 640 ? len - i : 640));
    if (sfm_fxp_end(&fx) != FXP_DONE)
        return 2;
    load(&pa);
    while (at < end) {
        int to = end;
        while (k < (int)(sizeof phrase / sizeof phrase[0]) && (int)(phrase[k].t * 44100.0f + 0.5f) <= at) {
            if (phrase[k].note >= 0)
                sfm_note_on(0, phrase[k].note, phrase[k].vel);
            else
                sfm_note_off(0, -phrase[k].note, 0);
            k++;
        }
        if (k < (int)(sizeof phrase / sizeof phrase[0]))
            to = (int)(phrase[k].t * 44100.0f + 0.5f);
        if (to - at > 256)
            to = at + 256;              /* (the FM-1's block) */
        to = at + ((to - at + 31) / 32) * 32;   /* whole engine blocks: the rest of a part block was lost (a
                                                   click at each event); events land on a block, as on the FM-1 */
        if (to > end)
            to = end;
        sfm_render(s + 2 * at, (uint32_t)(to - at), FS);
        at = to;
    }
    {                                   /* 32-bit float: 16 bits' noise floor would read as hiss and clicks */
        FILE *o = fopen(out, "wb");
        unsigned char h[44] = "RIFF....WAVEfmt \x10\0\0\0\x03\0\x02\0\x44\xac\0\0\x20\x62\x05\0\x08\0\x20\0data....";
        unsigned d = (unsigned)end * 8u, r = d + 36u;
        if (!o)
            return 1;
        memcpy(h + 4, &r, 4);
        memcpy(h + 40, &d, 4);
        fwrite(h, 1, 44, o);
        for (i = 0; i < 2L * end; i++) {
            float v = (float)s[i] / 8388608.0f;
            fwrite(&v, 4, 1, o);
        }
        fclose(o);
    }
    printf("%s: %s, limited %x, %d s into %s\n", path, pa.name, pa.limited, phrase_s, out);
    free(s);
    return 0;
}

int main(int argc, char **argv)
{
    int i, fail, n = 0, nanp = 0, quiet = 0, a = 1;
    const char *wdir = 0;
    double t, tmax = 0, tsum = 0;
    sfm_init(comb, sizeof comb);
    if (argc == 7 && !strcmp(argv[5], "--secs"))
        phrase_s = atoi(argv[6]), argc = 5;
    if (argc == 7 && !strcmp(argv[5], "--wt-max"))
        phrase_wt_max = (uint32_t)atoi(argv[6]), argc = 5;
    if (argc == 5 && !strcmp(argv[1], "--wav") && !strcmp(argv[3], "--phrase"))
        return phrase_wav(argv[2], argv[4]);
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
