/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Surge XT's effects (S4), in float C, one 32-frame block at a time: Delay (sst-effects Delay.h), Reverb 1 (Reverb1.h),
 * Phaser (Phaser.h), Distortion (src/common/dsp/effects/DistortionEffect.cpp), 3-band EQ (ParametricEQ3BandEffect.cpp),
 * Conditioner (ConditionerEffect.cpp) and Chorus (ChorusEffectImpl.h, four voices). Surge XT is Copyright 2018-2024
 * its authors (and 2004-2018 Claes Johanson, Vember Audio), GPL-3.0-or-later.
 *
 * Surge's slots: fx1..fx8 are scene A's inserts 1-2, scene B's 1-2, sends 1-2, globals 1-2; fx9..fx16 the same for 3-4.
 * A scene's inserts run on its output, the sends on the scenes' outputs times their send levels (added back at the
 * return levels), the globals on the sum. Parameters are read from sfm_patch.v in Surge's units at each block.
 *
 * What differs from Surge (PLAN.md): delay lines are 16-bit, read with linear interpolation (Surge: 32-bit float,
 * windowed sinc); no oversampling in the distortion; coefficients are set each block without Surge's smoothing; the
 * delay's tape and BBD line modes play as its clean one; the phaser's LFO plays sine, triangle, saw and square (noise
 * and S&H play as sine). The lines live in an arena shared with the comb filters (sfm_init): each effect gets what its
 * settings need when the patch loads; a reverb gets what is left, and a room larger than that plays smaller. */
#include "sfm_dsp.h"
#include "sfm.h"

#define PI2F 6.28318531f
#define DB60 0.001f                     /* -60 dB */
#define Q16 4096.0f                     /* 16-bit lines: +-8 full scale */
#define Q16_INV (1.0f / 4096.0f)

static inline int16_t q16(float x)
{
    x *= Q16;
    x = f_clamp(x, -32767.0f, 32767.0f);
    return (int16_t)(x + (x < 0.0f ? -0.5f : 0.5f));
}

/* ---------------------------------------------------------------- biquads (Surge's BiquadFilter, stereo) */
typedef struct {
    float b0, b1, b2, a1, a2;
    float z[2][2];
} bq_t;

static float omega(float oct)           /* Surge's calc_omega: octaves from 440 Hz */
{
    return f_clamp(PI2F * 440.0f * f_exp2(oct) * SFM_SR_INV, 0.0001f, 3.1f);
}

/* cos and sin of w: the cosine as 1 - 2 sin^2(w/2), exact enough near 0 (f_cos_turn's 2e-6 would put a 16 Hz
 * filter's poles outside the unit circle) */
static void cs(float w, float *c, float *s)
{
    float h = f_sin_turn(w * (0.5f / PI2F));
    *c = 1.0f - 2.0f * h * h;
    *s = f_sin_turn(w * (1.0f / PI2F));
}

static void bq_set(bq_t *f, float b0, float b1, float b2, float a0, float a1, float a2)
{
    float i = 1.0f / a0;
    f->b0 = b0 * i, f->b1 = b1 * i, f->b2 = b2 * i, f->a1 = a1 * i, f->a2 = a2 * i;
}

static void bq_lp(bq_t *f, float w, float q)
{
    float c, a;
    cs(w, &c, &a);
    a /= 2.0f * q;
    bq_set(f, (1.0f - c) * 0.5f, 1.0f - c, (1.0f - c) * 0.5f, 1.0f + a, -2.0f * c, 1.0f - a);
}

static void bq_hp(bq_t *f, float w, float q)
{
    float c, a;
    cs(w, &c, &a);
    a /= 2.0f * q;
    bq_set(f, (1.0f + c) * 0.5f, -(1.0f + c), (1.0f + c) * 0.5f, 1.0f + a, -2.0f * c, 1.0f - a);
}

static void bq_apf(bq_t *f, float w, float q)
{
    float c, a;
    cs(w, &c, &a);
    a /= 2.0f * q;
    bq_set(f, 1.0f - a, -2.0f * c, 1.0f + a, 1.0f + a, -2.0f * c, 1.0f - a);
}

/* coeff_peakEQ: a bell of bw octaves, gain dB */
static void bq_peak(bq_t *f, float w, float bw, float db)
{
    float A = f_exp2(db * (1.0f / 40.0f) * 3.32192809f), s, c, x, sh, a;
    cs(w, &c, &s);
    x = 0.34657359f * bw * w / f_max(s, 1e-4f);
    sh = 0.5f * (f_exp2(x * 1.44269504f) - f_exp2(-x * 1.44269504f));   /* sinh */
    a = s * sh;
    bq_set(f, 1.0f + a * A, -2.0f * c, 1.0f - a * A, 1.0f + a / A, -2.0f * c, 1.0f - a / A);
}

static inline float bq_tick(bq_t *f, int ch, float x)
{
    float *z = f->z[ch], y = f->b0 * x + z[0];
    z[0] = f->b1 * x - f->a1 * y + z[1];
    z[1] = f->b2 * x - f->a2 * y;
    return y;
}

static void bq_block(bq_t *f, float *L, float *R)
{
    int k;
    for (k = 0; k < BLK; k++) {
        L[k] = bq_tick(f, 0, L[k]);
        R[k] = bq_tick(f, 1, R[k]);
    }
}

/* Surge's width: the side times db_to_linear(width) */
static void width_block(float *L, float *R, float wdb)
{
    float w = f_clamp(db_to_linear(wdb), 0.0f, 4.0f);
    int k;
    for (k = 0; k < BLK; k++) {
        float m = 0.5f * (L[k] + R[k]), s = 0.5f * (L[k] - R[k]) * w;
        L[k] = m + s, R[k] = m - s;
    }
}

static void mix_block(float *dL, float *dR, const float *wL, const float *wR, float mix)
{
    int k;
    mix = f_clamp(mix, 0.0f, 1.0f);
    for (k = 0; k < BLK; k++) {
        dL[k] += (wL[k] - dL[k]) * mix;
        dR[k] += (wR[k] - dR[k]) * mix;
    }
}

/* ---------------------------------------------------------------- the arena */
static uint8_t *ar_base, *ar_at, *ar_end;

static void *ar_take(uint32_t n)
{
    uint8_t *p = ar_at;
    n = (n + 7u) & ~7u;
    if ((uint32_t)(ar_end - ar_at) < n)
        return 0;
    ar_at += n;
    for (uint32_t i = 0; i < n; i++)
        p[i] = 0;
    return p;
}

static uint32_t ar_left(void) { return (uint32_t)(ar_end - ar_at); }

/* ---------------------------------------------------------------- the effects' states */
enum { DLY_TL, DLY_TR, DLY_FB, DLY_XF, DLY_LC, DLY_HC, DLY_MR, DLY_MD, DLY_IN, DLY_RSV, DLY_MIX, DLY_W };
typedef struct {
    int16_t *buf[2];
    int len, wp, dir;
    float tL, tR, lfoval, lfoph;
    bq_t lp, hp;
} delay_t;

#define RTAPS 16
enum { R1_PRE, R1_SHAPE, R1_SIZE, R1_DECAY, R1_DAMP, R1_LC, R1_F1, R1_G1, R1_HC, R1_MIX, R1_W };
typedef struct {
    int16_t *tap[RTAPS], *pre;
    int cap[RTAPS], len[RTAPS], pos[RTAPS], pcap, ppos;
    float out[RTAPS], fb[RTAPS], panL[RTAPS], panR[RTAPS];
    float size, decay;
    int shape;
    bq_t lc, band, hc;
} rev_t;

enum { PH_CENTER, PH_FB, PH_SHARP, PH_RATE, PH_DEPTH, PH_STEREO, PH_MIX, PH_W, PH_STAGES, PH_SPREAD, PH_WAVE, PH_TONE };
#define PH_MAX 16
typedef struct {
    bq_t ap[PH_MAX][2];                 /* (each biquad here runs one channel) */
    bq_t lp, hp;
    float dL, dR, ph;
} phaser_t;

enum { DI_PREG, DI_PREF, DI_PREBW, DI_PREHC, DI_DRIVE, DI_FB, DI_POSTG, DI_POSTF, DI_POSTBW, DI_POSTHC, DI_GAIN,
       DI_MODEL };
typedef struct {
    bq_t pre, prehc, post, posthc;
    float L, R;
} dist_t;

enum { EQ_G1, EQ_F1, EQ_B1, EQ_G2, EQ_F2, EQ_B2, EQ_G3, EQ_F3, EQ_B3, EQ_GAIN, EQ_MIX };
typedef struct {
    bq_t b[3];
} eq_t;

enum { CO_BASS, CO_TREBLE, CO_WIDTH, CO_BAL, CO_THRESH, CO_ATT, CO_REL, CO_GAIN, CO_HPW };
#define LA 128
#define LA_BITS 7
typedef struct {
    bq_t b1, b2, hp;
    float delayed[2][LA], lamax[2 * LA], fl, fl2;
    int pos;
} cond_t;

enum { CH_TIME, CH_RATE, CH_DEPTH, CH_FB, CH_LC, CH_HC, CH_MIX, CH_W };
#define CH_LEN 2048
typedef struct {
    float buf[CH_LEN];
    float ph[4], t[4], panL[4], panR[4];
    int wp;
    bq_t lp, hp;
} chorus_t;

typedef struct {
    int type;
    void *st;
} slot_t;
static slot_t slot[16];
static int sig_types[16], sig_need[16];   /* the layout the arena holds (refx on a change) */

static const float *P(int s) { return sfm_patch.v + G_FX + s * FX_N + FX_P0; }
static uint8_t FL(int s, int i) { return sfm_patch.fl[G_FX + s * FX_N + FX_P0 + i]; }
static int deact(int s, int i) { return (FL(s, i) & PF_DEACT) != 0; }
static int fext(int s, int i) { return (FL(s, i) & PF_EXT) != 0; }


/* ---------------------------------------------------------------- Delay */
static int delay_need(int s)
{
    const float *p = P(s);
    float tl = f_exp2(f_min(p[DLY_TL], 2.0f)), tr = deact(s, DLY_TR) ? tl : f_exp2(f_min(p[DLY_TR], 2.0f));
    float n = f_max(tl, tr) * SFM_SR * 1.25f + 512.0f;
    int k = 4096;
    while (k < (int)n && k < 65536)
        k <<= 1;
    return k;
}

static void *delay_new(int s)
{
    delay_t *d;
    int want = delay_need(s), n;
    uint32_t room = ar_left() > sizeof(delay_t) + 64u ? ar_left() - sizeof(delay_t) - 64u : 0u;
    n = want;
    if ((uint32_t)n * 4u > room)
        n = (int)(room / 4u);
    if (n < 1024)
        return 0;
    d = (delay_t *)ar_take(sizeof *d);
    d->buf[0] = (int16_t *)ar_take((uint32_t)n * 2u);
    d->buf[1] = (int16_t *)ar_take((uint32_t)n * 2u);
    d->len = n;
    d->dir = 1;
    d->tL = d->tR = -1.0f;
    return d;
}

static inline float rd16(const int16_t *b, int len, int wp, float dt)
{
    int i = (int)dt;
    float fr = dt - (float)i;
    int a = wp - i, c = a - 1;
    if (a < 0)
        a += len;
    if (c < 0)
        c += len;
    return ((float)b[a] + ((float)b[c] - (float)b[a]) * fr) * Q16_INV;
}

static void delay_run(int s, delay_t *d, float *L, float *R)
{
    const float *p = P(s);
    float fbp = p[DLY_FB], fb, cf, rate, inc, bL, bR, dtL, dtR, pan, wL[BLK], wR[BLK];
    int neg = 0, k, clip = sfm_patch.dt[G_FX + s * FX_N + FX_P0 + DLY_FB];
    if (fext(s, DLY_FB)) {
        fbp = 2.0f * fbp - 1.0f;
        neg = fbp < 0.0f;
    }
    fb = amp_to_linear(f_abs(fbp));
    cf = amp_to_linear(fext(s, DLY_XF) ? 2.0f * p[DLY_XF] - 1.0f : p[DLY_XF]);
    rate = env_rate(-p[DLY_MR]);
    d->lfoph += rate;
    if (d->lfoph > 0.5f)
        d->lfoph -= 1.0f, d->dir = !d->dir;
    inc = (1e-11f + f_exp2(p[DLY_MD] * (1.0f / 12.0f)) - 1.0f) * (float)BLK;
    d->lfoval = 0.99f * d->lfoval + (d->dir ? inc : -inc);
    bL = SFM_SR * f_exp2(f_min(p[DLY_TL], 4.0f));
    bR = SFM_SR * f_exp2(f_min(deact(s, DLY_TR) ? p[DLY_TL] : p[DLY_TR], 4.0f));
    dtL = f_clamp(bL + d->lfoval, (float)BLK, (float)(d->len - 4));
    dtR = f_clamp(bR - d->lfoval, (float)BLK, (float)(d->len - 4));
    if (d->tL < 0.0f)
        d->tL = dtL, d->tR = dtR;
    bq_lp(&d->lp, omega(p[DLY_HC] * (1.0f / 12.0f)), 0.707f);
    bq_hp(&d->hp, omega(p[DLY_LC] * (1.0f / 12.0f)), 0.707f);
    pan = f_clamp(p[DLY_IN], -1.0f, 1.0f);
    for (k = 0; k < BLK; k++) {
        float tl, tr, iL, iR;
        d->tL += (dtL - d->tL) * (1.0f / (float)BLK);
        d->tR += (dtR - d->tR) * (1.0f / (float)BLK);
        tl = rd16(d->buf[0], d->len, d->wp, d->tL);
        tr = rd16(d->buf[1], d->len, d->wp, d->tR);
        if (neg)
            tl = -tl, tr = -tr;
        switch (clip) {                 /* the feedback's clipping: off, soft, tanh, hard, hard 18 dB */
        case 0: break;
        case 2: tl = f_soft3(tl), tr = f_soft3(tr); break;
        case 3: tl = f_clamp(tl, -1.0f, 1.0f), tr = f_clamp(tr, -1.0f, 1.0f); break;
        case 4: tl = f_clamp(tl, -8.0f, 8.0f), tr = f_clamp(tr, -8.0f, 8.0f); break;
        default: tl = softclip(tl), tr = softclip(tr); break;
        }
        if (!deact(s, DLY_HC))
            tl = bq_tick(&d->lp, 0, tl), tr = bq_tick(&d->lp, 1, tr);
        if (!deact(s, DLY_LC))
            tl = bq_tick(&d->hp, 0, tl), tr = bq_tick(&d->hp, 1, tr);
        iL = L[k], iR = R[k];           /* the input channel (Surge's trixpan) */
        if (pan < 0.0f)
            iL = L[k] + R[k] * -pan, iR = R[k] * (1.0f + pan);
        else
            iR = R[k] + L[k] * pan, iL = L[k] * (1.0f - pan);
        d->wp = d->wp + 1 == d->len ? 0 : d->wp + 1;
        d->buf[0][d->wp] = q16(iL + fb * tl + cf * tr);
        d->buf[1][d->wp] = q16(iR + fb * tr + cf * tl);
        wL[k] = tl, wR[k] = tr;
    }
    width_block(wL, wR, p[DLY_W]);
    mix_block(L, R, wL, wR, p[DLY_MIX]);
}

/* ---------------------------------------------------------------- Reverb 1 */
static const int R1T[4][RTAPS] = {
    {1339934, 962710, 1004427, 1103966, 1198575, 1743348, 1033425, 933313, 949407, 1402754, 1379894, 1225304,
     1135598, 1402107, 956152, 1137737},
    {1265607, 844703, 856159, 1406425, 786608, 1163557, 1091206, 1129434, 1270379, 896997, 1415393, 782808, 868582,
     1234463, 1000336, 968299},
    {1293101, 1334867, 1178781, 1850949, 1663760, 1982922, 1211021, 1824481, 1520266, 1351822, 1102711, 1513696,
     1057618, 1671799, 1406360, 1170468},
    {1833435, 2462309, 2711583, 2219764, 1664194, 2109157, 1626137, 1434473, 2271242, 1621375, 1831218, 2640903,
     1577737, 1871624, 2439164, 1427343}};

static int rev_want(int shape, float size, int t)   /* a tap's length in samples (Surge: delay_time >> 8) */
{
    int n = (int)(2.0f * f_clamp(size, 0.0f, 2.0f) * (float)R1T[shape & 3][t]) >> 8;
    return n < 16 ? 16 : n;
}

static void *rev_new(int s, uint32_t room)
{
    const float *p = P(s);
    rev_t *r;
    int t, shape = (int)p[R1_SHAPE] & 3;
    uint32_t want = 0, pc = 2048u;
    float k;
    if (room > ar_left())
        room = ar_left();
    if (room < sizeof(rev_t) + 4096u)
        return 0;
    room -= sizeof(rev_t) + 64u + pc * 2u + 8u * RTAPS;
    for (t = 0; t < RTAPS; t++)         /* room for the patch's size, a little over (the size moves) */
        want += (uint32_t)rev_want(shape, p[R1_SIZE] * 1.25f, t) * 2u;
    k = want <= room ? 1.25f : 1.25f * (float)room / (float)want;
    r = (rev_t *)ar_take(sizeof *r);
    r->pre = (int16_t *)ar_take(pc * 2u);
    r->pcap = (int)pc;
    for (t = 0; t < RTAPS; t++) {
        float x = (float)t / (float)(RTAPS - 1), xbp = 2.0f * x - 1.0f;
        int n = (int)((float)rev_want(shape, p[R1_SIZE], t) * k);
        r->cap[t] = n < 16 ? 16 : n;
        r->tap[t] = (int16_t *)ar_take((uint32_t)r->cap[t] * 2u);
        r->panL[t] = f_sqrt(0.5f - 0.495f * xbp);
        r->panR[t] = f_sqrt(0.5f + 0.495f * xbp);
    }
    r->size = -1.0f;
    return r;
}

static void rev_run(int s, rev_t *r, float *L, float *R)
{
    const float *p = P(s);
    float wL[BLK], wR[BLK], dv = f_clamp(p[R1_DAMP], 0.01f, 0.99f), dm = 1.0f - dv;
    int k, t, pd, shape = (int)p[R1_SHAPE] & 3;
    if (shape != r->shape || f_abs(p[R1_SIZE] - r->size) > 0.001f || f_abs(p[R1_DECAY] - r->decay) > 0.001f) {
        for (t = 0; t < RTAPS; t++) {   /* the room: tap lengths (no longer than their lines), then the decay */
            int n = rev_want(shape, p[R1_SIZE], t);
            r->len[t] = n < r->cap[t] ? n : r->cap[t];
            if (r->pos[t] >= r->len[t])
                r->pos[t] = 0;
            r->fb[t] = f_pow(DB60, (float)r->len[t] / (SFM_SR * f_exp2(p[R1_DECAY])));
        }
        r->shape = shape, r->size = p[R1_SIZE], r->decay = p[R1_DECAY];
    }
    bq_peak(&r->band, omega(p[R1_F1] * (1.0f / 12.0f)), 2.0f, p[R1_G1]);
    bq_hp(&r->lc, omega(p[R1_LC] * (1.0f / 12.0f)), 0.5f);
    bq_lp(&r->hc, omega(p[R1_HC] * (1.0f / 12.0f)), 0.5f);
    pd = (int)(SFM_SR * f_exp2(p[R1_PRE]));
    pd = pd < 1 ? 1 : pd > r->pcap - 1 ? r->pcap - 1 : pd;
    for (k = 0; k < BLK; k++) {
        float fb = 0.0f, l = 0.0f, rr = 0.0f;
        int rp;
        for (t = 0; t < RTAPS; t++) {
            float nw = (float)r->tap[t][r->pos[t]] * Q16_INV;
            r->out[t] = r->out[t] * dv + nw * dm;
            fb += r->out[t];
        }
        rp = r->ppos - pd;
        if (rp < 0)
            rp += r->pcap;
        fb = fb * (-2.0f / (float)RTAPS) + (float)r->pre[rp] * Q16_INV;
        r->ppos = r->ppos + 1 == r->pcap ? 0 : r->ppos + 1;
        r->pre[r->ppos] = q16(0.5f * (L[k] + R[k]));
        for (t = 0; t < RTAPS; t++) {
            r->tap[t][r->pos[t]] = q16(r->fb[t] * (fb + r->out[t]));
            r->pos[t] = r->pos[t] + 1 >= r->len[t] ? 0 : r->pos[t] + 1;
            l += r->out[t] * r->panL[t];
            rr += r->out[t] * r->panR[t];
        }
        wL[k] = l, wR[k] = rr;
    }
    if (!deact(s, R1_LC))
        bq_block(&r->lc, wL, wR);
    bq_block(&r->band, wL, wR);
    if (!deact(s, R1_HC))
        bq_block(&r->hc, wL, wR);
    width_block(wL, wR, p[R1_W]);
    mix_block(L, R, wL, wR, p[R1_MIX]);
}

/* ---------------------------------------------------------------- Phaser */
static float ph_wave(int w, float ph)   /* 0 sine, 1 triangle, 2 saw, 3 ramp, 4 square (noise, S&H: sine) */
{
    ph -= f_floor(ph);
    switch (w) {
    case 1: return 1.0f - 4.0f * f_abs(ph - 0.5f);
    case 2: return 1.0f - 2.0f * ph;
    case 3: return 2.0f * ph - 1.0f;
    case 4: return ph < 0.5f ? 1.0f : -1.0f;
    default: return f_sin_turn(ph);
    }
}

static void phaser_run(int s, phaser_t *f, float *L, float *R)
{
    static const float lfq[4] = {1.5f / 12.0f, 19.5f / 12.0f, 35.0f / 12.0f, 50.0f / 12.0f};
    static const float lsp[4] = {2.0f, 1.5f, 1.0f, 0.5f};
    const float *p = P(s);
    int n = (int)p[PH_STAGES], i, k, legacy = n < 2, wave = (int)p[PH_WAVE];
    float depth = f_clamp(p[PH_DEPTH], 0.0f, 2.0f), st = f_clamp(p[PH_STEREO], 0.0f, 1.0f), lv[2], fb, q;
    float wL[BLK], wR[BLK];
    if (legacy)
        n = 2;
    if (n > PH_MAX)
        n = PH_MAX;
    if (deact(s, PH_RATE))
        f->ph = (p[PH_RATE] + 7.0f) * (1.0f / 16.0f);
    else
        f->ph += env_rate(-p[PH_RATE]);
    f->ph -= f_floor(f->ph);
    lv[0] = depth * ph_wave(wave, f->ph);
    lv[1] = depth * ph_wave(wave, f->ph + 0.5f * st);
    q = 1.0f + 0.8f * p[PH_SHARP];
    for (i = 0; i < n; i++) {
        int c;
        for (c = 0; c < 2; c++) {
            float o = legacy ? 2.0f * p[PH_CENTER] + lfq[i] + lsp[i] * lv[c]
                             : 2.0f * p[PH_CENTER] + p[PH_SPREAD] * f_exp2((float)(i + 1) * 2.0f / (float)n) +
                                   2.0f / (float)(i + 1) * lv[c];
            bq_apf(&f->ap[i][c], omega(o), q);
        }
    }
    fb = 0.95f * p[PH_FB];
    for (k = 0; k < BLK; k++) {
        f->dL = f_clamp(L[k] + f->dL * fb, -32.0f, 32.0f);
        f->dR = f_clamp(R[k] + f->dR * fb, -32.0f, 32.0f);
        for (i = 0; i < n; i++) {
            f->dL = bq_tick(&f->ap[i][0], 0, f->dL);
            f->dR = bq_tick(&f->ap[i][1], 0, f->dR);
        }
        wL[k] = f->dL, wR[k] = f->dR;
    }
    if (!deact(s, PH_TONE) && !legacy) {
        float tone = f_clamp(p[PH_TONE], -1.0f, 1.0f), hpc = -33.0f, lpc = 67.0f;
        if (tone > 0.0f)
            hpc = tone * (67.0f + 33.0f) - 33.0f;
        else
            lpc = -tone * (-12.0f - 67.0f) + 67.0f;
        bq_lp(&f->lp, omega(lpc / 12.0f - 2.0f), 0.707f);
        bq_hp(&f->hp, omega(hpc / 12.0f - 2.0f), 0.707f);
        bq_block(&f->lp, wL, wR);
        bq_block(&f->hp, wL, wR);
    }
    width_block(wL, wR, p[PH_W]);
    mix_block(L, R, wL, wR, p[PH_MIX]);
}

/* ---------------------------------------------------------------- Distortion */
static void dist_run(int s, dist_t *d, float *L, float *R)
{
    const float *p = P(s);
    float drive = db_to_linear(fext(s, DI_DRIVE) ? p[DI_DRIVE] * 2.0f : p[DI_DRIVE]), fb = p[DI_FB];
    float out = db_to_linear(p[DI_GAIN]);
    int k, ws = (int)p[DI_MODEL] + 1;   /* the FX models start at Surge's soft shaper */
    if (ws < 1 || ws > 5)
        ws = 1;
    bq_peak(&d->pre, omega(p[DI_PREF] * (1.0f / 12.0f)), p[DI_PREBW], p[DI_PREG]);
    bq_lp(&d->prehc, omega(p[DI_PREHC] * (1.0f / 12.0f)), 0.707f);
    bq_peak(&d->post, omega(p[DI_POSTF] * (1.0f / 12.0f)), p[DI_POSTBW], p[DI_POSTG]);
    bq_lp(&d->posthc, omega(p[DI_POSTHC] * (1.0f / 12.0f)), 0.707f);
    bq_block(&d->pre, L, R);
    for (k = 0; k < BLK; k++) {
        float l = L[k] * drive + fb * d->L, r = R[k] * drive + fb * d->R;
        if (!deact(s, DI_PREHC))
            l = bq_tick(&d->prehc, 0, l), r = bq_tick(&d->prehc, 1, r);
        d->L = ws_tick(ws, l, 1.0f);
        d->R = ws_tick(ws, r, 1.0f);
        l = d->L, r = d->R;
        if (!deact(s, DI_POSTHC))
            l = bq_tick(&d->posthc, 0, l), r = bq_tick(&d->posthc, 1, r);
        L[k] = l, R[k] = r;
    }
    bq_block(&d->post, L, R);
    for (k = 0; k < BLK; k++)
        L[k] *= out, R[k] *= out;
}

/* ---------------------------------------------------------------- 3-band EQ */
static void eq_run(int s, eq_t *e, float *L, float *R)
{
    const float *p = P(s);
    float wL[BLK], wR[BLK], g = db_to_linear(p[EQ_GAIN]);
    int b, k;
    for (k = 0; k < BLK; k++)
        wL[k] = L[k], wR[k] = R[k];
    for (b = 0; b < 3; b++)
        if (!deact(s, b * 3)) {
            bq_peak(&e->b[b], omega(p[b * 3 + 1] * (1.0f / 12.0f)), p[b * 3 + 2], p[b * 3]);
            bq_block(&e->b[b], wL, wR);
        }
    for (k = 0; k < BLK; k++)
        wL[k] *= g, wR[k] *= g;
    mix_block(L, R, wL, wR, p[EQ_MIX]);
}

/* ---------------------------------------------------------------- Conditioner */
static void cond_run(int s, cond_t *c, float *L, float *R)
{
    const float *p = P(s);
    float am = 1.0f + 0.9f * p[CO_ATT], rm = 1.0f + 0.9f * p[CO_REL], att = 0.001f * am * am, rel = 0.0001f * rm * rm;
    float pre = db_to_linear(-p[CO_THRESH]), gL, gR, w = f_clamp(p[CO_WIDTH], -1.0f, 1.0f), post;
    int k;
    gL = pre * 0.5f * f_clamp(1.0f - p[CO_BAL], -1.0f, 1.0f) * 2.0f;
    gR = pre * 0.5f * f_clamp(1.0f + p[CO_BAL], -1.0f, 1.0f) * 2.0f;
    post = db_to_linear(p[CO_GAIN]);
    if (!deact(s, CO_BASS)) {
        bq_peak(&c->b1, omega(-2.5f), 2.0f, p[CO_BASS]);
        bq_block(&c->b1, L, R);
    }
    if (!deact(s, CO_TREBLE)) {
        bq_peak(&c->b2, omega(4.75f), 2.0f, p[CO_TREBLE]);
        bq_block(&c->b2, L, R);
    }
    bq_hp(&c->hp, omega(p[CO_HPW] * (1.0f / 12.0f)), 0.707f);
    for (k = 0; k < BLK; k++) {
        float m = 0.5f * (L[k] + R[k]), sd = 0.5f * (L[k] - R[k]), dl, dr, la, gain;
        int i, of = 0;
        if (!deact(s, CO_HPW))
            sd = bq_tick(&c->hp, 0, sd);
        sd *= w;
        L[k] = (m + sd) * gL, R[k] = (m - sd) * gR;
        dl = c->delayed[0][c->pos], dr = c->delayed[1][c->pos];
        la = f_max(1.0f, f_sqrt(2.0f * c->lamax[LA - 2]));
        c->fl = (1.0f - att) * c->fl + att * la;
        c->fl2 = (1.0f - rel) * c->fl2 + rel * c->fl;
        if (c->fl > c->fl2)
            c->fl2 = c->fl;
        gain = 1.0f / f_max(c->fl2, 1e-6f);
        c->delayed[0][c->pos] = L[k], c->delayed[1][c->pos] = R[k];
        c->lamax[c->pos] = f_max(f_abs(L[k]), f_abs(R[k]));
        c->lamax[c->pos] *= c->lamax[c->pos];
        for (i = 0; i < LA_BITS; i++) { /* the window's maximum, as Surge's tree */
            int nx = of + (LA >> i);
            c->lamax[nx + (c->pos >> (i + 1))] = f_max(c->lamax[of + (c->pos >> i)], c->lamax[of + ((c->pos >> i) ^ 1)]);
            of = nx;
        }
        L[k] = gain * dl * post, R[k] = gain * dr * post;
        c->pos = (c->pos + 1) & (LA - 1);
    }
}

/* ---------------------------------------------------------------- Chorus (4 voices) */
static void chorus_init(chorus_t *c)
{
    int i;
    for (i = 0; i < 4; i++) {
        float x = (float)i / 3.0f;
        c->ph[i] = x;
        x = 2.0f * x - 1.0f;
        c->panL[i] = f_sqrt(0.5f - 0.5f * x) * 0.5f;   /* (Surge's gainscale for four voices) */
        c->panR[i] = f_sqrt(0.5f + 0.5f * x) * 0.5f;
        c->t[i] = -1.0f;
    }
}

static void chorus_run(int s, chorus_t *c, float *L, float *R)
{
    const float *p = P(s);
    float fb = 0.5f * amp_to_linear(p[CH_FB]), rate = env_rate(-p[CH_RATE]), tm = f_exp2(p[CH_TIME]);
    float wL[BLK], wR[BLK], target[4];
    int i, k;
    for (i = 0; i < 4; i++) {
        float lo;
        c->ph[i] += rate;
        if (c->ph[i] > 1.0f)
            c->ph[i] -= 1.0f;
        lo = (2.0f * f_abs(2.0f * c->ph[i] - 1.0f) - 1.0f) * p[CH_DEPTH];
        target[i] = f_clamp(SFM_SR * tm * (1.0f + lo), (float)BLK, (float)(CH_LEN - 4));
        if (c->t[i] < 0.0f)
            c->t[i] = target[i];
    }
    bq_hp(&c->hp, omega(p[CH_LC] * (1.0f / 12.0f)), 0.707f);
    bq_lp(&c->lp, omega(p[CH_HC] * (1.0f / 12.0f)), 0.707f);
    for (k = 0; k < BLK; k++) {
        float l = 0.0f, r = 0.0f;
        for (i = 0; i < 4; i++) {
            float dt, fr, v;
            int a, b;
            c->t[i] += (target[i] - c->t[i]) * (1.0f / (float)BLK);
            dt = c->t[i];
            a = c->wp - (int)dt;
            fr = dt - (float)(int)dt;
            if (a < 0)
                a += CH_LEN;
            b = a - 1 < 0 ? CH_LEN - 1 : a - 1;
            v = c->buf[a] + (c->buf[b] - c->buf[a]) * fr;
            l += v * c->panL[i], r += v * c->panR[i];
        }
        wL[k] = l, wR[k] = r;
    }
    if (!deact(s, CH_HC))
        bq_block(&c->lp, wL, wR);
    if (!deact(s, CH_LC))
        bq_block(&c->hp, wL, wR);
    for (k = 0; k < BLK; k++) {
        c->wp = c->wp + 1 == CH_LEN ? 0 : c->wp + 1;
        c->buf[c->wp] = f_clamp((wL[k] + wR[k]) * fb, -1.0f, 1.0f) + L[k] + R[k];
    }
    width_block(wL, wR, p[CH_W]);
    mix_block(L, R, wL, wR, p[CH_MIX]);
}

/* ---------------------------------------------------------------- slots and routing */
static int slot_on(int s)
{
    int t = (int)sfm_patch.v[G_FX + s * FX_N + FX_TYPE], by = (int)sfm_patch.v[G_FX_BYPASS], kind = s & 7;
    if (!sfm_fx_played(t) || ((int)sfm_patch.v[G_FX_DISABLE] >> s & 1))
        return 0;
    if (by == 3)                        /* Surge's FX bypass: all, no sends, scene inserts only, none */
        return 0;
    if (by == 1 && (kind == 4 || kind == 5))
        return 0;
    if (by == 2 && kind >= 4)
        return 0;
    return t;
}

static void *fx_new(int s, int t)
{
    void *st = 0;
    switch (t) {
    case 1: st = delay_new(s); break;
    case 3: st = ar_take(sizeof(phaser_t)); break;
    case 5: st = ar_take(sizeof(dist_t)); break;
    case 6: st = ar_take(sizeof(eq_t)); break;
    case 8: st = ar_take(sizeof(cond_t)); break;
    case 9:
        st = ar_take(sizeof(chorus_t));
        if (st)
            chorus_init((chorus_t *)st);
        break;
    default: break;
    }
    return st;
}

void fx_arena(void *base, uint32_t bytes)
{
    ar_base = ar_at = (uint8_t *)base;
    ar_end = ar_base + (base ? bytes : 0u);
    for (int s = 0; s < 16; s++)
        sig_types[s] = -1, slot[s].type = 0, slot[s].st = 0;
}

/* The arena's layout for the patch (the render, at a load or an edit): kept while the effects, their order and the
 * delays' lengths stay; else built again (the lines start silent). comb: bytes for the comb filters first, given to
 * *comb (0 when they do not fit). Returns 1 when built again. */
int fx_layout(int force, uint32_t comb_bytes, void **comb)
{
    int s, same = !force, nrev = 0;
    int t[16], need[16];
    for (s = 0; s < 16; s++) {
        t[s] = slot_on(s);
        need[s] = t[s] == 1 ? delay_need(s) : 0;
        if (t[s] != sig_types[s] || need[s] > sig_need[s])
            same = 0;
        nrev += t[s] == 2;
    }
    if (same)
        return 0;
    ar_at = ar_base;
    *comb = comb_bytes ? ar_take(comb_bytes) : 0;
    for (s = 0; s < 16; s++) {          /* the small ones and the delays first, the reverbs share what is left */
        sig_types[s] = t[s], sig_need[s] = need[s];
        slot[s].type = 0, slot[s].st = 0;
        if (t[s] && t[s] != 2) {
            slot[s].st = fx_new(s, t[s]);
            slot[s].type = slot[s].st ? t[s] : 0;
        }
    }
    for (s = 0; s < 16; s++)
        if (t[s] == 2) {
            slot[s].st = rev_new(s, ar_left() / (uint32_t)nrev--);
            slot[s].type = slot[s].st ? 2 : 0;
        }
    return 1;
}

static void fx_run(int s, float *L, float *R)
{
    switch (slot[s].type) {
    case 1: delay_run(s, (delay_t *)slot[s].st, L, R); break;
    case 2: rev_run(s, (rev_t *)slot[s].st, L, R); break;
    case 3: phaser_run(s, (phaser_t *)slot[s].st, L, R); break;
    case 5: dist_run(s, (dist_t *)slot[s].st, L, R); break;
    case 6: eq_run(s, (eq_t *)slot[s].st, L, R); break;
    case 8: cond_run(s, (cond_t *)slot[s].st, L, R); break;
    case 9: chorus_run(s, (chorus_t *)slot[s].st, L, R); break;
    default: break;
    }
}

int fx_any(void)
{
    for (int s = 0; s < 16; s++)
        if (slot[s].type)
            return 1;
    return 0;
}

/* a block: the scenes' outputs (sc[scene][channel]) through their inserts, the sends and the globals into L, R */
void fx_block(float sc[2][2][BLK], const float *send_a, const float *send_b, float *L, float *R)
{
    static const int ins[2][4] = {{0, 1, 8, 9}, {2, 3, 10, 11}};
    static const int snd[4] = {4, 5, 12, 13}, glb[4] = {6, 7, 14, 15};
    float sL[BLK], sR[BLK];
    int i, k, n;
    for (n = 0; n < 2; n++)
        for (i = 0; i < 4; i++)
            if (slot[ins[n][i]].type)
                fx_run(ins[n][i], sc[n][0], sc[n][1]);
    for (k = 0; k < BLK; k++)
        L[k] = sc[0][0][k] + sc[1][0][k], R[k] = sc[0][1][k] + sc[1][1][k];
    for (i = 0; i < 4; i++) {
        float a, b, ret;
        if (!slot[snd[i]].type)
            continue;
        a = amp_to_linear(send_a[i]), b = amp_to_linear(send_b[i]);
        ret = amp_to_linear(sfm_patch.v[G_VOLUME_FX1 + i]);
        for (k = 0; k < BLK; k++)
            sL[k] = sc[0][0][k] * a + sc[1][0][k] * b, sR[k] = sc[0][1][k] * a + sc[1][1][k] * b;
        fx_run(snd[i], sL, sR);
        for (k = 0; k < BLK; k++)
            L[k] += sL[k] * ret, R[k] += sR[k] * ret;
    }
    for (i = 0; i < 4; i++)
        if (slot[glb[i]].type)
            fx_run(glb[i], L, R);
}
