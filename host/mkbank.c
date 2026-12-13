/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Builds SurgeFM's factory bank (the resource region's file) from Surge .fxp patches, with the firmware's own loader.
 *   cc -O2 -std=c99 -I app/dsp host/mkbank.c app/dsp/sfm_fxp.c app/dsp/sfm_patch.c -o build/mkbank
 *   build/mkbank OUT.bin BUDGET_BYTES patch.fxp ...
 * Patches the FM-1 cannot play near to Surge are left out: a Wavetable, Window or Audio In oscillator that is heard.
 * The rest go in by category, taking turns, until the bank is BUDGET_BYTES: every category gets its share.
 * The file (little-endian): "SFB1", u16 count, u16 0, u32 offset[count + 1] from the file's start, then each patch as
 * sfm_patch_pack wrote it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sfm_fxp.h"

#define MAXP 2048
static sfm_fxp_t fx;
static sfm_patch_t pa;
static uint8_t *pk[MAXP];
static uint32_t sz[MAXP];
static char cat[MAXP][24];
static int used[MAXP];
static uint8_t out[1 << 21];

static int playable(const sfm_patch_t *p)
{
    int sc, o;
    int scenes = (int)p->v[G_SCENEMODE] == SM_SINGLE ? 1 + 0 : 2;
    for (sc = 0; sc < 2; sc++) {
        const float *v = p->v + SFM_SC(sc);
        if (scenes == 1 && sc != (int)p->v[G_SCENE_ACTIVE])
            continue;
        for (o = 0; o < 3; o++) {
            int t = (int)v[S_OSC + o * O_N + O_TYPE];
            int heard = v[S_MIX + o * MX_N + MX_MUTE] < 0.5f && v[S_MIX + o * MX_N + MX_LEVEL] > 0.0f;
            if (heard && (t == OT_WAVETABLE || t == OT_WINDOW || t == OT_AUDIOIN))
                return 0;
        }
    }
    return 1;
}

int main(int argc, char **argv)
{
    static uint8_t buf[1 << 17], tmp[4096];
    int i, n = 0, cnt = 0, dropped = 0, more = 1;
    long budget;
    uint32_t at, total = 0;
    FILE *f;
    if (argc < 4) {
        fprintf(stderr, "usage: mkbank OUT.bin BUDGET_BYTES patch.fxp ...\n");
        return 2;
    }
    budget = atol(argv[2]);
    for (i = 3; i < argc && n < MAXP; i++) {
        long len, k;
        f = fopen(argv[i], "rb");
        if (!f)
            continue;
        len = (long)fread(buf, 1, sizeof buf, f);
        fclose(f);
        sfm_fxp_begin(&fx, &pa);
        for (k = 0; k < len; k += 640)
            sfm_fxp_feed(&fx, buf + k, (uint32_t)(len - k < 640 ? len - k : 640));
        if (sfm_fxp_end(&fx) != FXP_DONE || !playable(&pa)) {
            dropped++;
            continue;
        }
        sz[n] = sfm_patch_pack(&pa, tmp, sizeof tmp);
        if (!sz[n])
            continue;
        pk[n] = malloc(sz[n]);
        memcpy(pk[n], tmp, sz[n]);
        snprintf(cat[n], sizeof cat[n], "%s", pa.category);
        total += sz[n];
        n++;
    }
    /* by category, taking turns: the categories in the order they came, a patch from each per round */
    at = 0;
    while (more) {
        int c;
        more = 0;
        for (i = 0; i < n; i++) {
            if (used[i])
                continue;
            for (c = 0; c < i; c++)     /* the first unused of its category this round */
                if (!used[c] && !strcmp(cat[c], cat[i]))
                    break;
            if (c < i)
                continue;
            if (at + sz[i] + 4u > (uint32_t)budget - 8u - 4u * (uint32_t)(cnt + 2))
                continue;
            used[i] = 1;
            at += sz[i] + 4u;
            cnt++;
            more = 1;
        }
        for (i = 0; i < n; i++)
            if (used[i] == 1)
                used[i] = 2;
        /* a round ends when no category gave one */
    }
    {
        uint32_t off = 8u + 4u * (uint32_t)(cnt + 1), o = 0, p = 0;
        memcpy(out, "SFB1", 4);
        out[4] = (uint8_t)cnt, out[5] = (uint8_t)(cnt >> 8), out[6] = out[7] = 0;
        for (i = 0; i < n; i++)         /* in the input's order: grouped by category as the folders are */
            if (used[i]) {
                uint32_t q = 8u + 4u * p++;
                out[q] = (uint8_t)off, out[q + 1] = (uint8_t)(off >> 8), out[q + 2] = (uint8_t)(off >> 16), out[q + 3] = 0;
                memcpy(out + off, pk[i], sz[i]);
                off += sz[i];
            }
        o = 8u + 4u * p;
        out[o] = (uint8_t)off, out[o + 1] = (uint8_t)(off >> 8), out[o + 2] = (uint8_t)(off >> 16), out[o + 3] = 0;
        f = fopen(argv[1], "wb");
        if (!f)
            return 1;
        fwrite(out, 1, off, f);
        fclose(f);
        printf("%d patches read, %d left out (not loaded or not playable), %u B of them packed; bank: %d patches, %u B\n",
               n + dropped, dropped, total, cnt, off);
    }
    return 0;
}
