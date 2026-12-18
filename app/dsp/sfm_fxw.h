/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A Surge .fxp written from a packed patch (sfm_patch_pack's form), a few bytes at a time: what the FM-1 sends back to
 * the librarian (SysEx 0F, 10), and host/fxw_test.c. The XML is Surge's (SurgePatch::save_xml, revision 31): every
 * parameter, its flags written out (a missing "deactivated" or "deform_type" means something else to Surge), the
 * modulation, the step sequences, the macros, the Alias partials; then each oscillator's wavetable, as int16. What
 * SurgeFM never kept (MSEGs, formulas, tuning, the effects it does not play beyond their values) is not there. No
 * memory but the struct: the parameters not in the packed patch are Surge's defaults (sfm_patch_defaults). */
#pragma once
#include "sfm_patch.h"

#define SFM_FXW_LINE 720                /* (the longest part: the Alias partials, 16 attributes) */

typedef struct {
    const uint8_t *pk;                  /* the packed patch: it must stay where it is (or be set again, the same) */
    uint32_t pn;
    sfm_wt_t wt[2][3];                  /* its tables (sfm_fxw_begin), their samples (src) for the caller to find */
    uint32_t total, xml, pos;           /* the file's bytes, the XML's; the next byte read */
    int stage, i, k;                    /* where the writer is */
    char line[SFM_FXW_LINE];
    int ll, lp;                         /* the line made, and read so far */
} sfm_fxw_t;

/* the packed patch's header and tables read: 0 ok (then fill wt[..].src, or set crc 0 for a table not found) */
int sfm_fxw_begin(sfm_fxw_t *w, const uint8_t *pk, uint32_t n);
/* the file's size, and the writer at its start */
uint32_t sfm_fxw_size(sfm_fxw_t *w);
/* its next bytes (up to n): how many, 0 at the end */
uint32_t sfm_fxw_read(sfm_fxw_t *w, uint8_t *out, uint32_t n);
