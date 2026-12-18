/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Twist's C port against Plaits' C++ (twist_ref.cc): every engine, with and without the LPG, sample for sample.
 *   host/twist/build.sh, then build/twist_test */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "../../app/dsp/sfm_tw_voice.c"

void ref_init(void);
void ref_seed(uint32_t s);
void ref_render(int engine, float note, float h, float t, float m, float dec, float col, int lpg, int gate, float fm_note,
                float fm_amount, int16_t *out, int16_t *aux, int n);

static tw_state_t st;

int main(void)
{
    static const float set[3][4] = { { 0.5f, 0.5f, 0.5f, 48.0f }, { 0.1f, 0.8f, 0.3f, 60.0f }, { 0.9f, 0.2f, 0.75f, 36.0f } };
    int e, c, lpg, bad = 0;
    for (e = 0; e < 16; e++) {
#ifndef TW_WAVES
        if (e == 5)
            continue;
#endif
        for (lpg = 0; lpg < 2; lpg++)
            for (c = 0; c < 3; c++) {
                const int sub = lpg ? 1 : 4, total = 24000;
                tw_in_t in;
                int16_t ro[24], ra[24], co[24], ca[24];
                double num = 0.0, den = 0.0, peak = 0.0;
                int i, k, first = -1, md = 0;
                memset(&in, 0, sizeof in);
                in.engine = e, in.lpg_on = lpg, in.note = set[c][3];
                ref_init();
                ref_seed(0x21u), tw_rng = 0x21u;
                memset(&st, 0, sizeof st);
                st.engine = -1, st.peak[0] = st.peak[1] = 0.5f, st.lpg_gain = 1.0f, st.lpg_freq = 0.5f;
                svf_init(&st.lpg_f[0]), svf_init(&st.lpg_f[1]);
                st.harm.v = set[c][0], st.timb.v = set[c][1], st.morph.v = set[c][2];
                st.harm.target = st.harm.v, st.timb.target = st.timb.v, st.morph.target = st.morph.v;
                st.dec.v = st.dec.target = 0.5f, st.col.v = st.col.target = 0.5f;
                for (i = 0; i < total; i += sub) {
                    in.gate = i < 9600;
                    ref_render(e, in.note, set[c][0], set[c][1], set[c][2], 0.5f, 0.5f, lpg, in.gate, 0.0f, 0.0f, ro, ra, sub);
                    voice_render(&st, e, &in, 0.0f, 0.0f, co, ca, (size_t)sub);
                    for (k = 0; k < sub; k++) {
                        int d = abs(ro[k] - co[k]), d2 = abs(ra[k] - ca[k]);
                        if (i < 4)              /* (the FM engine's first: Plaits never sets its FIR states) */
                            continue;
                        if (d2 > d)
                            d = d2;
                        if (d > md)
                            md = d;
                        if (d > 2 && first < 0)
                            first = i + k;
                        num += (double)(ro[k] - co[k]) * (ro[k] - co[k]) + (double)(ra[k] - ca[k]) * (ra[k] - ca[k]);
                        den += (double)ro[k] * ro[k] + (double)ra[k] * ra[k];
                        if (fabs((double)ro[k]) > peak)
                            peak = fabs((double)ro[k]);
                    }
                }
                {
                    double snr = num > 0.0 ? 10.0 * log10(den / num) : 999.0;
                    int ok = snr > 60.0 || md <= 2;
                    bad += !ok;
                    printf("engine %2d lpg %d set %d: max diff %5d, first %6d, SNR %6.1f dB, peak %6.0f %s\n", e, lpg, c, md,
                           first, snr, peak, ok ? "" : "<--");
                }
            }
    }
    printf("%d differ\n", bad);
    return bad != 0;
}
