/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Surge XT's oscillators (src/common/dsp/oscillators), ported to scalar float C at the FM-1's 44.1 kHz:
 *
 *  Classic  ClassicOscillator.cpp: the same waveform (classicSegment's four impulses over two periods, a constant
 *           slope between them, Shape / Width 1 / Width 2 / Sub Mix / Sync), built in the time domain with a
 *           polyBLEP at each step instead of Surge's windowed-sinc BLIT, and its DC removed exactly.
 *  Modern   ModernOscillator.cpp: DPW saw, pulse and triangle / square / sine, sync (SurgeFM S0's port).
 *  Sine     SineOscillator.cpp: shapes 0..8 (the quadrant shapes), feedback, FM.
 *  FM2/FM3  FM2Oscillator.cpp, FM3Oscillator.cpp: their sine operators, depths and ratios.
 *  S&H      SampleAndHoldOscillator.cpp: a correlated noise held for a period (simplified).
 *
 * Unison follows sst-basic-blocks' UnisonSetup (detune spread, pan law, 1/sqrt(n)), at most SFM_UNI voices; drift is
 * its DriftLFO. Surge XT is Copyright 2018-2024 its authors (and 2004-2018 Claes Johanson, Vember Audio). */
#include "sfm_dsp.h"

#define PI2 6.28318530718f

int osc_played_type(int t)
{
    switch (t) {
    case OT_CLASSIC: case OT_SINE: case OT_FM2: case OT_FM3: case OT_MODERN: case OT_SHNOISE:
        return t;
    case OT_AUDIOIN:
        return -1;                      /* no audio input: silent */
    default:
        return OT_CLASSIC;              /* wavetable, window, string, twist, alias: a saw stands in (LIM_*) */
    }
}

SFM_HOT static inline float pitch_dp(float pitch)       /* periods per sample */
{
    float dp = 440.0f * f_exp2((pitch - 69.0f) * (1.0f / 12.0f)) * SFM_SR_INV;
    return dp > 0.45f ? 0.45f : dp;
}

static int uni_count(int type, sfm_oscp_t q)
{
    int n;
    if (type != OT_CLASSIC && type != OT_MODERN && type != OT_SINE)
        return 1;
    n = (int)q.p[O_P6];
    return n < 1 ? 1 : n > SFM_UNI ? SFM_UNI : n;
}

void osc_start(sfm_osc_t *o, sfm_oscp_t q, float pitch)
{
    int i, retrig = q.p[O_RETRIGGER] > 0.5f, t = osc_played_type((int)q.p[O_TYPE]);
    (void)pitch;
    o->type = t;
    o->n = uni_count(t, q);
    o->ph_rm1 = o->ph_rm2 = o->ph_am = 0.0f;
    o->om_prev = -1.0f;
    for (i = 0; i < 2; i++)
        o->hpz[i][0] = o->hpz[i][1] = o->lpz[i][0] = o->lpz[i][1] = 0.0f;
    o->pw = f_clamp(q.p[O_P1], 0.001f, 0.999f);
    o->pw2 = 2.0f * f_clamp(q.p[O_P2], 0.001f, 0.999f);
    for (i = 0; i < SFM_UNI; i++) {
        sfm_uni_t *u = &o->u[i];
        float r = retrig ? 0.0f : rand01();
        u->prevL = u->prevR = 0.0f;
        u->last = u->last2 = u->tf = 0.0f;
        u->drift = 0.0f;
        u->seg = 0;
        u->sync_ph = 0.0f;
        if (t == OT_CLASSIC) {
            u->ph = 2.0f * r;           /* the cycle is two periods long */
            u->seg = -1;                /* found on the first sample */
        } else {
            u->ph = r;
        }
        if (t == OT_FM2 || t == OT_FM3 || t == OT_SINE)
            u->ph = retrig ? 0.0f : r;
    }
}

/* DriftLFO::next (sst-basic-blocks OscillatorDriftUnisonCharacter.h): heavily filtered noise, about +-0.5 */
SFM_HOT static inline float drift_next(sfm_uni_t *u)
{
    u->drift = u->drift * (1.0f - 0.00001f) + rand11() * 0.00001f;
    return u->drift * 316.227766f;
}

/* UnisonSetup: voice v's detune in units of the spread, and its pans */
SFM_HOT static void uni_setup(int n, int v, float *det, float *pl, float *pr)
{
    float mid, d;
    if (n == 1) {
        *det = 0.0f;
        *pl = *pr = 1.0f;
        return;
    }
    *det = 2.0f / (float)(n - 1) * (float)v - 1.0f;
    mid = (float)n * 0.5f - 0.5f;
    d = f_abs((float)v - mid) / mid;
    if ((n & 1) && v >= (n >> 1))
        d = -d;
    if (v & 1)
        d = -d;
    *pl = 1.0f - d;
    *pr = 1.0f + d;
}

/* ================================================================ Classic */
typedef struct {
    float b[5];                         /* the segments' starts (b[4] = 2: the cycle's end) */
    float s[4];                         /* the level at each segment's start */
    float k;                            /* the slope, down, per period */
    float g[4];                         /* the step into each segment (g[0]: from the cycle's end into seg 0) */
    float mean;
} classic_shape_t;

/* classicSegment (ClassicOscillator.cpp), evaluated over the whole cycle */
SFM_HOT static void classic_shape(classic_shape_t *c, float wf, float sub, float pw, float pw2)
{
    float dur[4], e;
    int i;
    float tg = ((1.0f + wf) * 0.5f + (1.0f - pw) * (-wf)) * (1.0f - sub) + 0.5f * sub * (2.0f - pw2);
    dur[0] = pw * pw2;
    dur[1] = (1.0f - pw) * (2.0f - pw2);
    dur[2] = pw * (2.0f - pw2);
    dur[3] = (1.0f - pw) * pw2;
    c->k = (1.0f + wf) * (1.0f - sub);
    c->g[1] = wf * (1.0f - sub) - sub;
    c->g[2] = 1.0f - sub;
    c->g[3] = wf * (1.0f - sub) + sub;
    c->b[0] = 0.0f;
    c->s[0] = tg;
    for (i = 1; i < 4; i++) {
        c->b[i] = c->b[i - 1] + dur[i - 1];
        c->s[i] = c->s[i - 1] - dur[i - 1] * c->k + c->g[i];
    }
    c->b[4] = 2.0f;
    e = c->s[3] - dur[3] * c->k;
    c->g[0] = tg - e;
    c->mean = 0.0f;
    for (i = 0; i < 4; i++)
        c->mean += dur[i] * (c->s[i] - 0.5f * dur[i] * c->k);
    c->mean *= 0.5f;
}

SFM_HOT static inline float classic_level(const classic_shape_t *c, int seg, float ph)
{
    return c->s[seg] - (ph - c->b[seg]) * c->k;
}

SFM_HOT static int classic_seg(const classic_shape_t *c, float ph)
{
    return ph < c->b[1] ? 0 : ph < c->b[2] ? 1 : ph < c->b[3] ? 2 : 3;
}

SFM_HOT static void run_classic(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm,
                        float fmdepth, float *L, float *R)
{
    float wf = f_clamp(q.p[O_P0], -1.0f, 1.0f), sub = f_clamp(q.p[O_P3], 0.0f, 1.0f);
    float sync = q.p[O_P4] > 0.0f ? q.p[O_P4] : 0.0f;
    float spread = ext(q.p[O_P5], q.fl[O_P5] & PF_EXT, 12.0f);
    float att = o->n == 1 ? 1.0f : f_rsqrt((float)o->n);
    int synced = sync > 0.0001f, v, k;
    classic_shape_t c;
    if (o->type != (int)q.p[O_TYPE]) {  /* a stand-in for another type: Classic's defaults */
        wf = 0.0f, sub = 0.0f, sync = 0.0f, synced = 0;
    }
    classic_shape(&c, wf, sub, o->pw, o->pw2);
    for (v = 0; v < o->n; v++) {
        sfm_uni_t *u = &o->u[v];
        float det, pl, pr, base, dpw, dps, prev = u->prevL;
        uni_setup(o->n, v, &det, &pl, &pr);
        pl *= att, pr *= att;
        base = pitch + drift * drift_next(u) + spread * det;
        dps = pitch_dp(base);
        dpw = synced ? pitch_dp(base + f_min(sync, 156.0f - base)) : dps;
        if (u->seg < 0)
            u->seg = classic_seg(&c, u->ph);
        for (k = 0; k < BLK; k++) {
            float d = dpw, cur, bprev = 0.0f, bcur = 0.0f;
            if (fm)
                d *= f_clamp(1.0f + fmdepth * fm[k], 0.1f, 1.9f);
            u->ph += d;
            /* the steps this sample crossed, each with its polyBLEP (2 samples: this one and the last) */
            while (u->ph >= c.b[u->seg + 1]) {
                float x = (u->ph - c.b[u->seg + 1]) / d, g;
                if (u->seg == 3) {
                    u->ph -= 2.0f;
                    u->seg = 0;
                    o->pw = f_clamp(q.p[O_P1], 0.001f, 0.999f);  /* latched at a cycle's start, as Surge does */
                    o->pw2 = 2.0f * f_clamp(q.p[O_P2], 0.001f, 0.999f);
                    if (o->type != (int)q.p[O_TYPE])
                        o->pw = 0.5f, o->pw2 = 1.0f;
                    classic_shape(&c, wf, sub, o->pw, o->pw2);
                    g = c.g[0];
                    if (u->ph >= c.b[1])
                        u->seg = classic_seg(&c, u->ph);
                } else {
                    u->seg++;
                    g = c.g[u->seg];
                }
                x = f_clamp(x, 0.0f, 1.0f);
                bcur -= g * 0.5f * (1.0f - x) * (1.0f - x);
                bprev += g * 0.5f * x * x;
            }
            if (synced) {               /* the leader restarts the cycle every two of its periods (Surge's t * 2) */
                u->sync_ph += dps;
                if (u->sync_ph >= 2.0f) {
                    float x = (u->sync_ph - 2.0f) / dps, before, g;
                    u->sync_ph -= 2.0f;
                    x = f_clamp(x, 0.0f, 1.0f);
                    before = classic_level(&c, u->seg, u->ph - x * d);
                    u->ph = x * d;
                    u->seg = classic_seg(&c, u->ph);
                    g = c.s[0] - before;
                    bcur -= g * 0.5f * (1.0f - x) * (1.0f - x);
                    bprev += g * 0.5f * x * x;
                }
            }
            cur = classic_level(&c, u->seg, u->ph) - c.mean + bcur;
            prev += bprev;
            /* one sample late: the last one is final now */
            if (stereo) {
                L[k] += prev * pl;
                R[k] += prev * pr;
            } else {
                L[k] += prev * att;
            }
            prev = cur;
        }
        u->prevL = prev;
    }
}

/* ================================================================ Modern (DPW) */
#define ONE_SIXTH 0.16666667f

SFM_HOT static inline float saw_gen(float p01)
{
    float p = (p01 - 0.5f) * 2.0f;
    return (p * p * p - p) * ONE_SIXTH;
}
SFM_HOT static inline float saw_comp(float p, float dp)
{
    float p1, p2;
    if (p >= 3.0f * dp)
        return (p - dp - 0.5f) * 2.0f;
    p1 = p - dp;
    if (p1 < 0.0f)
        p1 += 1.0f;
    p2 = p - 2.0f * dp;
    if (p2 < 0.0f)
        p2 += 1.0f;
    return (saw_gen(p) + saw_gen(p2) - 2.0f * saw_gen(p1)) * (0.25f / (dp * dp));
}
SFM_HOT static inline float tri_gen(float p01)
{
    float p = (p01 - 0.5f) * 2.0f, tp = p + 0.5f, s;
    if (tp > 1.0f)
        tp -= 2.0f;
    s = tp < 0.0f ? -1.0f : 1.0f;
    return (2.0f + tp * tp * (3.0f - 2.0f * s * tp)) * ONE_SIXTH;
}
SFM_HOT static inline float tri_comp(float p, float dp)
{
    float p1, p2;
    if (f_abs(p - 0.25f) >= 3.0f * dp && f_abs(p - 0.75f) >= 3.0f * dp) {
        float pc = p - dp, x, tp, s;
        if (pc < 0.0f)
            pc += 1.0f;
        x = (pc - 0.5f) * 2.0f;
        tp = x + 0.5f;
        if (tp > 1.0f)
            tp -= 2.0f;
        s = tp < 0.0f ? -1.0f : 1.0f;
        return 1.0f - 2.0f * s * tp;
    }
    p1 = p - dp;
    if (p1 < 0.0f)
        p1 += 1.0f;
    p2 = p - 2.0f * dp;
    if (p2 < 0.0f)
        p2 += 1.0f;
    return (tri_gen(p) + tri_gen(p2) - 2.0f * tri_gen(p1)) * (0.25f / (dp * dp));
}

SFM_HOT static void run_modern(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm,
                       float fmdepth, float *L, float *R)
{
    float sawm = 0.5f * q.p[O_P0], sqrm = 0.5f * q.p[O_P1], trim = 0.5f * q.p[O_P2];
    float pw_half = 1.0f - f_clamp(q.p[O_P3], 0.01f, 0.99f);
    float sync = q.p[O_P4] > 0.0f ? q.p[O_P4] : 0.0f;
    float spread = ext(q.p[O_P5], q.fl[O_P5] & PF_EXT, 12.0f);
    float att = o->n == 1 ? 1.0f : f_rsqrt((float)o->n);
    float fmd = 16.0f * fmdepth * fmdepth * fmdepth;
    int multi = q.dt[O_P2] & 0xF, synced = sync > 0.0001f, v, k;
    if (q.fl[O_P0] & PF_DEACT)
        sawm = 0.0f;
    if (q.fl[O_P1] & PF_DEACT)
        sqrm = 0.0f;
    if (q.fl[O_P2] & PF_DEACT)
        trim = 0.0f;
    for (v = 0; v < o->n; v++) {
        sfm_uni_t *u = &o->u[v];
        float det, pl, pr, base, dp, dsp;
        uni_setup(o->n, v, &det, &pl, &pr);
        pl *= att, pr *= att;
        base = pitch + drift * drift_next(u) + spread * det;
        dp = pitch_dp(base);
        dsp = synced ? pitch_dp(base + sync) : dp;
        for (k = 0; k < BLK; k++) {
            float p = u->sync_ph, res;
            if (fm) {
                p += fmd * fm[k];
                p -= f_floor(p);
            }
            if (synced) {
                float denom = 0.25f / (dsp * dsp), sb[3], ob[3], tb[3], ph[3];
                int s;
                ph[0] = p;
                ph[1] = p - dsp + (p < dsp ? 1.0f : 0.0f);
                ph[2] = p - 2.0f * dsp + (p < 2.0f * dsp ? 1.0f : 0.0f);
                for (s = 0; s < 3; s++) {
                    float x = (ph[s] - 0.5f) * 2.0f, x3 = x * x * x, pwp = x + 2.0f * pw_half;
                    if (pwp > 1.0f)
                        pwp -= 2.0f;
                    sb[s] = (x3 - x) * ONE_SIXTH;
                    ob[s] = (pwp * pwp * pwp - pwp) * ONE_SIXTH;
                    tb[s] = tri_gen(ph[s]);
                }
                res = (sawm * (sb[0] + sb[2] - 2.0f * sb[1]) + trim * (tb[0] + tb[2] - 2.0f * tb[1]) +
                       sqrm * ((ob[0] + ob[2] - 2.0f * ob[1]) - (sb[0] + sb[2] - 2.0f * sb[1]))) * denom;
            } else {
                float sawv = saw_comp(p, dsp), poff = p + pw_half;
                if (poff >= 1.0f)
                    poff -= 1.0f;
                res = sawm * sawv + sqrm * (saw_comp(poff, dsp) - sawv);
                if (trim != 0.0f) {
                    if (multi == 1) {   /* square */
                        float ph2 = p + 0.5f;
                        if (ph2 >= 1.0f)
                            ph2 -= 1.0f;
                        res += trim * (saw_comp(ph2, dsp) - sawv);
                    } else if (multi == 2) {
                        res += trim * f_sin_turn(p - dsp);
                    } else {
                        res += trim * tri_comp(p, dsp);
                    }
                }
            }
            res = res * (1.0f - u->tf) + u->tf * u->last2;
            u->ph += dp;
            u->sync_ph += dsp;
            u->tf = 0.0f;
            if (u->ph > 1.0f) {
                u->ph -= 1.0f;
                if (u->seg) {
                    float sp = u->ph * dsp / dp;
                    u->sync_ph = sp - f_floor(sp);
                    if (synced)
                        u->tf = 0.5f;
                    u->last2 = res + (u->last - res) * dsp;
                }
                u->seg = !u->seg;
            }
            u->last = res;
            if (u->sync_ph > 1.0f)
                u->sync_ph -= 1.0f;
            if (stereo) {
                L[k] += res * pl;
                R[k] += res * pr;
            } else {
                L[k] += res * att;
            }
        }
    }
}

/* ================================================================ Sine */
SFM_HOT static inline float sine_shape(int mode, float s, float c)
{
    switch (mode) {
    case 1:
        return s >= 0.0f ? s * s : -s * s;
    case 2:
        return s >= 0.0f ? s : 0.0f;
    case 3:
        return s >= 0.0f ? s * s : 0.0f;
    case 4:
        return s >= 0.0f ? 2.0f * s * c : 0.0f;
    case 5: {
        float s2 = 2.0f * s * c;
        return s >= 0.0f ? (s2 >= 0.0f ? s2 * s2 : -s2 * s2) : 0.0f;
    }
    case 6:
        return s >= 0.0f ? f_abs(2.0f * s * c) : 0.0f;
    case 7: {
        float s2 = 2.0f * s * c;
        return s >= 0.0f ? s2 * s2 : 0.0f;
    }
    case 8:
        return 2.0f * (s >= 0.0f ? s : 0.0f) - 1.0f;
    default:
        return s;
    }
}

/* the sine oscillator's shapes, for the ring modulator's carrier (flash code: RAM code through SFM_FAR) */
float osc_sine_shape(int mode, float s, float c) { return SFM_FAR(sine_shape)(mode, s, c); }

SFM_HOT static void run_sine(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm,
                     float fmdepth, float *L, float *R)
{
    int mode = (int)q.p[O_P0], v, k;
    float fb = ext(q.p[O_P1], q.fl[O_P1] & PF_EXT, 4.0f);
    float spread = ext(q.p[O_P5], q.fl[O_P5] & PF_EXT, 12.0f);
    float att = o->n == 1 ? 1.0f : f_rsqrt((float)o->n);
    float fv = 32.0f * F_PI * fmdepth * fmdepth * fmdepth * (1.0f / PI2);    /* radians to turns */
    if (mode < 0 || mode > 8)
        mode = 0;
    for (v = 0; v < o->n; v++) {
        sfm_uni_t *u = &o->u[v];
        float det, pl, pr, dp;
        uni_setup(o->n, v, &det, &pl, &pr);
        pl *= att, pr *= att;
        dp = pitch_dp(pitch + drift * drift_next(u) + spread * det);
        for (k = 0; k < BLK; k++) {
            float ph = u->ph, s, c, y;
            if (fb != 0.0f)
                ph += (fb < 0.0f ? u->last * u->last * -fb : u->last * fb) * (1.0f / PI2);
            if (fm)
                ph += fv * fm[k];
            s = f_sin_turn(ph);
            c = f_cos_turn(ph);
            y = sine_shape(mode, s, c);
            u->last = y;
            u->ph += dp;
            if (u->ph >= 1.0f)
                u->ph -= 1.0f;
            if (stereo) {
                L[k] += y * pl;
                R[k] += y * pr;
            } else {
                L[k] += y * att;
            }
        }
    }
}

/* ================================================================ FM2 / FM3 */
SFM_HOT static float fm3_ratio(float f, int extended, int absolute, float omega_carrier)
{
    float m = f;
    if (absolute) {
        float note = 69.0f + 69.0f * (f - 16.0f) / 16.0f;
        return f_min(F_PI, PI2 * pitch_dp(note));
    }
    if (extended)
        m = f > 16.0f ? (f - 16.0f) * 31.0f / 16.0f + 1.0f : -((16.0f - f) * 31.0f / 16.0f + 1.0f);
    if (m < 0.0f)
        m = -1.0f / m;
    return f_min(F_PI, omega_carrier * m);
}

SFM_HOT static void run_fm(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm,
                   float fmdepth, float *L, float *R)
{
    sfm_uni_t *u = &o->u[0];
    float omega = f_min(F_PI, PI2 * pitch_dp(pitch + drift * drift_next(u)));
    float om0, dom, r1, r2, r3 = 0.0f, d1, d2, d3 = 0.0f, phoff = 0.0f, fbv, fmd;
    int k, mode = q.dt[O_P6] != 0;
    if (o->om_prev < 0.0f)
        o->om_prev = omega;
    /* the carrier's increment ramps across the block, centred on this block's omega (Surge does the same) */
    dom = (omega - o->om_prev) * BLK_INV;
    om0 = omega - dom * 0.5f * (float)(BLK - 1);
    o->om_prev = omega;
    if (o->type == OT_FM2) {
        float sh = ext(q.p[O_P4], q.fl[O_P4] & PF_EXT, 10.0f) * SFM_SR_INV;
        r1 = f_min(F_PI, omega * (float)(int)q.p[O_P1] + sh);
        r2 = f_min(F_PI, omega * (float)(int)q.p[O_P3] - sh);
        d1 = q.p[O_P0] * q.p[O_P0] * q.p[O_P0] * 8.0f * F_PI;
        d2 = q.p[O_P2] * q.p[O_P2] * q.p[O_P2] * 8.0f * F_PI;
        phoff = PI2 * q.p[O_P5];
    } else {
        r1 = fm3_ratio(q.p[O_P1], q.fl[O_P1] & PF_EXT, q.fl[O_P1] & PF_ABS, omega);
        r2 = fm3_ratio(q.p[O_P3], q.fl[O_P3] & PF_EXT, q.fl[O_P3] & PF_ABS, omega);
        r3 = f_min(F_PI, PI2 * pitch_dp(60.0f + q.p[O_P5]));
        d1 = 32.0f * F_PI * q.p[O_P0] * q.p[O_P0] * q.p[O_P0];
        d2 = 32.0f * F_PI * q.p[O_P2] * q.p[O_P2] * q.p[O_P2];
        d3 = 32.0f * F_PI * q.p[O_P4] * q.p[O_P4] * q.p[O_P4];
    }
    fbv = ext(q.p[O_P6], q.fl[O_P6] & PF_EXT, 4.0f);
    fmd = 32.0f * F_PI * fmdepth * fmdepth * fmdepth;
    for (k = 0; k < BLK; k++) {
        float avg = mode ? 0.5f * (u->last + u->last2) : u->last, x, y;
        float fba = fbv < 0.0f ? avg * avg * -fbv : avg * fbv;
        o->ph_rm1 += r1;
        o->ph_rm2 += r2;
        if (o->ph_rm1 > PI2)
            o->ph_rm1 -= PI2;
        if (o->ph_rm2 > PI2)
            o->ph_rm2 -= PI2;
        x = u->ph + d1 * f_sin_turn(o->ph_rm1 * (1.0f / PI2)) + d2 * f_sin_turn(o->ph_rm2 * (1.0f / PI2)) + fba +
            phoff;
        if (o->type == OT_FM3) {
            o->ph_am += r3;
            if (o->ph_am > PI2)
                o->ph_am -= PI2;
            x += d3 * f_sin_turn(o->ph_am * (1.0f / PI2));
        }
        if (fm)
            x += fmd * fm[k];
        u->last2 = u->last;
        y = f_sin_turn(x * (1.0f / PI2));
        u->last = y;
        u->ph += om0 + dom * (float)k;
        if (u->ph > PI2)
            u->ph -= PI2;
        L[k] += y;
        if (stereo)
            R[k] += y;
    }
}

/* ================================================================ S&H noise (simplified) */
SFM_HOT static void run_shnoise(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm,
                        float fmdepth, float *L, float *R)
{
    sfm_uni_t *u = &o->u[0];
    float dp = pitch_dp(pitch + drift * drift_next(u)), corr = f_clamp(q.p[O_P0], -1.0f, 1.0f);
    int k;
    (void)fmdepth;
    for (k = 0; k < BLK; k++) {
        float d = fm ? dp * f_clamp(1.0f + fm[k], 0.1f, 1.9f) : dp;
        u->ph += d;
        if (u->ph >= 1.0f) {
            u->ph -= 1.0f;
            u->last = corr * u->last + (1.0f - f_abs(corr)) * rand11();
        }
        L[k] += u->last;
        if (stereo)
            R[k] += u->last;
    }
}

SFM_HOT void osc_run(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm, float fmdepth,
             float *L, float *R)
{
    switch (o->type) {
    case OT_CLASSIC:
        run_classic(o, q, pitch, drift, stereo, fm, fmdepth, L, R);
        break;
    case OT_MODERN:
        run_modern(o, q, pitch, drift, stereo, fm, fmdepth, L, R);
        break;
    case OT_SINE:
        run_sine(o, q, pitch, drift, stereo, fm, fmdepth, L, R);
        break;
    case OT_FM2:
    case OT_FM3:
        run_fm(o, q, pitch, drift, stereo, fm, fmdepth, L, R);
        break;
    case OT_SHNOISE:
        run_shnoise(o, q, pitch, drift, stereo, fm, fmdepth, L, R);
        break;
    default:
        break;                          /* silent */
    }
}
