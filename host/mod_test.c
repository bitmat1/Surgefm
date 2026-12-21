/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Regressions of the 2026-12 review (docs/REVIEW-2026-12.md), and the effects under modulation:
 *   macros        a bipolar macro's routing goes both ways, 0 in the middle
 *   channel split the last channel of scene A, the first of scene B
 *   layout        a tempo-synced delay on one send leaves the reverb on the next its memory; so do two of them
 *   layouts       random effects in random slots, with String's memory or not: nothing reads outside the arena (ASan)
 *   modulation    every parameter of every effect moved by up to its whole range past its end: finite, not runaway
 *   S&H, FM       S&H Noise near -100 % correlation is quiet; FM on a synced Classic brings the modulator's own part
 *   cc -O1 -g -fsanitize=address,undefined -std=c99 -I app/dsp host/mod_test.c app/dsp/sfm*.c -lm -o build/mod_test
 *   build/mod_test      ("all ok"; about 10 s) */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sfm.h"
#include "sfm_patch.h"

#define FS 8388607.0f
#define FXP(s, i) (G_FX + (s) * FX_N + 1 + (i))
#define A(i) (SC_A + (i))
#define OSC(o, i) (SC_A + S_OSC + (o) * O_N + (i))
static uint8_t *arena;
static sfm_patch_t p;
static int32_t lr[2 * 44100];
static int fails;

static float rnd(void) { return (float)rand() / (float)RAND_MAX; }
static void ok(int good, const char *what, double a, double b)
{
    printf("%s  %s (%.2f, %.2f)\n", good ? "ok  " : "FAIL", what, a, b);
    fails += !good;
}
static void route(int src, int dst, float depth)
{
    sfm_mod_t *m = &p.mod[p.nmod++];
    memset(m, 0, sizeof *m);
    m->src = (uint8_t)src, m->dst = (uint16_t)dst, m->depth = depth;
}
static void load(void)
{
    int i;
    sfm_all_off();
    sfm_load(&p);
    for (i = 0; i < 8; i++)
        sfm_render(lr, 128, FS), sfm_poll();
}
static double rms(float secs, double *peak, int *bad)   /* the next secs, in dB */
{
    int n = (int)(secs * 44100.0f) / 32 * 32, i;
    double e = 0.0, pk = 0.0;
    sfm_render(lr, (uint32_t)n, FS);
    for (i = 0; i < 2 * n; i++) {
        double v = lr[i] / 8388608.0;
        e += v * v;
        if (fabs(v) > pk)
            pk = fabs(v);
        if (bad && lr[i] == INT32_MIN)  /* (a NaN on x86) */
            ++*bad;
    }
    if (peak)
        *peak = pk;
    return 10.0 * log10(e / (2 * n) + 1e-18);
}
static double note(int ch, int key)     /* a note's level over 0.3 s */
{
    double d;
    sfm_note_on(ch, key, 100);
    rms(0.05f, 0, 0);
    d = rms(0.3f, 0, 0);
    sfm_all_off();
    rms(0.1f, 0, 0);
    return d;
}
static int runs(int s)                  /* the effect a slot plays, 0 none */
{
    int t;
    sfm_fx_ticks(s, &t);
    return t;
}

static void macros(void)
{
    double lo, mid, hi;
    sfm_patch_init(&p);
    p.v[A(S_VOLUME)] = 0.5f;
    p.macro_bip = 1;
    route(MS_CTRL1, A(S_VOLUME), 0.3f);
    load();
    sfm_macro(0, -1.0f), lo = note(0, 60);
    sfm_macro(0, 0.0f), mid = note(0, 60);
    sfm_macro(0, 1.0f), hi = note(0, 60);
    ok(mid - lo > 6.0 && hi - mid > 3.0, "bipolar macro: down and up from the middle, dB", mid - lo, hi - mid);
}

static void channel_split(void)
{
    double a, b;
    sfm_patch_init(&p);
    p.v[G_SCENEMODE] = SM_CHSPLIT;
    p.v[G_SPLITKEY] = 64.0f;            /* (Surge: scene A below channel key / 8 + 1, from 0) */
    p.v[SC_B + S_VOLUME] = 0.0f;
    load();
    a = note(8, 60), b = note(9, 60);
    ok(a > -60.0 && b < -100.0, "channel split: at 64, channel 8 (from 0) is scene A's, 9 scene B's, dB", a, b);
}

static void synced_delay(int s, float t)
{
    p.v[G_FX + s * FX_N] = 1.0f;
    p.v[FXP(s, 0)] = p.v[FXP(s, 1)] = t;
    p.v[FXP(s, 2)] = 0.5f, p.v[FXP(s, 5)] = 60.0f, p.v[FXP(s, 4)] = -40.0f, p.v[FXP(s, 10)] = 1.0f;
    p.fl[FXP(s, 0)] = p.fl[FXP(s, 1)] = PF_TSYNC;
}
static void reverb(int s, int type)
{
    static const float r1[12] = {-5.5f, 1, 0.5f, 1.9f, 0.5f, -20, -20, 0, 40, 1, 0, 0};
    static const float r2[12] = {-4, 0, 0.75f, 1, 1, 0.5f, 0.2f, 0.2f, 0, 1, 0, 0};
    int i;
    p.v[G_FX + s * FX_N] = (float)type;
    for (i = 0; i < 12; i++)
        p.v[FXP(s, i)] = type == 2 ? r1[i] : r2[i];
}
static void layout(void)
{
    int t;
    for (t = 2; t <= FXT_REVERB2; t += FXT_REVERB2 - 2) {
        sfm_patch_init(&p);
        synced_delay(4, -1.0f), reverb(5, t);
        load();
        ok(runs(4) == 1 && runs(5) == t, "a synced delay, then a reverb: both play", runs(4), runs(5));
        synced_delay(6, 0.0f);
        load();
        ok(runs(4) == 1 && runs(5) == t && runs(6) == 1, "two synced delays and a reverb: the reverb, the second", runs(5), runs(6));
    }
}

/* the effects' ranges (Surge's sliders); 0, 0: not a parameter */
#define NT 21
static const int T[NT] = {1, 2, 3, 5, 6, 8, 9, FXT_ROTARY, FXT_FREQSHIFT, FXT_REVERB2, FXT_FLANGER, FXT_RINGMOD, FXT_GEQ, FXT_WAVESHAPER,
    FXT_MSTOOL, FXT_RESONATOR, FXT_TREEMONSTER, FXT_COMBULATOR, FXT_EXCITER, FXT_NEURON, FXT_CHOW};
static const float LO[NT][12] = {{-8,-8,0,0,-60,-60,-7,0,-1,0,0,-24}, {-8,0,0,-4,0,-60,-60,-24,-60,0,-24,0},
    {-1,-1,-1,-7,0,-1,0,-24,1,0,0,-1}, {-24,-60,0,-60,-24,-1,-24,-60,0,-60,-24,0},
    {-24,-60,0,-24,-60,0,-24,-60,0,-24,0,0}, {-12,-12,-1,-1,-48,-1,-1,-48,-60,0,0,0}, {-8,-7,0,0,-60,-60,0,-24,0,0,0,0},
    {-7,0,0,0,0,0,-24,0}, {-10,-1,-8,0,0}, {-8,-1,-4,0,0,0,0,0,-24,0}, {0,0,-7,0,1,0,0,0,0,-24,-1}, {0,0,0,1,0,0,-72,-72,0},
    {-12,-12,-12,-12,-12,-12,-12,-12,-12,-12,-12,-48}, {-72,-72,0,-1,-24,-72,-72,-24,0},
    {0,-72,-24,-72,-72,-72,-24,-72,-72,-48,-48,-1}, {-35,0,0,-7,0,0,21,0,0,0,-24,0}, {-96,0,-60,-60,-60,0,-1,0},
    {0,-117,-60,-60,-1,-1,0,0,0,-1,-1,0}, {0,0,0,0,0}, {-24,0,0,0,0,-60,-60,0,-8,0,-24,-24}, {-96,1,0,0}};
static const float HI[NT][12] = {{1,1,1,1,70,70,9,12,1,0,1,24}, {1,3,1,6,1,70,70,24,70,1,24,0},
    {1,1,1,9,1,1,1,24,16,1,4,1}, {24,70,5,70,24,1,24,70,5,70,24,7},
    {24,70,5,24,70,5,24,70,5,24,1,0}, {12,12,1,1,0,1,1,0,70,0,0,0}, {-3,9,1,1,70,70,1,24,0,0,0,0},
    {9,1,1,2,1,7,24,1}, {10,1,1,1,1}, {1,1,6,1,1,1,1,1,24,1}, {3,5,9,1,4,127,12,1,1,24,1}, {31,127,1,4,1,1,70,70,1},
    {12,12,12,12,12,12,12,12,12,12,12,48}, {70,70,5,1,24,70,70,24,1}, {2,70,24,70,70,70,24,70,70,12,12,1},
    {-6,1,1,22,1,1,50,1,1,3.99f,24,1}, {0,1,70,70,60,1,1,1}, {1,70,60,60,1,1,2,2,2,1,1,1},
    {1,1,1,1,1}, {24,1,1,1,1,70,60,6.99f,10,1,24,24}, {0,20,1,1}};

static void set_fx(int s, int e)
{
    int i;
    p.v[G_FX + s * FX_N] = (float)T[e];
    for (i = 0; i < 12; i++) {
        p.v[FXP(s, i)] = LO[e][i] + (HI[e][i] - LO[e][i]) * rnd();
        p.fl[FXP(s, i)] = i < 2 && rnd() < 0.5f ? PF_TSYNC : 0;
    }
}

static void layouts(void)
{
    int r, i, bad = 0;
    double pk, worst = 0.0;
    for (r = 0; r < 400; r++) {
        int n = 1 + (int)(rnd() * 6.0f);
        sfm_patch_init(&p);
        if (r & 1)
            p.v[OSC(0, O_TYPE)] = OT_STRING, p.v[OSC(1, O_TYPE)] = r & 2 ? OT_TWIST : OT_CLASSIC;
        if (r % 3 == 0)
            p.v[A(S_FILT + F_TYPE)] = FT_COMB_POS;
        for (i = 0; i < n; i++)
            set_fx((int)(rnd() * 7.99f), rnd() < 0.5f ? 0 : rnd() < 0.5f ? 1 : (int)(rnd() * ((float)NT - 0.01f)));
        load();
        sfm_note_on(0, 60, 100);
        rms(0.05f, &pk, &bad);
        worst = pk > worst ? pk : worst;
    }
    ok(!bad, "400 random layouts: samples not finite, the worst peak", bad, worst);
}

static void modulation(void)
{
    int e, r, i, bad;
    double pk, worst, last;
    for (e = 0; e < NT; e++) {
        char s[64];
        worst = 0.0, bad = 0;
        for (r = 0; r < 60; r++) {
            sfm_patch_init(&p);
            set_fx(6, e);
            for (i = 0; i < 12; i++)
                if (HI[e][i] > LO[e][i])
                    route(MS_CTRL1 + (i & 7), FXP(6, i), (HI[e][i] - LO[e][i]) * (2.0f * rnd() - 1.0f));
            for (i = 0; i < 8; i++)
                p.macro[i] = 1.0f;
            load();
            sfm_note_on(0, 48, 100), sfm_note_on(0, 55, 100);
            rms(0.4f, &pk, &bad);
            worst = pk > worst ? pk : worst;
            sfm_all_off();
            /* a NaN left in its state is silence (as an integer, 0): with settings that pass sound, a note must sound */
            for (i = 0; i < 8; i++)
                sfm_macro(i, 0.0f);
            for (i = 0; i < 12; i++)
                sfm_patch.v[FXP(6, i)] = LO[e][i] + (HI[e][i] - LO[e][i]) * 0.6f;
            sfm_edited();
            rms(0.3f, 0, 0);
            sfm_note_on(0, 48, 100), sfm_note_on(0, 55, 100);
            last = rms(0.3f, 0, 0);
            if (!(last > -110.0))
                bad++;
        }
        sprintf(s, "effect %d past its ranges: runs left broken, the worst peak", T[e]);
        ok(!bad, s, bad, worst);
    }
}

static void oscillators(void)
{
    double q, m, a, b;
    sfm_patch_init(&p);
    p.v[OSC(0, O_TYPE)] = OT_SHNOISE, p.v[OSC(0, O_P1)] = 0.5f;
    p.fl[OSC(0, O_P2)] = p.fl[OSC(0, O_P3)] = PF_DEACT;
    load(), m = note(0, 60);
    p.v[OSC(0, O_P0)] = -0.93f;
    load(), q = note(0, 60);
    ok(m - q > 3.0 || q > m, "S&H Noise: level at no correlation and at -93 %, dB", m, q);
    sfm_patch_init(&p);
    p.v[OSC(0, O_P1)] = p.v[OSC(0, O_P2)] = p.v[OSC(1, O_P1)] = p.v[OSC(1, O_P2)] = 0.5f;
    p.v[OSC(0, O_P4)] = 24.0f, p.v[OSC(1, O_OCTAVE)] = -2.0f, p.v[A(S_MIX + MX_N + MX_MUTE)] = 1.0f;
    load(), a = note(0, 60);
    p.v[A(S_FM_SWITCH)] = FM_21, p.v[A(S_FM_DEPTH)] = 0.0f;
    load(), b = note(0, 60);
    ok(b - a > 6.0, "FM on a synced Classic: louder by the modulator's part, dB", a, b);
}

int main(void)
{
    arena = malloc(SFM_ARENA_BYTES);    /* (from the heap: ASan guards its ends) */
    sfm_init(arena, SFM_ARENA_BYTES);
    macros();
    channel_split();
    layout();
    oscillators();
    layouts();
    modulation();
    printf(fails ? "%d FAILED\n" : "all ok\n", fails);
    return fails != 0;
}
