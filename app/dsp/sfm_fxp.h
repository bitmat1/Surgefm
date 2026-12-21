/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Loading a Surge XT patch (.fxp, or its XML alone) into an sfm_patch_t, a few bytes at a time: the FM-1 gets a patch
 * in SysEx frames and never holds the whole file (Surge's patches are 20-45 KB of XML). The host's converter uses the
 * same code. Follows SurgePatch::load_xml (src/common/SurgePatch.cpp). */
#pragma once
#include <stdint.h>
#include "sfm_patch.h"

#define FXP_NAME 28
#define FXP_VAL 44
#define FXP_ATTRS 24

typedef struct {
    sfm_patch_t *p;
    uint32_t pos;                       /* bytes fed */
    uint32_t xml_at, xml_len;           /* where the XML starts and its length (from the header); 0: not known */
    uint8_t head[92];
    int state, quote, closing, selfclose, done, err;
    int in_params, cur;                 /* inside <parameters>; the parameter the next <modrouting> belongs to */
    int cur_int;                        /* it is a whole number or a switch */
    int na;                             /* attributes so far */
    int nlen, alen, vlen;
    char name[FXP_NAME];
    char an[FXP_ATTRS][16];
    char av[FXP_ATTRS][FXP_VAL];
    /* the wavetables after the XML: each table's bytes (the header's wtsize, [scene * 3 + oscillator]); where their
     * samples go (sfm_fxp_tables; without it they are left out), as sfm_patch.h's wavetables are kept */
    uint32_t wt_len[6];
    int16_t *wt_buf;
    uint32_t wt_cap, wt_used, wt_max0;  /* words */
    int wt_i, wt_keep, wt_vn;           /* the table coming in (6: none left); it is kept; its sample's bytes so far */
    uint32_t wt_at, wt_v, wt_k;         /* its bytes so far; the sample's bits; its samples so far */
    uint32_t wt_n, wt_f, wt_step;       /* its samples a frame, frames, and the frames kept (one in wt_step) */
    uint16_t wt_flags;
    uint8_t wt_h[12];
} sfm_fxp_t;

enum { FXP_MORE = 0, FXP_DONE = 1, FXP_ERR_HEADER = -1, FXP_ERR_XML = -2 };

void sfm_fxp_begin(sfm_fxp_t *s, sfm_patch_t *p);
int sfm_fxp_feed(sfm_fxp_t *s, const uint8_t *b, uint32_t n);    /* FXP_* */
/* the wavetables' samples into buf (words of it, each table max0 samples at most, SFM_WT_MAX0): after
 * sfm_fxp_begin, before the tables come. A table that does not fit is left out (and its patch LIM_WAVETABLE) */
void sfm_fxp_tables(sfm_fxp_t *s, int16_t *buf, uint32_t words, uint32_t max0);
int sfm_fxp_has_tables(const sfm_fxp_t *s);   /* 1 once the header has shown a wavetable to come */
int sfm_fxp_end(sfm_fxp_t *s);          /* fixes, limits: FXP_DONE when a patch came, else an error */
