/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Surge XT's filters and waveshapers, ported to scalar float C from sst-filters (FilterCoefficientMaker_Impl.h,
 * QuadFilterUnit_Impl.h) and sst-waveshapers (Saturators.h, Effects.h, WaveshaperTables.h), both GPL-3.0-or-later
 * (Copyright the Surge Synthesizer Team).
 *
 * Surge runs its voices at 2x oversampling; SurgeFM runs them at 44.1 kHz, so the coefficient makers get 44100 as
 * their sample rate and three caps move to keep the filters inside the band: the SVF's frequency cap (0.11 of the
 * oversampled rate in Surge, 0.16 here), the Moog ladder's (0.187 there, 0.35 here) and the biquads' highest cutoff
 * (75 semitones above A440 there, 65.9 here: 0.45 of the sample rate). The comb reads its delay line with a linear
 * interpolation instead of Surge's 12-tap sinc. */
#include "sfm_dsp.h"

#define PI2 6.28318530718f
#define SVF_CAP 0.16f
#define MOOG_CAP 0.35f
#define BIQ_TOP 65.9f

/* the type SurgeFM plays for a Surge type: its own, or the nearest one it has (the patch is flagged LIM_FILTER) */
int filt_played_type(int t)
{
    switch (t) {
    case FT_NONE: case FT_LP12: case FT_LP24: case FT_LPMOOG: case FT_HP12: case FT_HP24: case FT_BP12:
    case FT_NOTCH12: case FT_COMB_POS: case FT_SNH: case FT_BP24: case FT_NOTCH24: case FT_COMB_NEG: case FT_APF:
        return t;
    case FT_VINTAGELADDER: case FT_OBXD_4POLE: case FT_DIODE: case FT_K35_LP: case FT_CUTOFFWARP_LP:
    case FT_RESWARP_LP: case FT_TRIPOLE: case FT_CASCADE_LP: case FT_OBXD_XPANDER:
        return FT_LPMOOG;
    case FT_OBXD_2POLE_LP: case FT_CYTOMIC_SVF:
        return FT_LP12;
    case FT_OBXD_2POLE_HP: case FT_K35_HP: case FT_CUTOFFWARP_HP: case FT_RESWARP_HP: case FT_CASCADE_HP:
        return FT_HP12;
    case FT_OBXD_2POLE_BP: case FT_CUTOFFWARP_BP: case FT_RESWARP_BP: case FT_CASCADE_BP: case FT_CASCADE_PK:
        return FT_BP12;
    case FT_OBXD_2POLE_N: case FT_CUTOFFWARP_N: case FT_RESWARP_N: case FT_CASCADE_N:
        return FT_NOTCH12;
    case FT_CUTOFFWARP_AP: case FT_RESWARP_AP: case FT_CASCADE_AP:
        return FT_APF;
    default:
        return FT_NONE;
    }
}

void filt_reset(sfm_filt_t *f)
{
    int i;
    for (i = 0; i < 8; i++)
        f->C[i] = f->dC[i] = f->tC[i] = 0.0f;
    for (i = 0; i < 5; i++)
        f->R[i] = 0.0f;
    f->first = 1;
    f->wp = 0;
    if (f->db)
        for (i = 0; i < COMB_N + 16; i++)
            f->db[i] = 0.0f;
}

/* FromDirect: the new coefficients, reached by a smoothed ramp across the block */
static void from_direct(sfm_filt_t *f, const float *n)
{
    int i;
    if (f->first) {
        for (i = 0; i < 8; i++)
            f->C[i] = f->tC[i] = n[i], f->dC[i] = 0.0f;
        f->first = 0;
    } else {
        for (i = 0; i < 8; i++) {
            f->tC[i] = 0.8f * f->tC[i] + 0.2f * n[i];
            f->dC[i] = (f->tC[i] - f->C[i]) * BLK_INV;
        }
    }
}

static void to_lattice(sfm_filt_t *f, float a0inv, float a1, float a2, float b0, float b1, float b2, float g)
{
    float n[8], k1, k2, q1, q2, v1, v2, v3;
    b0 *= a0inv, b1 *= a0inv, b2 *= a0inv, a1 *= a0inv, a2 *= a0inv;
    k1 = a1 / (1.0f + a2);
    k2 = a2;
    q1 = f_sqrt(f_abs(1.0f - k1 * k1));
    q2 = f_sqrt(f_abs(1.0f - k2 * k2));
    v3 = b2;
    v2 = (b1 - a1 * v3) / q2;
    v1 = (b0 - k1 * v2 * q2 - k2 * v3) / (q1 * q2);
    n[0] = k1, n[1] = k2, n[2] = q1, n[3] = q2, n[4] = v1, n[5] = v2, n[6] = v3, n[7] = g;
    from_direct(f, n);
}

static void to_coupled(sfm_filt_t *f, float a0inv, float a1, float a2, float b0, float b1, float b2, float g)
{
    float n[8], ar, ai, sq, bb1, bb2;
    b0 *= a0inv, b1 *= a0inv, b2 *= a0inv, a1 *= a0inv, a2 *= a0inv;
    sq = a1 * a1 - 4.0f * a2;
    ar = 0.5f * -a1;
    sq = f_min(0.0f, sq);
    ai = 0.5f * f_sqrt(-sq);
    ai = f_max(ai, 8.0f * 1.192092896e-07f);
    bb1 = b1 - a1 * b0;
    bb2 = b2 - a2 * b0;
    n[0] = ar, n[1] = ai, n[2] = 1.0f, n[3] = 0.0f, n[4] = bb1, n[5] = (bb1 * ar + bb2) / ai, n[6] = b0, n[7] = g;
    from_direct(f, n);
}

static float clipscale(float freq, int sub)
{
    return sub == ST_DRIVEN ? (1.0f / 64.0f) * db_to_linear(freq * 0.55f) : sub == ST_CLEAN ? 1.0f / 1024.0f : 0.0f;
}
static float map2pole(float reso, float freq, int sub)
{
    float r2;
    if (sub == ST_MEDIUM || sub == ST_DRIVEN)
        reso *= f_max(0.0f, 1.0f - f_max(0.0f, (freq - 58.0f) * 0.05f));
    r2 = 1.0f - (1.0f - reso) * (1.0f - reso);
    if (sub == ST_MEDIUM)
        return 0.99f - 1.0f * f_clamp(r2, 0.0f, 1.0f);
    if (sub == ST_DRIVEN)
        return 1.0f - 1.05f * f_clamp(r2, 0.001f, 1.0f);
    return 2.5f - 2.45f * f_clamp(r2, 0.0f, 1.0f);
}
static float map4pole(float reso, float freq, int sub)
{
    if (sub == ST_MEDIUM || sub == ST_DRIVEN)
        reso *= f_max(0.0f, 1.0f - f_max(0.0f, (freq - 58.0f) * 0.05f));
    if (sub == ST_MEDIUM)
        return 0.99f - 0.9949f * f_clamp(reso, 0.0f, 1.0f);
    if (sub == ST_DRIVEN)
        return 1.0f - 1.05f * f_clamp(reso, 0.001f, 1.0f);
    return 2.5f - 2.3f * f_clamp(reso, 0.0f, 1.0f);
}
static float resoscale(float reso, int sub)
{
    return sub == ST_MEDIUM ? 1.0f - 0.75f * reso * reso : sub == ST_DRIVEN ? 1.0f - 0.5f * reso * reso
           : sub == ST_CLEAN ? 1.0f - 0.25f * reso * reso : 1.0f;
}

/* Coeff_LP12/LP24/HP12/HP24/BP12/BP24 (one routine: the shape and the resonance map differ) */
enum { BQ_LP, BQ_HP, BQ_BP };
static void coeff_biquad(sfm_filt_t *f, int kind, int four, float freq, float reso, int sub)
{
    float gain = resoscale(reso, sub), sinu, cosi, q2inv, alpha, a0, a0inv, a1, a2, b0, b1, b2;
    if (kind == BQ_BP && sub == ST_DRIVEN)
        gain *= 2.0f;
    freq = f_clamp(freq, -55.0f, BIQ_TOP);
    {
        float t = 440.0f * note_to_pitch(freq - 69.0f + 69.0f) * SFM_SR_INV;   /* cycles per sample */
        sinu = f_sin_turn(t);
        cosi = cos_turn_lo(t);
    }
    q2inv = four ? map4pole(reso, freq, sub) : map2pole(reso, freq, sub);
    alpha = sinu * q2inv;
    if (sub != ST_CLEAN)
        alpha = f_min(alpha, f_sqrt(1.0f - cosi * cosi) - 0.0001f);
    a0 = 1.0f + alpha;
    a0inv = 1.0f / a0;
    a1 = -2.0f * cosi;
    a2 = 1.0f - alpha;
    if (kind == BQ_LP) {
        b0 = (1.0f - cosi) * 0.5f, b1 = 1.0f - cosi, b2 = (1.0f - cosi) * 0.5f;
    } else if (kind == BQ_HP) {
        b0 = (1.0f + cosi) * 0.5f, b1 = -(1.0f + cosi), b2 = (1.0f + cosi) * 0.5f;
    } else {
        float q = 0.5f / q2inv;
        b0 = q * alpha, b1 = 0.0f, b2 = -q * alpha;
    }
    if (sub == ST_CLEAN)
        to_lattice(f, a0inv, a1, a2, b0 * gain, b1 * gain, b2 * gain, clipscale(freq, sub));
    else
        to_coupled(f, a0inv, a1, a2, b0 * gain, b1 * gain, b2 * gain, clipscale(freq, sub));
}

static void coeff_svf(sfm_filt_t *f, float freq, float reso, int four)
{
    float n[8] = { 0 }, fr = 440.0f * note_to_pitch(freq), F1, Q1, over;
    F1 = 2.0f * f_sin_turn(0.5f * f_min(SVF_CAP, fr * 0.5f * SFM_SR_INV));
    reso = f_sqrt(f_clamp(reso, 0.0f, 1.0f));
    over = four ? 0.1f : 0.15f;
    Q1 = 2.0f - reso * (2.0f + over) + F1 * F1 * over * 0.9f;
    Q1 = f_min(Q1, f_min(2.0f, 2.0f - 1.52f * F1));
    n[0] = F1;
    n[1] = Q1;
    n[2] = 0.1f * reso * F1;
    n[3] = 1.0f - 0.65f * reso;
    from_direct(f, n);
}

static void coeff_notch(sfm_filt_t *f, float freq, float reso, int mild, int allpass)
{
    float t, sinu, cosi, r2, q2inv, alpha, a0inv;
    freq = f_clamp(freq, -55.0f, BIQ_TOP);
    t = 440.0f * note_to_pitch(freq) * SFM_SR_INV;
    sinu = f_sin_turn(t);
    cosi = cos_turn_lo(t);
    r2 = f_clamp(1.0f - (1.0f - reso) * (1.0f - reso), 0.0f, 1.0f);
    q2inv = mild && !allpass ? 1.0f - 0.99f * r2 : 2.5f - 2.49f * r2;
    alpha = sinu * q2inv;
    a0inv = 1.0f / (1.0f + alpha);
    if (allpass)
        to_lattice(f, a0inv, -2.0f * cosi, 1.0f - alpha, 1.0f - alpha, -2.0f * cosi, 1.0f + alpha, 0.005f);
    else
        to_lattice(f, a0inv, -2.0f * cosi, 1.0f - alpha, 1.0f, -2.0f * cosi, 1.0f, 0.005f);
}

void filt_set(sfm_filt_t *f, int type, int sub, float cutoff, float reso)
{
    int t = filt_played_type(type);
    if (t != type) {                    /* a stand-in: its plainest subtype */
        sub = t == FT_LPMOOG ? 3 : ST_DRIVEN;
        if (t == FT_NOTCH12 || t == FT_APF)
            sub = 0;
    }
    f->sub = sub;
    switch (t) {
    case FT_LP12: case FT_HP12: case FT_BP12: case FT_LP24: case FT_HP24: case FT_BP24: {
        int four = t == FT_LP24 || t == FT_HP24 || t == FT_BP24;
        int kind = (t == FT_LP12 || t == FT_LP24) ? BQ_LP : (t == FT_HP12 || t == FT_HP24) ? BQ_HP : BQ_BP;
        if (sub == ST_STANDARD) {
            static const uint8_t u[3][2] = { { FU_SVF_LP12, FU_SVF_LP24 }, { FU_SVF_HP12, FU_SVF_HP24 },
                                             { FU_SVF_BP12, FU_SVF_BP24 } };
            f->unit = u[kind][four];
            coeff_svf(f, cutoff, reso, (t == FT_LP24 || t == FT_HP24));
        } else {
            int c4 = four;
            if (t == FT_BP12 && (sub == 3 || sub == 4)) {   /* bp12's Legacy Driven, Clean: BP24's coefficients
                                                               (Driven, Clean) on the 12 dB unit, as Surge */
                sub = sub == 3 ? ST_DRIVEN : ST_CLEAN;
                c4 = 1;
            } else if (sub > ST_MEDIUM) {
                sub = (sub & 1) ? ST_DRIVEN : ST_CLEAN;
            }
            f->unit = sub == ST_CLEAN ? (four ? FU_B24 : FU_B12) : (four ? FU_CFC24 : FU_CFC12);
            coeff_biquad(f, kind, c4, cutoff, reso, sub);
        }
        break;
    }
    case FT_NOTCH12: case FT_NOTCH24:
        f->unit = t == FT_NOTCH24 ? FU_B24 : FU_B12;
        coeff_notch(f, cutoff, reso, sub == 1, 0);
        break;
    case FT_APF:
        f->unit = FU_B12;
        coeff_notch(f, cutoff, reso, 0, 1);
        break;
    case FT_LPMOOG: {                   /* Coeff_LP4L */
        float n[8] = { 0 }, gg, tb1, q;
        gg = f_clamp(440.0f * note_to_pitch(cutoff) * SFM_SR_INV, 0.0f, MOOG_CAP);
        tb1 = 1.0f - f_exp2(-PI2 * gg * 1.44269504f);
        q = f_min(2.15f * f_clamp(reso, 0.0f, 1.0f), 0.5f / (tb1 * tb1 * tb1 * tb1));
        n[0] = 3.0f / (3.0f - q);
        n[1] = tb1;
        n[2] = q;
        f->unit = FU_MOOG;
        f->sub = sub < 0 ? 0 : sub > 3 ? 3 : sub;
        from_direct(f, n);
        break;
    }
    case FT_COMB_POS: case FT_COMB_NEG: {   /* Coeff_COMB */
        float n[8] = { 0 }, dt;
        int st = (sub & 1) | (t == FT_COMB_NEG ? 2 : 0);
        if (!f->db) {                   /* no delay line for this voice: no comb */
            f->unit = FU_NONE;
            break;
        }
        dt = SFM_SR / (440.0f * note_to_pitch(cutoff));
        n[0] = f_clamp(dt, 2.0f, (float)COMB_N - 4.0f);
        n[1] = ((st & 2) ? -1.0f : 1.0f) * f_clamp(reso, 0.0f, 1.0f);
        n[2] = (st & 1) ? 0.0f : 0.5f;
        n[3] = 1.0f - n[2];
        f->unit = FU_COMB;
        from_direct(f, n);
        break;
    }
    case FT_SNH: {
        float n[8] = { 0 };
        n[0] = 440.0f * note_to_pitch(cutoff) * SFM_SR_INV;
        n[1] = reso;
        f->unit = FU_SNH;
        from_direct(f, n);
        break;
    }
    default:
        f->unit = FU_NONE;
        break;
    }
}

/* ---------------------------------------------------------------- the units, one sample */
SFM_HOT static inline float svf_stage(float *C, float *R0, float *R1, float R2, float in, float *L2, float *H2)
{
    float L = *R1 + C[0] * *R0, H = in - L - C[1] * *R0, B = *R0 + C[0] * H;
    float l2 = L + C[0] * B, h2 = in - l2 - C[1] * B, b2 = B + C[0] * h2;
    *R0 = b2 * R2;
    *R1 = l2 * R2;
    *L2 = l2;
    *H2 = h2;
    return b2;
}

/* one sample of a filter of type unit (filt_tick, filt_block): C, dC, R the filter's, or the block's copies. fam: any
 * type of unit's family (the case it runs: a constant in filt_block's loops, which then hold no switch) */
F_AI float ft_one(sfm_filt_t *f, int fam, int unit, float *C, const float *dC, float *R, float in)
{
    float y;
    /* each type ramps only the coefficients it reads (the others keep theirs: a type changed under a voice fades
     * out and in, its filter set again from rest, sfm.c) */
#define FT_RAMP(n) do { int i_; for (i_ = 0; i_ < (n); i_++) C[i_] += dC[i_]; } while (0)
    switch (fam) {
    case FU_SVF_LP12: case FU_SVF_HP12: case FU_SVF_BP12: {
        FT_RAMP(4);
        float L, H, B = svf_stage(C, &R[0], &R[1], R[2], in, &L, &H);
        R[2] = f_max(0.1f, 1.0f - C[2] * B * B);   /* Surge uses the first iteration's B; close enough */
        y = unit == FU_SVF_LP12 ? L : unit == FU_SVF_HP12 ? H : B;
        return y * C[3];
    }
    case FU_SVF_LP24: case FU_SVF_HP24: case FU_SVF_BP24: {
        FT_RAMP(4);
        float L, H, B = svf_stage(C, &R[0], &R[1], R[2], in, &L, &H), x;
        x = unit == FU_SVF_LP24 ? L : unit == FU_SVF_HP24 ? H : B;
        B = svf_stage(C, &R[3], &R[4], R[2], x, &L, &H);
        R[2] = f_max(0.1f, 1.0f - C[2] * B * B);
        y = unit == FU_SVF_LP24 ? L : unit == FU_SVF_HP24 ? H : B;
        return y * C[3];
    }
    case FU_CFC12: case FU_CFC24: {
        FT_RAMP(8);
        float s1, s2;
        y = C[4] * R[0] + C[6] * in + C[5] * R[1];
        s1 = in * C[2] + C[0] * R[0] - C[1] * R[1];
        s2 = C[1] * R[0] + C[0] * R[1];
        R[0] = s1 * R[2];
        R[1] = s2 * R[2];
        if (unit == FU_CFC24) {
            float y2 = C[4] * R[3] + C[6] * y + C[5] * R[4];
            s1 = y * C[2] + C[0] * R[3] - C[1] * R[4];
            s2 = C[1] * R[3] + C[0] * R[4];
            R[3] = s1 * R[2];
            R[4] = s2 * R[2];
            y = y2;
        }
        R[2] = f_max(0.1f, 1.0f - C[7] * y * y);
        return y;
    }
    case FU_B12: case FU_B24: {
        FT_RAMP(8);
        float clip = unit == FU_B12 ? R[2] : R[4];
        float f2 = C[3] * in - C[1] * R[1], g2 = C[1] * in + C[3] * R[1];
        float f1 = C[2] * f2 - C[0] * R[0], g1 = C[0] * f2 + C[2] * R[0];
        y = C[6] * g2 + C[5] * g1 + C[4] * f1;
        R[0] = f1 * clip;
        R[1] = g1 * clip;
        if (unit == FU_B24) {
            f2 = C[3] * y - C[1] * R[3], g2 = C[1] * y + C[3] * R[3];
            f1 = C[2] * f2 - C[0] * R[2], g1 = C[0] * f2 + C[2] * R[2];
            R[2] = f1 * clip;
            R[3] = g1 * clip;
            y = C[6] * g2 + C[5] * g1 + C[4] * f1;
            R[4] = f_max(0.1f, 1.0f - C[7] * y * y);
        } else {
            R[2] = f_max(0.1f, 1.0f - C[7] * y * y);
        }
        return y;
    }
    case FU_MOOG:
        FT_RAMP(3);
        R[0] = softclip8(R[0] + C[1] * (in * C[0] - C[2] * (R[3] + R[4]) - R[0]));
        R[1] += C[1] * (R[0] - R[1]);
        R[2] += C[1] * (R[1] - R[2]);
        R[4] = R[3];
        R[3] += C[1] * (R[2] - R[3]);
        return R[f->sub];
    case FU_COMB: {
        FT_RAMP(4);
        float rp = (float)f->wp - C[0], fr, a, b, rd, d;
        int i0, i1;
        if (rp < 0.0f)
            rp += (float)COMB_N;
        i0 = (int)rp;
        fr = rp - (float)i0;
        i1 = (i0 + 1) & (COMB_N - 1);
        a = f->db[i0 & (COMB_N - 1)];
        b = f->db[i1];
        rd = a + (b - a) * fr;
        d = softclip(in + rd * C[1]);
        f->db[f->wp] = d;
        f->wp = (f->wp + 1) & (COMB_N - 1);
        return C[3] * rd + C[2] * in;
    }
    case FU_SNH:
        FT_RAMP(2);
        R[0] += C[0];
        if (R[0] > 0.0f) {
            R[1] = softclip(in - C[1] * R[1]);
            R[0] -= 1.0f;
        }
        return R[1];
    default:
        return in;
    }
}


SFM_HOT float filt_tick(sfm_filt_t *f, float in)
{
    return ft_one(f, f->unit, f->unit, f->C, f->dC, f->R, in);
}

/* the filter over a block, in place: as filt_tick on each sample, its type chosen once and its coefficients and state
 * in locals (no call, no switch a sample) */
SFM_HOT void filt_block(sfm_filt_t *f, float *x)
{
    float C[8], dC[8], R[5];
    int k;
    for (k = 0; k < 8; k++)
        C[k] = f->C[k], dC[k] = f->dC[k];
    for (k = 0; k < 5; k++)
        R[k] = f->R[k];
    const int u = f->unit;
#define FT_BLK(fam) for (k = 0; k < BLK; k++) x[k] = ft_one(f, fam, u, C, dC, R, x[k]); break;
    switch (u) {                        /* a loop for each family (its members differ by a test a sample) */
    case FU_SVF_LP12: case FU_SVF_HP12: case FU_SVF_BP12: FT_BLK(FU_SVF_LP12)
    case FU_SVF_LP24: case FU_SVF_HP24: case FU_SVF_BP24: FT_BLK(FU_SVF_LP24)
    case FU_CFC12: case FU_CFC24: FT_BLK(FU_CFC12)
    case FU_B12: case FU_B24: FT_BLK(FU_B12)
    case FU_MOOG: FT_BLK(FU_MOOG)
    case FU_COMB: FT_BLK(FU_COMB)
    case FU_SNH: FT_BLK(FU_SNH)
#undef FT_BLK
    default:
        return;                         /* (none: the input as it is) */
    }
    for (k = 0; k < 8; k++)
        f->C[k] = C[k];
    for (k = 0; k < 5; k++)
        f->R[k] = R[k];
}

/* ---------------------------------------------------------------- waveshapers */
static float asym_lut[1024];

static float shafted_tanh(float x)
{
    float a = f_exp2(x * 1.44269504f), b = f_exp2(-x * 1.2f * 1.44269504f), c = f_exp2(-x * 1.44269504f);
    return (a - b) / (a + c);
}

void ws_init(void)
{
    int i;
    float z = shafted_tanh(0.5f);
    for (i = 0; i < 1024; i++)
        asym_lut[i] = shafted_tanh((float)(i - 512) * (1.0f / 32.0f) + 0.5f) - z;
}

SFM_HOT float ws_tick(int type, float in, float drive)
{
    float x;
    switch (type) {
    case WS_HARD:
        return f_clamp(in * drive, -1.0f, 1.0f);
    case WS_ASYM: {
        float p = in * drive * 32.0f + 512.0f, fr;
        int e;
        p = f_clamp(p, 0.0f, 1022.0f);
        e = (int)p;
        fr = p - (float)e;
        return asym_lut[e] + (asym_lut[e + 1] - asym_lut[e]) * fr;
    }
    case WS_SINE:
        x = f_clamp(in * drive, -2.0f, 2.0f);
        return f_sin_turn(x * 0.25f);
    case WS_DIGITAL: {
        float q = 16.0f * in / drive + 0.5f;
        return drive * (f_floor(q + 0.5f) - 0.5f) * 0.0625f;
    }
    case WS_NONE:
        return in;
    default: {                          /* soft (and the XT shapes SurgeFM has not ported: LIM_WS) */
        float xx;
        x = in * drive;
        xx = x * x;
        return f_clamp(x * (27.0f + xx) / (27.0f + 9.0f * xx), -1.0f, 1.0f);
    }
    }
}
