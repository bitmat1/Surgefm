/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Builds SurgeFM's factory bank (compiled into the image) from Surge .fxp patches, with the firmware's own loader.
 *   cc -O2 -std=c99 -I app/dsp host/mkbank.c app/dsp/sfm_fxp.c app/dsp/sfm_patch.c app/dsp/sfm_wt.c -o build/mkbank
 *   build/mkbank [--list LIST.js] [--wt KB] [--wt-max SAMPLES] [--wt-first] [--skip CATS] OUT.bin COUNT patch.fxp ...
 * Patches the FM-1 cannot play near to Surge are left out: a Window oscillator that is heard, a wavetable whose
 * table does not fit, or one that needs an audio input (sfm_needs_input).
 * Of the rest, COUNT go in by category (a patch's folder), taking turns, a patch from each a round, so that every
 * category has an equal share (a small one all it has): first the patches the FM-1 plays as Surge does (no LIMITED
 * flag but the effects'), each category's best first (with --wt-first, those with wavetables), then the others,
 * until there are COUNT. --skip leaves out the categories named ("Templates,MPE"). The wavetables
 * share KB (--wt, default 160) at most, each shrunk to SAMPLES (--wt-max, default SFM_WT_MAX0: 512): a patch whose tables would
 * go past it is left out.
 * The file (little-endian): "SFB1", u16 count, u16 0, u32 offset[count + 1] from the file's start, then each patch as
 * sfm_patch_pack wrote it (its tables' offsets in it). At offset[count], when there are tables: "SFW1", u16 their
 * count, u16 0, then each table's entry (u32 crc, u32 offset, u16 size, u16 frames, u16 flags, u16 0), then their
 * samples (int16, sfm_patch.h's wavetables, each at a multiple of 4 bytes). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sfm_fxp.h"

#define MAXP 2048
#define MAXT 1024
static sfm_fxp_t fx;
static sfm_patch_t *pa[MAXP];
static char cat[MAXP][24];
static int used[MAXP], clean[MAXP], rank[MAXP];   /* rank: the pass a patch goes in (wavetables first, the clean ones, the rest) */
static uint8_t out[1 << 22];
static int16_t stage[1 << 20];

static struct {
    uint32_t crc, off, words;
    uint16_t size, frames, flags;
    int16_t *s;
    int in;
} tb[MAXT];
static int ntb;
static uint32_t wt_budget = 160u * 1024u, wt_in;

static int table_of(uint32_t crc)
{
    int i;
    for (i = 0; i < ntb; i++)
        if (tb[i].crc == crc)
            return i;
    return -1;
}

/* the bytes p's tables add to the bank; 0 when there are none new */
static uint32_t new_bytes(const sfm_patch_t *p)
{
    uint32_t n = 0;
    int sc, o, a;
    for (sc = 0; sc < 2; sc++)
        for (o = 0; o < 3; o++) {
            uint32_t c = p->wt[sc][o].crc;
            int seen = 0;
            if (!c || tb[table_of(c)].in)
                continue;
            for (a = 0; a < sc * 3 + o; a++)
                seen |= p->wt[a / 3][a % 3].crc == c;
            if (!seen)
                n += ((uint32_t)p->wt[sc][o].size * p->wt[sc][o].frames * 2u + 3u) & ~3u;
        }
    return n;
}

static void take_tables(const sfm_patch_t *p)
{
    int sc, o;
    for (sc = 0; sc < 2; sc++)
        for (o = 0; o < 3; o++)
            if (p->wt[sc][o].crc && !tb[table_of(p->wt[sc][o].crc)].in) {
                tb[table_of(p->wt[sc][o].crc)].in = 1;
                wt_in += (tb[table_of(p->wt[sc][o].crc)].words * 2u + 3u) & ~3u;
            }
}

static int playable(const sfm_patch_t *p)
{
    int sc, o;
    for (sc = 0; sc < 2; sc++)
        for (o = 0; o < 3; o++) {
            int t = (int)p->v[SFM_SC(sc) + S_OSC + o * O_N + O_TYPE];
            if (sfm_osc_heard(p, sc, o) && (t == OT_WINDOW || (t == OT_WAVETABLE && !p->wt[sc][o].crc)))
                return 0;
        }
    return !sfm_needs_input(p);
}

static void w32(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v, b[1] = (uint8_t)(v >> 8), b[2] = (uint8_t)(v >> 16), b[3] = (uint8_t)(v >> 24); }
static void w16(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v, b[1] = (uint8_t)(v >> 8); }

int main(int argc, char **argv)
{
    static uint8_t buf[1 << 20], tmp[4096];
    static const char *src[MAXP];
    int i, n = 0, cnt = 0, dropped = 0, more = 1, pass, wt_max = (int)SFM_WT_MAX0, nwt = 0, wt_first = 0;
    const char *skip = 0;               /* categories left out, by folder name ("Templates,MPE") */
    long want;
    FILE *f;
    const char *list = 0;
    for (;;) {
        if (argc > 2 && !strcmp(argv[1], "--list"))
            list = argv[2], argc -= 2, argv += 2;
        else if (argc > 2 && !strcmp(argv[1], "--wt"))
            wt_budget = (uint32_t)atol(argv[2]) * 1024u, argc -= 2, argv += 2;
        else if (argc > 2 && !strcmp(argv[1], "--skip"))
            skip = argv[2], argc -= 2, argv += 2;
        else if (argc > 1 && !strcmp(argv[1], "--wt-first"))
            wt_first = 1, argc -= 1, argv += 1;
        else if (argc > 2 && !strcmp(argv[1], "--wt-max"))
            wt_max = atoi(argv[2]), argc -= 2, argv += 2;
        else
            break;
    }
    if (argc < 4) {
        fprintf(stderr, "usage: mkbank [--list LIST.js] [--wt KB] [--wt-max SAMPLES] [--wt-first] [--skip CATS] OUT.bin COUNT patch.fxp ...\n");
        return 2;
    }
    want = atol(argv[2]);
    for (i = 3; i < argc && n < MAXP; i++) {
        long len, k;
        int sc, o;
        sfm_patch_t *p = calloc(1, sizeof *p);
        f = fopen(argv[i], "rb");
        if (!f)
            continue;
        len = (long)fread(buf, 1, sizeof buf, f);
        fclose(f);
        sfm_fxp_begin(&fx, p);
        sfm_fxp_tables(&fx, stage, sizeof stage / 2, (uint32_t)wt_max);
        for (k = 0; k < len; k += 640)
            sfm_fxp_feed(&fx, buf + k, (uint32_t)(len - k < 640 ? len - k : 640));
        if (sfm_fxp_end(&fx) != FXP_DONE || !playable(p)) {
            dropped++;
            free(p);
            continue;
        }
        for (sc = 0; sc < 2; sc++)      /* its tables, once each */
            for (o = 0; o < 3; o++) {
                sfm_wt_t *w = &p->wt[sc][o];
                if (!w->crc)
                    continue;
                if (table_of(w->crc) < 0 && ntb < MAXT) {
                    uint32_t words = (uint32_t)w->size * w->frames;
                    tb[ntb].crc = w->crc, tb[ntb].words = words;
                    tb[ntb].size = w->size, tb[ntb].frames = w->frames, tb[ntb].flags = w->flags;
                    tb[ntb].s = malloc(words * 2u);
                    memcpy(tb[ntb].s, w->src, words * 2u);
                    ntb++;
                }
                w->src = 0;
            }
        if (getenv("MKBANK_DEBUG")) {
            int has = 0;
            for (sc = 0; sc < 6; sc++)
                has |= p->wt[sc / 3][sc % 3].crc != 0;
            if (has)
                fprintf(stderr, "wt %s lim %x\n", argv[i], p->limited);
        }
        pa[n] = p;
        {                               /* its category: its folder's name (as the factory's are kept), else its own */
            const char *e = strrchr(argv[i], '/'), *b = e;
            while (b && b > argv[i] && b[-1] != '/')
                b--;
            if (e && b && e > b)
                snprintf(cat[n], sizeof cat[n], "%.*s", (int)(e - b), b);
            else
                snprintf(cat[n], sizeof cat[n], "%s", p->category);
        }
        if (skip && strstr(skip, cat[n])) { /* a category left out (--skip) */
            dropped++;
            free(p);
            continue;
        }
        src[n] = argv[i];
        clean[n] = !(p->limited & ~(uint16_t)LIM_FX);
        {
            int has = 0;
            for (sc = 0; sc < 6; sc++)
                has |= p->wt[sc / 3][sc % 3].crc != 0;
            rank[n] = !clean[n] ? 2 : has && wt_first ? 0 : 1;
        }
        n++;
    }
    /* by category, taking turns: the categories in the order they came, a patch from each per round (every category
     * an equal share, a small one all it has); first the ones that play as in Surge, each category's wavetable ones
     * first (--wt-first), then the others */
    for (pass = 0; pass < 2; pass++) {
        more = 1;
        while (more && cnt < want) {
            int c, k;
            more = 0;
            for (c = 0; c < n && cnt < want; c++) {
                int best = -1;
                for (k = 0; k < c; k++)     /* c: the first patch of its category (a category's turn) */
                    if (!strcmp(cat[k], cat[c]))
                        break;
                if (k < c)
                    continue;
                for (i = c; i < n; i++)     /* its best unused one: the lowest rank, the first */
                    if (!used[i] && !strcmp(cat[i], cat[c]) && (pass ? rank[i] == 2 : rank[i] < 2) &&
                        (best < 0 || rank[i] < rank[best]))
                        best = i;
                if (best < 0)
                    continue;
                more = 1;
                if (wt_in + new_bytes(pa[best]) > wt_budget) {
                    used[best] = 3;     /* its tables do not fit: left out */
                    continue;
                }
                take_tables(pa[best]);
                used[best] = 2;
                cnt++;
            }
        }
    }
    {
        uint32_t off = 8u + 4u * (uint32_t)(cnt + 1), p = 0, at, total = 0;
        int t, k;
        /* where the tables go: after the patches (their packed size does not depend on the offsets) */
        for (i = 0; i < n; i++)
            if (used[i] == 2)
                total += sfm_patch_pack(pa[i], tmp, sizeof tmp);
        for (t = 0; t < ntb; t++)
            nwt += tb[t].in;
        at = off + total;
        at = (at + 3u) & ~3u;
        {
            uint32_t d = at + (nwt ? 8u + 16u * (uint32_t)nwt : 0u);
            for (t = 0; t < ntb; t++)
                if (tb[t].in) {
                    tb[t].off = d;
                    d += (tb[t].words * 2u + 3u) & ~3u;
                }
        }
        memcpy(out, "SFB1", 4);
        w16(out + 4, (uint32_t)cnt), w16(out + 6, 0);
        for (i = 0; i < n; i++)         /* in the input's order: grouped by category as the folders are */
            if (used[i] == 2) {
                uint32_t sz;
                int sc, o;
                for (sc = 0; sc < 2; sc++)
                    for (o = 0; o < 3; o++)
                        if (pa[i]->wt[sc][o].crc)
                            pa[i]->wt[sc][o].off = tb[table_of(pa[i]->wt[sc][o].crc)].off;
                sz = sfm_patch_pack(pa[i], tmp, sizeof tmp);
                w32(out + 8u + 4u * p++, off);
                memcpy(out + off, tmp, sz);
                off += sz;
            }
        w32(out + 8u + 4u * p, at);
        for (k = (int)off; k < (int)at; k++)
            out[k] = 0;
        off = at;
        if (nwt) {                      /* the tables' index, then their samples */
            memcpy(out + off, "SFW1", 4);
            w16(out + off + 4, (uint32_t)nwt), w16(out + off + 6, 0);
            off += 8u;
            for (t = 0; t < ntb; t++)
                if (tb[t].in) {
                    w32(out + off, tb[t].crc), w32(out + off + 4, tb[t].off);
                    w16(out + off + 8, tb[t].size), w16(out + off + 10, tb[t].frames);
                    w16(out + off + 12, tb[t].flags), w16(out + off + 14, 0);
                    off += 16u;
                }
            for (t = 0; t < ntb; t++)
                if (tb[t].in) {
                    uint32_t b = tb[t].words * 2u;
                    memcpy(out + tb[t].off, tb[t].s, b);
                    memset(out + tb[t].off + b, 0, ((b + 3u) & ~3u) - b);
                    off = tb[t].off + ((b + 3u) & ~3u);
                }
        }
        f = fopen(argv[1], "wb");
        if (!f)
            return 1;
        fwrite(out, 1, off, f);
        fclose(f);
        if (list) {                     /* the bank's patches as a script: web/librarian.html starts from it */
            f = fopen(list, "w");
            if (!f)
                return 1;
            fprintf(f, "/* SPDX-License-Identifier: GPL-3.0-or-later */\n/* the built-in factory bank's patches, in order "
                       "(host/mkbank.c --list): Surge's resources/data paths */\nconst FACTORY_BANK = [\n");
            for (i = 0; i < n; i++)
                if (used[i] == 2) {
                    const char *q = strstr(src[i], "patches_factory/"), *c;
                    fputs("  \"", f);
                    for (c = q ? q : src[i]; *c; c++)
                        fprintf(f, *c == '"' || *c == '\\' ? "\\%c" : "%c", *c);
                    fputs("\",\n", f);
                }
            fputs("];\n", f);
            fclose(f);
        }
        {
            int k2 = 0, kw = 0;
            for (i = 0; i < n; i++) {
                k2 += used[i] == 2 && clean[i];
                if (used[i] == 2) {
                    int sc, o, has = 0;
                    for (sc = 0; sc < 2; sc++)
                        for (o = 0; o < 3; o++)
                            has |= pa[i]->wt[sc][o].crc != 0;
                    kw += has;
                }
            }
            printf("%d patches read, %d left out (not loaded or not playable); bank: %d patches (%d with wavetables, "
                   "%d tables, %u B of them), %u B\n%d of them play as in Surge (effects aside)\n",
                   n + dropped, dropped, cnt, kw, nwt, wt_in, off, k2);
        }
    }
    return 0;
}
