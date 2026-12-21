/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Clicks at note events, per patch (app/dsp/sfm*.c on the host).
 *   cc -O2 -std=c99 -I app/dsp host/click_test.c app/dsp/sfm*.c -lm -o build/click_test
 *   build/click_test [-v] [-j] patch.fxp ...
 * Each patch plays: a note after silence; the same key again while it is releasing; nine quick short notes (voices
 * stolen while they release); a nine-note chord (voices stolen while held); and while the first note sounds, filter 1's
 * type changed and changed back (an edit). A click is a jump the sound does not
 * make elsewhere: the largest second difference (-j: first difference, steps alone) in the 3.6 ms after an event
 * against the largest anywhere else.
 * A patch clicks when an event's is more than 2.5 times that. Prints the patches that click and which event, then
 * how many. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "sfm.h"
#include "sfm_fxp.h"

#define FS 8388607.0f
#define SR 44100
#define LEN (3 * SR)
#define WIN 160                         /* 3.6 ms */
#define LAT 32                          /* the engine's output, a block behind (sfm.c: the effects' pipeline) */
static int32_t lr[2 * LEN];
static uint8_t comb[SFM_ARENA_BYTES];
static sfm_patch_t pa;
static sfm_fxp_t fx;

enum { E_FIRST, E_RETRIG, E_FAST, E_CHORD, E_OFF, E_FTYPE, E_LOAD, NE };
static const char *const EN[NE] = {"first", "retrig", "fast", "chord", "off", "ftype", "load"};
static int ev_at[64], ev_ty[64], nev;

static int pos;                         /* frames rendered */
static void run_to(int t)
{
    t &= ~31;
    if (t > pos) {
        sfm_render(lr + 2 * pos, (uint32_t)(t - pos), FS);
        pos = t;
    }
}
static void mark(int ty) { ev_at[nev] = pos, ev_ty[nev++] = ty; }

static int load_fxp(const char *path)
{
    static unsigned char buf[1 << 23];
    FILE *f = fopen(path, "rb");
    long len, i;
    if (!f)
        return -1;
    len = (long)fread(buf, 1, sizeof buf, f);
    fclose(f);
    sfm_fxp_begin(&fx, &pa);
    for (i = 0; i < len; i += 640)
        sfm_fxp_feed(&fx, buf + i, (uint32_t)(len - i < 640 ? len - i : 640));
    return sfm_fxp_end(&fx) == FXP_DONE ? 0 : -2;
}

int main(int argc, char **argv)
{
    int a = 1, verbose = 0, jump = 0, n = 0, clicks = 0, per[NE] = {0};
    for (; a < argc && argv[a][0] == '-'; a++) {
        verbose |= !strcmp(argv[a], "-v");
        jump |= !strcmp(argv[a], "-j");
    }
    sfm_init(comb, sizeof comb);
    for (; a < argc; a++) {
        static double y[LEN];
        static unsigned char in_ev[LEN];
        double base = 0, worst = 0;
        int i, k, wty = -1, ty_hit[NE] = {0};
        if (load_fxp(argv[a]))
            continue;
        sfm_all_off();
        sfm_load(&pa);
        pos = 0;
        nev = 0;
        sfm_render(lr, 32, FS);
        run_to(SR / 10);
        mark(E_FIRST);
        sfm_note_on(0, 60, 100);
        run_to(SR * 3 / 10);
        {                               /* filter 1's type changed and back while the note sounds (an edit) */
            int id = SFM_SC((int)sfm_patch.v[G_SCENE_ACTIVE]) + S_FILT + F_TYPE;
            float was = sfm_patch.v[id];
            mark(E_FTYPE);
            sfm_patch.v[id] = (float)((int)was == FT_HP12 ? FT_LP12 : FT_HP12);
            sfm_touch();
            run_to(SR * 4 / 10);
            mark(E_FTYPE);
            sfm_patch.v[id] = was;
            sfm_touch();
        }
        run_to(SR / 2);
        mark(E_OFF);
        sfm_note_off(0, 60, 0);
        run_to(SR * 6 / 10);
        mark(E_RETRIG);
        sfm_note_on(0, 60, 100);
        run_to(SR * 9 / 10);
        mark(E_OFF);
        sfm_note_off(0, 60, 0);
        for (k = 0; k < 9; k++) {
            run_to(SR + k * SR / 10);
            mark(E_FAST);
            sfm_note_on(0, 62 + 2 * k, 100);
            run_to(SR + k * SR / 10 + SR / 20);
            sfm_note_off(0, 62 + 2 * k, 0);
        }
        run_to(SR * 2);
        mark(E_CHORD);
        for (k = 0; k < 9; k++)
            sfm_note_on(0, 48 + 3 * k, 100);
        run_to(SR * 9 / 4);
        mark(E_LOAD);                   /* a patch chosen while the chord sounds (the same one again) */
        sfm_load(&pa);
        run_to(SR * 5 / 2);
        mark(E_OFF);
        for (k = 0; k < 9; k++)
            sfm_note_off(0, 48 + 3 * k, 0);
        run_to(LEN);
        sfm_all_off();
        n++;
        memset(in_ev, 0, sizeof in_ev);
        for (k = 0; k < nev; k++)       /* (the render takes an event at its next block: the window starts there) */
            for (i = ev_at[k] + LAT; i < ev_at[k] + LAT + WIN && i < LEN; i++)
                in_ev[i] = 1;
        y[0] = y[1] = 0;
        for (i = 2; i < LEN; i++) {
            double l = lr[2 * i] + lr[2 * i + 1], l1 = lr[2 * i - 2] + lr[2 * i - 1], l2 = lr[2 * i - 4] + lr[2 * i - 3];
            y[i] = (jump ? fabs(l - l1) : fabs(l - 2 * l1 + l2)) / (2 * 8388608.0);
            if (!in_ev[i] && y[i] > base)
                base = y[i];
        }
        for (k = 0; k < nev; k++) {
            double m = 0;
            for (i = ev_at[k] + LAT; i < ev_at[k] + LAT + WIN && i < LEN; i++)
                if (y[i] > m)
                    m = y[i];
            if (verbose && m > 2.5 * base && m > 1e-3) {
                int at = ev_at[k] + LAT;
                for (i = ev_at[k] + LAT; i < ev_at[k] + LAT + WIN && i < LEN; i++)
                    if (y[i] == m)
                        at = i;
                printf("  %s at %d: +%d samples, base %.4f max %.4f; L:", EN[ev_ty[k]], ev_at[k], at - ev_at[k], base, m);
                for (i = at - 4; i < at + 4; i++)
                    printf(" %.4f", lr[2 * i] / 8388608.0);
                putchar('\n');
            }
            if (m > 2.5 * base && m > 1e-3) {
                ty_hit[ev_ty[k]] = 1;
                if (m / (base + 1e-12) > worst)
                    worst = m / (base + 1e-12), wty = ev_ty[k];
            }
        }
        if (wty >= 0) {
            clicks++;
            for (k = 0; k < NE; k++)
                per[k] += ty_hit[k];
            printf("%-34.34s %-16.16s x%-6.1f", pa.name, pa.category, worst);
            for (k = 0; k < NE; k++)
                if (ty_hit[k])
                    printf(" %s", EN[k]);
            putchar('\n');
        } else if (verbose)
            printf("%-34.34s ok\n", pa.name);
    }
    printf("%d patches, %d click:", n, clicks);
    for (int k = 0; k < NE; k++)
        printf(" %s %d", EN[k], per[k]);
    putchar('\n');
    return 0;
}
