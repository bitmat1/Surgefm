/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Loads Surge .fxp files with SurgeFM's loader and checks the stored form: every file named on the command line is
 * fed in 640-byte pieces (as SysEx frames bring it) with its wavetables, packed, unpacked and compared. Prints a summary line per patch
 * with -v. Build: cc -O2 -std=c99 -I app/dsp host/fxp_test.c app/dsp/sfm_fxp.c app/dsp/sfm_patch.c app/dsp/sfm_wt.c -o build/fxp_test */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sfm_fxp.h"

static sfm_patch_t a, b;
static sfm_fxp_t fx;
static uint8_t buf[1 << 20], pk[16384];
static int16_t tables[1 << 17];         /* the patches' wavetables (so that their records are stored and read back) */

int main(int argc, char **argv)
{
    int i, verbose = 0, bad = 0, n = 0, big = 0, lim[16] = { 0 };
    uint32_t maxsz = 0, total = 0;
    for (i = 1; i < argc; i++) {
        FILE *f;
        size_t len, at;
        int r, k;
        uint32_t sz;
        if (!strcmp(argv[i], "-v")) { verbose = 1; continue; }
        f = fopen(argv[i], "rb");
        if (!f) { printf("cannot open %s\n", argv[i]); bad++; continue; }
        len = fread(buf, 1, sizeof buf, f);
        fclose(f);
        sfm_fxp_begin(&fx, &a);
        sfm_fxp_tables(&fx, tables, sizeof tables / 2, SFM_WT_MAX0);
        for (at = 0; at < len; at += 640)
            sfm_fxp_feed(&fx, buf + at, (uint32_t)(len - at < 640 ? len - at : 640));
        r = sfm_fxp_end(&fx);
        if (r != FXP_DONE) { printf("FAIL %d %s\n", r, argv[i]); bad++; continue; }
        n++;
        sz = sfm_patch_pack(&a, pk, sizeof pk);
        if (!sz) { printf("FAIL pack %s\n", argv[i]); bad++; continue; }
        if (sz > 3840) big++;
        if (sz > maxsz) maxsz = sz;
        total += sz;
        if (sfm_patch_unpack(&b, pk, sz)) { printf("FAIL unpack %s\n", argv[i]); bad++; continue; }
        for (k = 0; k < SFM_NP; k++)
            if (a.v[k] != b.v[k] || a.fl[k] != b.fl[k] || a.dt[k] != b.dt[k]) {
                char nm[40];
                sfm_param_name(k, nm, sizeof nm);
                printf("FAIL roundtrip %s: %s %g/%g\n", argv[i], nm, a.v[k], b.v[k]);
                bad++;
                break;
            }
        if (a.nmod != b.nmod || strcmp(a.name, b.name) || memcmp(a.macro, b.macro, sizeof a.macro) ||
            a.macro_bip != b.macro_bip || a.limited != b.limited) { printf("FAIL roundtrip mods/name/macros %s\n", argv[i]); bad++; }
        for (k = 0; k < 6; k++) {
            const sfm_wt_t *x = &a.wt[k / 3][k % 3], *y = &b.wt[k / 3][k % 3];
            if (x->crc != y->crc || (x->crc && (x->size != y->size || x->frames != y->frames || x->flags != y->flags))) {
                printf("FAIL roundtrip wavetable %s\n", argv[i]);
                bad++;
                break;
            }
        }
        for (k = 0; k < 16; k++)
            if (a.limited >> k & 1) lim[k]++;
        if (verbose)
            printf("%-32s rev %2d  mods %3d  %5u B  lim %03x\n", a.name, (int)b.revision, a.nmod, sz, a.limited);
    }
    printf("%d patches, %d failed; stored size max %u B, mean %u B, %d over 3840 B\n", n, bad, maxsz,
           n ? total / (uint32_t)n : 0, big);
    printf("limited: osc %d filter %d ws %d fx %d lfo %d unison %d wavetable %d\n", lim[0], lim[1], lim[2], lim[3],
           lim[4], lim[5], lim[6]);
    return bad != 0;
}
