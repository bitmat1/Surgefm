/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Tempo sync: a synced delay's echo and a synced LFO's period at the arpeggiator's TEMPO (120, 90) and at a MIDI clock's
 * (150, CLOCK EXTERNAL and AUTO), then AUTO when the clock stops. Each line says what it measured, what it should be, and
 * "ok" or "FAIL"; the program fails if any line does.
 * cc -O2 -std=c99 -I app/dsp host/tempo_test.c app/dsp/sfm*.c -lm -o build/tempo_test && build/tempo_test */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "sfm.h"
#include "sfm_dsp.h"

static uint8_t ar[SFM_ARENA_BYTES];
static sfm_patch_t pa;
static int32_t lr[2 * 32];
static int fails;
static float clk_bpm, clk_acc;          /* a MIDI clock sent while clk_bpm > 0 */

static void block(void)
{
    if (clk_bpm > 0.0f) {
        clk_acc += 32.0f;
        while (clk_acc >= 44100.0f * 60.0f / (24.0f * clk_bpm))
            clk_acc -= 44100.0f * 60.0f / (24.0f * clk_bpm), sfm_clock(0);
    }
    sfm_render(lr, 32, 8388607.0f);
}
static void blocks(int n) { while (n-- > 0) block(); }
static float level(void) { return fabsf((float)lr[0]) + fabsf((float)lr[2 * 31]); }

static void check(const char *what, float got, float want, float tol)
{
    int ok = fabsf(got - want) <= tol;
    printf("%-34s %8.3f  (want %.3f)  %s\n", what, got, want, ok ? "ok" : "FAIL");
    fails += !ok;
}

static void load(void)
{
    sfm_load(&pa);
    while (!sfm_loaded())
        sfm_poll(), block();
    blocks(200);
}

/* a short note through a delay of 0.5 s at 120 BPM (synced, wet only): seconds to its echo */
static float echo(void)
{
    int b;
    sfm_note_on(0, 60, 120);
    block(), block();
    sfm_note_off(0, 60, 0);
    for (b = 2; b < 44100 * 4 / 32; b++) {
        block();
        if (level() > 1e5f)
            return (float)(b * 32) / 44100.0f;
    }
    return -1.0f;
}

/* a held note under a synced square LFO on its level (1 Hz at 120 BPM): the LFO's period in seconds, from its edges */
#define NB 8300                         /* 6 s */
static float lfo_period(void)
{
    int b, n = 0, hi = -1, first = -1, last = -1;
    static float lv[NB];
    sfm_note_on(0, 60, 120);
    for (b = 0; b < NB; b++) {
        int k;
        float s = 0.0f;
        block();
        for (k = 0; k < 32; k++)
            s += fabsf((float)lr[2 * k]);
        lv[b] = s;
    }
    sfm_note_off(0, 60, 0);
    blocks(400);
    {
        float lo = 1e30f, top = 0.0f, up, dn, sm[NB] = {0};
        for (b = 0; b < NB; b++) {    /* the level over 16 blocks (12 ms): the saw's own cycle gone */
            int j;
            sm[b] = 0.0f;
            for (j = b < 15 ? 0 : b - 15; j <= b; j++)
                sm[b] += lv[j];
        }
        memcpy(lv, sm, sizeof sm);
        for (b = 300; b < NB; b++)
            lo = lv[b] < lo ? lv[b] : lo, top = lv[b] > top ? lv[b] : top;
        up = lo + 0.7f * (top - lo), dn = lo + 0.3f * (top - lo);   /* (hysteresis: a block's ripple is no edge) */
        for (b = 300; b < NB; b++) {
            int h = lv[b] > up ? 1 : lv[b] < dn ? 0 : hi;
            if (hi >= 0 && h && !hi) {  /* a rising edge */
                if (first < 0)
                    first = b;
                last = b, n++;
            }
            hi = h;
        }
    }
    return n > 1 ? (float)((last - first) * 32) / 44100.0f / (float)(n - 1) : -1.0f;
}

static void tempo_int(int bpm) { clk_bpm = 0.0f, sfm_arp.clock = ARP_INT, sfm_arp.bpm = (int16_t)bpm; blocks(40); }
static void tempo_clk(int clock, float bpm)
{
    sfm_arp.clock = (int8_t)clock, sfm_arp.bpm = 120, clk_bpm = bpm;
    blocks(1500);                       /* the clock's tempo settles */
}

int main(void)
{
    const int sc = SFM_SC(0), fx = G_FX;   /* scene A; FX slot 1 (scene A's first insert) */
    sfm_init(ar, sizeof ar);
    sfm_piano(1);

    /* the delay */
    sfm_patch_init(&pa);
    pa.v[fx + FX_TYPE] = FXT_DELAY;
    {
        static const float D[12] = {-1, -1, 0, 0, -60, 70, -2, 0, 0, 0, 1, 0};   /* 0.5 s, no feedback, wet only */
        memcpy(&pa.v[fx + FX_P0], D, sizeof D);
        pa.fl[fx + FX_P0 + 0] |= PF_TSYNC, pa.fl[fx + FX_P0 + 1] |= PF_TSYNC;
    }
    load();
    tempo_int(120), check("delay echo s, TEMPO 120", echo(), 0.5f, 0.01f);
    blocks(400);
    tempo_int(90), check("delay echo s, TEMPO 90", echo(), 0.6667f, 0.01f);
    blocks(400);
    tempo_clk(ARP_MIDI, 150.0f), check("delay echo s, EXTERNAL 150", echo(), 0.4f, 0.01f);
    check("sfm_tempo, EXTERNAL 150", sfm_tempo(), 150.0f, 1.0f);
    blocks(400);

    /* the LFO */
    sfm_patch_init(&pa);
    pa.v[sc + S_LFO + L_SHAPE] = LT_SQUARE;
    pa.v[sc + S_LFO + L_RATE] = 0.0f;   /* 1 Hz */
    pa.v[sc + S_LFO + L_MAG] = 1.0f, pa.v[sc + S_LFO + L_SUSTAIN] = 1.0f;   /* (Surge's LFO defaults: the init has 0s) */
    pa.v[sc + S_LFO + L_DELAY] = pa.v[sc + S_LFO + L_ATTACK] = pa.v[sc + S_LFO + L_HOLD] = -8.0f;
    pa.v[sc + S_LFO + L_DECAY] = pa.v[sc + S_LFO + L_RELEASE] = -8.0f;
    pa.fl[sc + S_LFO + L_RATE] |= PF_TSYNC;
    pa.nmod = 1;
    pa.mod[0].dst = (uint16_t)(sc + S_VCA_LEVEL), pa.mod[0].src = MS_LFO1, pa.mod[0].depth = -24.0f;
    load();
    tempo_int(120), check("LFO period s, TEMPO 120", lfo_period(), 1.0f, 0.02f);
    tempo_int(90), check("LFO period s, TEMPO 90", lfo_period(), 1.3333f, 0.03f);
    tempo_clk(ARP_AUTO, 150.0f), check("LFO period s, AUTO + clock 150", lfo_period(), 0.8f, 0.02f);
    check("sfm_tempo_ext, AUTO + clock", (float)sfm_tempo_ext(), 1.0f, 0.0f);
    clk_bpm = 0.0f, sfm_arp.bpm = 100;  /* the clock stops: AUTO goes back to TEMPO within half a second */
    blocks(44100 / 32);
    check("sfm_tempo, AUTO, clock stopped", sfm_tempo(), 100.0f, 0.0f);
    check("LFO period s, AUTO, clock stopped", lfo_period(), 1.2f, 0.03f);
    sfm_arp.clock = ARP_MIDI;           /* EXTERNAL: the clock's last tempo kept */
    blocks(40);
    check("sfm_tempo, EXTERNAL, clock stopped", sfm_tempo(), 150.0f, 1.0f);

    /* an LFO not synced keeps its rate */
    pa.fl[sc + S_LFO + L_RATE] &= (uint8_t)~PF_TSYNC;
    load();
    tempo_int(90), check("unsynced LFO period s, TEMPO 90", lfo_period(), 1.0f, 0.02f);
    printf(fails ? "%d FAIL\n" : "all ok\n", fails);
    return fails != 0;
}
