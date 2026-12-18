/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The .fxp writer's round trip: each .fxp named is loaded (sfm_fxp, its wavetables kept), packed, written back as an
 * .fxp from the packed form (sfm_fxw, read 256 bytes at a time as SysEx 10 does), loaded again and packed again: the two
 * packed forms and the tables' samples must be the same. -o DIR writes the .fxp files there (for Surge to load).
 * --index FILE writes web/wt_index.js: each table's name (its CRC, as the FM-1 knows it) to the first patch named here
 * that has it, and which oscillator (scene * 3 + osc): the librarian puts that patch's original table back into a
 * patch received from the FM-1 (paths as given: run it from Surge's resources/data).
 * Build: cc -O2 -std=c99 -I app/dsp host/fxw_test.c app/dsp/sfm_fxp.c app/dsp/sfm_fxw.c app/dsp/sfm_patch.c
 *        app/dsp/sfm_wt.c -o build/fxw_test */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sfm_fxp.h"
#include "sfm_fxw.h"

static sfm_patch_t a, b;
static sfm_fxp_t fx;
static sfm_fxw_t w;
static uint8_t buf[1 << 21], out[1 << 21], pk[16384], pk2[16384];
static int16_t ta[1 << 17], tb[1 << 17];

static struct { uint32_t crc; int k; char *path; } idx[8192];
static int nidx;

static int close(float x, float y)
{
    float d = x > y ? x - y : y - x, m = x < 0 ? -x : x;
    return x == y || d <= m * 2.4e-7f;
}

static int f_q(float s) { return (int)(s * 32767.0f + (s < 0 ? -0.5f : 0.5f)); }

static int load(sfm_patch_t *p, int16_t *t, const uint8_t *d, size_t len)
{
    size_t at;
    sfm_fxp_begin(&fx, p);
    sfm_fxp_tables(&fx, t, (1 << 17), SFM_WT_MAX0);
    for (at = 0; at < len; at += 640)
        sfm_fxp_feed(&fx, d + at, (uint32_t)(len - at < 640 ? len - at : 640));
    return sfm_fxp_end(&fx) == FXP_DONE ? 0 : -1;
}

int main(int argc, char **argv)
{
    int i, bad = 0, n = 0;
    const char *dir = 0, *index = 0;
    uint32_t maxsz = 0;
    for (i = 1; i < argc; i++) {
        FILE *f;
        size_t len;
        uint32_t s1, s2, sz, got, k;
        int o;
        if (!strcmp(argv[i], "-o") && i + 1 < argc) { dir = argv[++i]; continue; }
        if (!strcmp(argv[i], "--index") && i + 1 < argc) { index = argv[++i]; continue; }
        f = fopen(argv[i], "rb");
        if (!f) { printf("cannot open %s\n", argv[i]); bad++; continue; }
        len = fread(buf, 1, sizeof buf, f);
        fclose(f);
        if (load(&a, ta, buf, len)) continue;   /* (fxp_test reports those) */
        for (o = 0; o < 6; o++) {
            uint32_t c = a.wt[o / 3][o % 3].crc;
            int j;
            for (j = 0; c && j < nidx && idx[j].crc != c; j++)
                ;
            if (c && j == nidx && nidx < 8192)
                idx[nidx].crc = c, idx[nidx].k = o, idx[nidx++].path = argv[i];
        }
        s1 = sfm_patch_pack(&a, pk, sizeof pk);
        if (!s1 || sfm_fxw_begin(&w, pk, s1)) { printf("FAIL pack/begin %s\n", argv[i]); bad++; continue; }
        for (o = 0; o < 6; o++)
            if (w.wt[o / 3][o % 3].crc)
                w.wt[o / 3][o % 3].src = a.wt[o / 3][o % 3].src;
        {                               /* the reference: the packed form, as the FM-1 holds it */
            const int16_t *src[6];
            for (o = 0; o < 6; o++)
                src[o] = a.wt[o / 3][o % 3].src;
            sfm_patch_unpack(&a, pk, s1);
            for (o = 0; o < 6; o++)
                a.wt[o / 3][o % 3].src = src[o];
        }
        sz = sfm_fxw_size(&w);
        if (sz > maxsz) maxsz = sz;
        for (got = 0; got < sz;) {
            uint32_t r = sfm_fxw_read(&w, out + got, 256);
            if (!r) break;
            got += r;
        }
        if (got != sz || sfm_fxw_read(&w, out + got, 256)) { printf("FAIL size %s: %u of %u\n", argv[i], got, sz); bad++; continue; }
        n++;
        if (dir) {
            char path[1024];
            const char *base = strrchr(argv[i], '/');
            snprintf(path, sizeof path, "%s/%s", dir, base ? base + 1 : argv[i]);
            f = fopen(path, "wb");
            if (f) fwrite(out, 1, sz, f), fclose(f);
        }
        if (load(&b, tb, out, sz)) { printf("FAIL reload %s\n", argv[i]); bad++; continue; }
        b.revision = a.revision;
        s2 = sfm_patch_pack(&b, pk2, sizeof pk2);
        (void)s2;
        {                               /* the same patch (values within sfm_fxp's parse_float: two units in the last place) */
            const char *why = 0;
            char nm[48] = "";
            for (k = 0; k < SFM_NP && !why; k++)
                if ((!close(a.v[k], b.v[k]) && !(b.v[k] == (float)(int)a.v[k] && ((k >= G_FX && k < G_N) || (k >= G_N && (k - G_N) % S_N >= S_OSC && (k - G_N) % S_N < S_OSC + 3 * O_N)))) ||
                    a.fl[k] != b.fl[k] || a.dt[k] != b.dt[k])   /* (an effect's whole-number parameter: an old
                                                                   patch's leftover float there, cut as Surge cuts it) */
                    why = "value", sfm_param_name((int)k, nm, sizeof nm),
                    printf("  %s %.9g/%.9g fl %d/%d dt %d/%d\n", nm, a.v[k], b.v[k], a.fl[k], b.fl[k], a.dt[k], b.dt[k]);
            if (!why && a.nmod != b.nmod)
                why = "modulation count";
            for (k = 0; !why && k < a.nmod; k++)
                if (a.mod[k].dst != b.mod[k].dst || a.mod[k].src != b.mod[k].src || a.mod[k].src_index != b.mod[k].src_index ||
                    a.mod[k].muted != b.mod[k].muted || (a.mod[k].dst < G_N && a.mod[k].src_scene != b.mod[k].src_scene) ||
                    !close(a.mod[k].depth, b.mod[k].depth))
                    why = "modulation";
            if (!why && (strcmp(a.name, b.name) || strcmp(a.category, b.category)))
                why = "name";
            for (k = 0; !why && k < 8; k++)
                if (!close(a.macro[k], b.macro[k]) || strcmp(a.macro_label[k], b.macro_label[k]))
                    why = "macro";
            if (!why && (a.macro_bip != b.macro_bip || memcmp(a.mono_prio, b.mono_prio, 2) || memcmp(a.mono_env, b.mono_env, 2)))
                why = "macro/mono";
            if (!why && memcmp(a.alias_amp, b.alias_amp, sizeof a.alias_amp))
                why = "alias";
            if (why && !strcmp(why, "alias"))
                for (k = 0; k < 6; k++)
                    if (memcmp(a.alias_amp[k / 3][k % 3], b.alias_amp[k / 3][k % 3], 16)) {
                        int j;
                        printf("  osc %u:", k);
                        for (j = 0; j < 16; j++) printf(" %d/%d", a.alias_amp[k / 3][k % 3][j], b.alias_amp[k / 3][k % 3][j]);
                        printf("\n");
                    }
            for (k = 0; !why && k < 24; k++) {
                const sfm_seq_t *x = &a.seq[k / 12][k % 12], *y = &b.seq[k / 12][k % 12];
                int j;
                if ((int)a.v[SFM_SC(k / 12) + S_LFO + (k % 12) * L_N + L_SHAPE] != LT_STEPSEQ)
                    continue;
                if (x->loop_start != y->loop_start || x->loop_end != y->loop_end || ((k % 12) < 6 && (x->trigmask != y->trigmask || x->trigmask_hi != y->trigmask_hi)))
                    why = "sequence";
                for (j = 0; j < 16; j++)
                    if (f_q(x->steps[j]) != f_q(y->steps[j]))
                        why = "sequence steps";
            }
            if (why) {
                printf("FAIL %s: %s %s\n", argv[i], why, nm);
                bad++;
                continue;
            }
        }
        for (o = 0; o < 6; o++) {
            const sfm_wt_t *x = &a.wt[o / 3][o % 3], *y = &b.wt[o / 3][o % 3];
            if (x->crc && memcmp(x->src, y->src, (size_t)x->size * x->frames * 2)) {
                printf("FAIL %s: table %d samples\n", argv[i], o);
                bad++;
                break;
            }
        }
    }
    if (index) {
        FILE *f = fopen(index, "w");
        int j;
        const char *c;
        if (!f) { printf("cannot write %s\n", index); return 1; }
        fprintf(f, "// SPDX-License-Identifier: GPL-3.0-or-later\n// Generated by host/fxw_test.c --index: a wavetable's name as "
                   "the FM-1 knows it (its CRC) -> [the Surge patch that has it, its oscillator: scene * 3 + osc]\n"
                   "const WT_INDEX = {\n");
        for (j = 0; j < nidx; j++) {
            fprintf(f, "  \"%u\": [\"", idx[j].crc);
            for (c = idx[j].path; *c; c++)
                fprintf(f, *c == '"' || *c == '\\' ? "\\%c" : "%c", *c);
            fprintf(f, "\", %d],\n", idx[j].k);
        }
        fprintf(f, "};\n");
        fclose(f);
        printf("%d tables indexed\n", nidx);
    }
    printf("%d patches written and read back, %d failed; largest .fxp %u bytes\n", n, bad, maxsz);
    return bad != 0;
}
