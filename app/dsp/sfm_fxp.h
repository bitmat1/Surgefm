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
    int na;                             /* attributes so far */
    int nlen, alen, vlen;
    char name[FXP_NAME];
    char an[FXP_ATTRS][16];
    char av[FXP_ATTRS][FXP_VAL];
} sfm_fxp_t;

enum { FXP_MORE = 0, FXP_DONE = 1, FXP_ERR_HEADER = -1, FXP_ERR_XML = -2 };

void sfm_fxp_begin(sfm_fxp_t *s, sfm_patch_t *p);
int sfm_fxp_feed(sfm_fxp_t *s, const uint8_t *b, uint32_t n);    /* FXP_* */
int sfm_fxp_end(sfm_fxp_t *s);          /* fixes, limits: FXP_DONE when a patch came, else an error */
