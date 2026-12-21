/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Surge XT's effects (S4), in float C, one 32-frame block at a time: Delay (sst-effects Delay.h), Reverb 1 (Reverb1.h),
 * Phaser (Phaser.h), Distortion (src/common/dsp/effects/DistortionEffect.cpp), 3-band EQ (ParametricEQ3BandEffect.cpp),
 * Conditioner (ConditionerEffect.cpp), Chorus (ChorusEffectImpl.h, four voices), Rotary (RotarySpeaker.h), Frequency
 * shifter (FrequencyShifterEffect.cpp), Reverb 2 (Reverb2.h), Flanger (Flanger.h), Ring modulator
 * (RingModulatorEffect.cpp), Graphic EQ (GraphicEQ11BandEffect.cpp), Waveshaper (WaveShaperEffect.cpp) and MS tool
 * (MSToolEffect.cpp). Surge XT is Copyright 2018-2024 its authors (and 2004-2018 Claes Johanson, Vember Audio),
 * GPL-3.0-or-later.
 *
 * Surge's slots: fx1..fx8 are scene A's inserts 1-2, scene B's 1-2, sends 1-2, globals 1-2; fx9..fx16 the same for 3-4.
 * A scene's inserts run on its output, the sends on the scenes' outputs times their send levels (added back at the
 * return levels), the globals on the sum. Parameters are read from sfm_patch.v in Surge's units at each block.
 *
 * What differs from Surge (PLAN.md): delay lines are 16-bit, read with linear interpolation (Surge: 32-bit float,
 * windowed sinc); no oversampling in the distortion, ring modulator and waveshaper; coefficients are set each block
 * without Surge's smoothing; the delay's tape and BBD line modes play as its clean one; the phaser's LFO plays sine,
 * triangle, saw and square (noise and S&H play as sine); the ring modulator plays four unison voices at most (Surge:
 * 16); the rotary's and waveshaper's newer shapes play as soft; reverb 2's pre-delay stops at 93 ms; reverb 1 runs at half
 * the rate. The lines live in
 * an arena shared with the comb filters (sfm_init): each effect gets what its settings need when the patch loads; the
 * reverbs share what is left, and a room larger than that plays smaller. */
#include "sfm_dsp.h"
#include "sfm.h"
#include "sfm_aw.h"

#define PI2F 6.28318531f
#define DB60 0.001f                     /* -60 dB */
#define Q16 4096.0f                     /* 16-bit lines: +-8 full scale */
#define Q16_INV (1.0f / 4096.0f)
static uint32_t (*fx_clock)(void);    /* (fx_run's timing: sfm_fx_ticks) */
static volatile uint32_t fx_pk[16];

static inline int16_t q16(float x)
{
    x *= Q16;
    x = f_clamp(x, -32767.0f, 32767.0f);
    return (int16_t)(x + (x < 0.0f ? -0.5f : 0.5f));
}

/* for a line fed back on itself: to the nearest, but toward zero in its last two steps. Rounded to the nearest all
 * the way, a long decay's last step goes round for ever (a limit cycle: reverb 1 at 64 s held at -74 dB); toward zero
 * all the way, the tail's last 30 dB are cut short. */
static inline int16_t q16z(float x)
{
    x *= Q16;
    x = f_clamp(x, -32767.0f, 32767.0f);
    if (x > -2.0f && x < 2.0f)
        return (int16_t)x;
    return (int16_t)(x + (x < 0.0f ? -0.5f : 0.5f));
}

/* ---------------------------------------------------------------- biquads (Surge's BiquadFilter, stereo) */
typedef struct {
    float b0, b1, b2, a1, a2;
    float z[2][2];
    float mw, mq, mg;                   /* what its coefficients were made from (mk: the kind; 0 none yet): the same */
    int mk;                             /* again, and they are kept (the designs cost more than the filter) */
} bq_t;

static int bq_same(bq_t *f, int kind, float w, float q, float g)
{
    if (f->mk == kind && f->mw == w && f->mq == q && f->mg == g)
        return 1;
    f->mk = kind, f->mw = w, f->mq = q, f->mg = g;
    return 0;
}

static float omega(float oct)           /* Surge's calc_omega: octaves from 440 Hz */
{
    return f_clamp(PI2F * 440.0f * f_exp2(oct) * SFM_SR_INV, 0.0001f, 3.1f);
}

static float omega_p(float oct)         /* the same for a bell, which may lie past half the rate */
{
    return f_max(PI2F * 440.0f * f_exp2(oct) * SFM_SR_INV, 0.0001f);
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
    if (bq_same(f, 1, w, q, 0.0f))
        return;
    cs(w, &c, &a);
    a /= 2.0f * q;
    bq_set(f, (1.0f - c) * 0.5f, 1.0f - c, (1.0f - c) * 0.5f, 1.0f + a, -2.0f * c, 1.0f - a);
}

static void bq_hp(bq_t *f, float w, float q)
{
    float c, a;
    if (bq_same(f, 2, w, q, 0.0f))
        return;
    cs(w, &c, &a);
    a /= 2.0f * q;
    bq_set(f, (1.0f + c) * 0.5f, -(1.0f + c), (1.0f + c) * 0.5f, 1.0f + a, -2.0f * c, 1.0f - a);
}

static void bq_apf(bq_t *f, float w, float q)
{
    float c, a;
    if (bq_same(f, 3, w, q, 0.0f))
        return;
    cs(w, &c, &a);
    a /= 2.0f * q;
    bq_set(f, 1.0f - a, -2.0f * c, 1.0f + a, 1.0f + a, -2.0f * c, 1.0f - a);
}

static float atan_pos(float x)          /* atan of x >= 0 (2e-6) */
{
    float y = 0.0f, z;
    if (x > 2.41421356f)
        y = 1.57079633f, x = -1.0f / x;
    else if (x > 0.41421356f)
        y = 0.78539816f, x = (x - 1.0f) / (x + 1.0f);
    z = x * x;
    return y + (((8.05374449538e-2f * z - 1.38776856032e-1f) * z + 1.99777106478e-1f) * z - 3.33329491539e-1f) * z * x + x;
}

static float tan_half(float w)          /* tan(w / 2) for w in 0..pi */
{
    float a = w > 1.57079633f ? 3.14159265f - w : w, t = f_sin_turn(a * (0.5f / PI2F));
    t = f_max(t / f_sqrt(1.0f - t * t), 1e-7f);
    return a == w ? t : 1.0f / t;       /* (past the middle as 1 / tan of the rest: exact near pi) */
}

/* coeff_peakEQ: a bell at w (from omega_p) of bw octaves, gain dB: Orfanidis's design (sst-filters BiquadFilter.h
 * coeff_orfanidisEQ), whose gain at the top of the range is the analog bell's, where the usual one's is squeezed to
 * 0 dB: a bell at 15 kHz is several dB off without it. G the gain, H the gain at the bell's width, 1 far away. */
SFM_COLD static void bq_peak(bq_t *f, float w, float bw, float db)
{
    const float PI1 = 0.5f * PI2F;
    float G, H, Dww, F, G00, F00, G1, G01, G11, F01, F11, W2, t, lo, up, DW, C, D, A, B, x, q, r;
    if (bq_same(f, 4, w, bw, db))
        return;
    G = db_to_linear(db), H = db_to_linear(0.5f * db);
    if (f_abs(G - 1.0f) <= 1e-5f) {
        bq_set(f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
        return;
    }
    x = 0.34657359f * f_max(bw, 0.0001f);
    Dww = w * (f_exp2(x * 1.44269504f) - f_exp2(-x * 1.44269504f));
    F = f_abs(G * G - H * H), G00 = f_abs(G * G - 1.0f), F00 = f_abs(H * H - 1.0f);
    q = w * w - PI1 * PI1, q *= q;
    r = F00 * PI1 * PI1 * Dww * Dww / F;
    G1 = f_sqrt((q + G * G * r) / (q + r));   /* the bell's gain at half the rate */
    if (w > PI1) {
        G = G1 * 0.9999f;
        w = PI1 - 0.002f;             /* (Surge: 0.00001, past what floats tell apart) */
        G00 = f_abs(G * G - 1.0f);
    }
    G01 = f_abs(G * G - G1), G11 = f_abs(G * G - G1 * G1);
    F01 = f_abs(H * H - G1), F11 = f_max(f_abs(H * H - G1 * G1), 1e-9f);
    t = tan_half(w);
    r = f_sqrt(F00 / F11);
    W2 = f_sqrt(G11 / f_max(G00, 1e-9f)) * t * t;
    lo = w * f_exp2(-0.5f * f_max(bw, 0.0001f));
    up = 2.0f * atan_pos(r * W2 / tan_half(lo));
    DW = (1.0f + r * W2) * tan_half(f_abs(up - lo));
    C = F11 * DW * DW - 2.0f * W2 * (F01 - f_sqrt(F00 * F11));
    D = 2.0f * W2 * (G01 - f_sqrt(G00 * G11));
    A = f_sqrt(f_max(C + D, 0.0f) / F);
    B = f_sqrt(f_max(G * G * C + H * H * D, 0.0f) / F);
    bq_set(f, G1 + W2 + B, -2.0f * (G1 - W2), G1 - B + W2, 1.0f + W2 + A, -2.0f * (1.0f - W2), 1.0f + W2 - A);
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
#define RHB (BLK / 2)                   /* reverb 1 runs at half the rate: a block is 16 of its samples */
typedef struct {
    int16_t *tap[RTAPS], *pre;          /* the lines and the pre-delay, at half the rate */
    int cap[RTAPS], wp[RTAPS], len[RTAPS], nlen[RTAPS], pcap, ppos;
    int xf;                             /* a new size: each tap read at len and at nlen, faded across over REV_XF */
    float out[RTAPS], fb[RTAPS], panL[RTAPS], panR[RTAPS];
    float lvl;                          /* rev_level */
    float size, decay, duck;            /* duck: the wet level around a change of shape (out, cleared, back in) */
    int shape, fresh, ducking;
    float dh[30], uh[2][15];            /* the half-band filters' past: the input (full rate), the output (half) */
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

/* The effects' modulation (modulation_global): a slot with a route plays a copy of its values, made each block before
 * the effects run (fx_mod_begin, then fx_mod_add for each route), as do the sends' returns. Room for FM_N slots. */
#define FM_N 8
static float fm_v[FM_N][FX_N - 1], fm_ret[4];
static int8_t fm_ix[16] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
static int fm_n;

SFM_COLD void fx_mod_clear(void)
{
    int s;
    for (s = 0; s < 16; s++)
        fm_ix[s] = -1;
    fm_n = 0;
}

SFM_COLD int fx_mod_target(int dst)              /* a route to the global dst: 1 when it is played */
{
    int s = (dst - G_FX) / FX_N;
    if (dst >= G_VOLUME_FX1 && dst < G_VOLUME_FX1 + 4)
        return 1;
    if (dst < G_FX || s > 15 || (dst - G_FX) % FX_N < FX_P0)
        return 0;
    if (fm_ix[s] < 0 && fm_n < FM_N)
        fm_ix[s] = (int8_t)fm_n++;
    return fm_ix[s] >= 0;
}

static const float *P0(int s) { return sfm_patch.v + G_FX + s * FX_N + FX_P0; }   /* as set: what a layout goes by */
static const float *P(int s) { return fm_ix[s] >= 0 ? fm_v[fm_ix[s]] : P0(s); }   /* as played */

void fx_mod_begin(void)
{
    int s, i;
    for (s = 0; fm_n && s < 16; s++)
        for (i = 0; fm_ix[s] >= 0 && i < FX_N - 1; i++)
            fm_v[fm_ix[s]][i] = P0(s)[i];
    for (i = 0; i < 4; i++)
        fm_ret[i] = sfm_patch.v[G_VOLUME_FX1 + i];
}

void fx_mod_add(int dst, float x)
{
    if (dst < G_FX)
        fm_ret[dst - G_VOLUME_FX1] += x;
    else
        fm_v[fm_ix[(dst - G_FX) / FX_N]][(dst - G_FX) % FX_N - FX_P0] += x;
}

static uint8_t FL(int s, int i) { return sfm_patch.fl[G_FX + s * FX_N + FX_P0 + i]; }
static int deact(int s, int i) { return (FL(s, i) & PF_DEACT) != 0; }
static int fext(int s, int i) { return (FL(s, i) & PF_EXT) != 0; }
/* a tempo-synced time's line, sized at the load: room for tempos down to 60 BPM (twice the time at 120; slower, it is
 * cut at the line's end), in log2 seconds */
static float ts_room(int s, int i) { return (FL(s, i) & PF_TSYNC) ? 1.0f : 0.0f; }

/* The samples of a line for t seconds, over times that for its modulation. */
static int line_len(float t, float over)
{
    return (int)f_min(f_max(t * SFM_SR * over + 512.0f, 4096.0f), 65536.0f);
}
static int line_need(float t)           /* the same as a power of two: room to turn the time up in */
{
    int n = line_len(t, 1.25f), k = 4096;
    while (k < n)
        k <<= 1;
    return k;
}

/* ---------------------------------------------------------------- Delay */
SFM_COLD static float delay_secs(int s, int slow)   /* its longer side in seconds, at the tempo now or (slow) at 60 */
{
    const float *p = P0(s);
    int r = deact(s, DLY_TR) ? DLY_TL : DLY_TR;
    float tl = f_exp2(f_min(p[DLY_TL], 2.0f)), tr = f_exp2(f_min(p[r], 2.0f));
    return slow ? f_max(tl * f_exp2(ts_room(s, DLY_TL)), tr * f_exp2(ts_room(s, r)))
                : f_max(tl * ts_time(FL(s, DLY_TL)), tr * ts_time(FL(s, r)));
}

SFM_COLD static void *delay_new(int n)            /* (n samples a side) */
{
    delay_t *d;
    uint32_t room = ar_left() > sizeof(delay_t) + 64u ? ar_left() - sizeof(delay_t) - 64u : 0u;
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
    rate = env_rate(-p[DLY_MR]) * ts_rate(FL(s, DLY_MR));   /* (temposync: Delay.h) */
    d->lfoph += rate;
    if (d->lfoph > 0.5f)
        d->lfoph -= 1.0f, d->dir = !d->dir;
    inc = (1e-11f + f_exp2(p[DLY_MD] * (1.0f / 12.0f)) - 1.0f) * (float)BLK;
    d->lfoval = 0.99f * d->lfoval + (d->dir ? inc : -inc);
    bL = SFM_SR * ts_time(FL(s, DLY_TL)) * f_exp2(f_min(p[DLY_TL], 4.0f));
    bR = deact(s, DLY_TR) ? bL : SFM_SR * ts_time(FL(s, DLY_TR)) * f_exp2(f_min(p[DLY_TR], 4.0f));
    /* a time its line is too short for (fx_layout): halved, so that a synced one stays on the beat and the LFO still
     * moves it. (Cut at the line's length it stood still, and a long feedback rang on one note, 18 dB up.) */
    pan = f_max((float)d->len - 4.0f - 100.0f * inc, 0.5f * (float)d->len);
    while (bL > pan)
        bL *= 0.5f;
    while (bR > pan)
        bR *= 0.5f;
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

/* a tap's length in samples at half the rate (Surge: delay_time >> 8, at the full rate) */
static int rev_want(int shape, float size, int t)
{
    int n = ((int)(2.0f * f_clamp(size, 0.0f, 2.0f) * (float)R1T[shape & 3][t]) >> 8) / 2;
    return n < RHB ? RHB : n;
}

SFM_COLD static uint32_t rev_full(int s, float k)   /* its memory at k of the patch's size, not under rev_new's least */
{
    const float *p = P0(s);
    uint32_t w = 0;
    int t;
    for (t = 0; t < RTAPS; t++)
        w += (uint32_t)rev_want((int)p[R1_SHAPE] & 3, p[R1_SIZE], t) * 2u;
    return (uint32_t)f_max((float)w * k, 8192.0f) + (uint32_t)sizeof(rev_t) + 2048u * 2u + 256u + 8u * RTAPS;
}

SFM_COLD static void *rev_new(int s, uint32_t room)
{
    const float *p = P0(s);
    rev_t *r;
    int t, shape = (int)p[R1_SHAPE] & 3;
    uint32_t want = 0, pc = 2048u;
    float k;
    if (room > ar_left())
        room = ar_left();
    if (room < sizeof(rev_t) + pc * 2u + 8192u)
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
        r->cap[t] = n < RHB + 1 ? RHB + 1 : n;
        r->tap[t] = (int16_t *)ar_take((uint32_t)r->cap[t] * 2u);
        r->panL[t] = f_sqrt(0.5f - 0.495f * xbp);
        r->panR[t] = f_sqrt(0.5f + 0.495f * xbp);
    }
    r->size = -1.0f;
    r->fresh = 1;
    r->duck = 1.0f;
    return r;
}

#define REV_DECAY_MAX 6.0f              /* the decay's longest: 64 s, as Surge's (reverb 1's lines: q16z) */
#define REV_DUCK (1.0f / (2.0f * (float)BLK))   /* a change of shape: the wet out over 4 blocks, then in over 4 */
#define REV_XF (4 * BLK)                /* a change of size: each tap's old length to its new one over 6 ms */

static int rev_len(const rev_t *r, int shape, float size, int t)
{
    int n = rev_want(shape, size, t);
    return n < r->cap[t] - 1 ? n : r->cap[t] - 1;
}

/* The 2x half-band filter (31 taps, Kaiser 8: flat to 8 kHz, -83 dB past 16 kHz): its centre and odd taps */
#define HB_C 0.499983414f
static const float HB[8] = {3.130455274e-01f, -9.122480814e-02f, 4.153670466e-02f, -1.922763793e-02f,
                            8.020324010e-03f, -2.734441417e-03f, 6.422540256e-04f, -4.962987862e-05f};

/* 32 samples to 16: in (+ the last 30 kept in h) */
static void hb_down(float *h, const float *in, float *out)
{
    float b[30 + BLK];
    int m, k;
    for (k = 0; k < 30; k++)
        b[k] = h[k];
    for (k = 0; k < BLK; k++)
        b[30 + k] = in[k];
    for (m = 0; m < RHB; m++) {
        const float *c = b + 16 + 2 * m;   /* the centre: 15 samples behind the pair's second */
        float y = HB_C * c[0];
        for (k = 0; k < 8; k++)
            y += HB[k] * (c[-(2 * k + 1)] + c[2 * k + 1]);
        out[m] = y;
    }
    for (k = 0; k < 30; k++)
        h[k] = b[BLK + k];
}

/* 16 samples to 32: in (+ the last 15 kept in h) */
static void hb_up(float *h, const float *in, float *out)
{
    float b[15 + RHB];
    int p, k;
    for (k = 0; k < 15; k++)
        b[k] = h[k];
    for (k = 0; k < RHB; k++)
        b[15 + k] = in[k];
    for (p = 0; p < RHB; p++) {
        const float *u = b + 15 + p;      /* u[0]: this sample, u[-j]: j before */
        float y = 0.0f;
        for (k = 0; k < 8; k++)
            y += HB[k] * (u[-7 + k] + u[-8 - k]);
        out[2 * p] = 2.0f * y;
        out[2 * p + 1] = 2.0f * HB_C * u[-7];
    }
    for (k = 0; k < 15; k++)
        h[k] = b[RHB + k];
}

/* reverb 1's scratch: off the interrupt's stack and out of the scarce RAM (the pool; each written before it is read) */
static float rv_mono[BLK] SFM_POOL, rv_x[RHB] SFM_POOL, rv_fbs[RHB] SFM_POOL, rv_ls[RHB] SFM_POOL, rv_rs[RHB] SFM_POOL;
static float rv_o[RTAPS][RHB] SFM_POOL;

/* lines cut short (a small arena) with the same decay sound louder, by 1 / sqrt of their length: taken back */
SFM_COLD static float rev_level(const rev_t *r, int shape, float size)
{
    float a = 0.0f, b = 0.0f;
    int t;
    for (t = 0; t < RTAPS; t++)
        a += (float)r->nlen[t], b += (float)rev_want(shape, size, t);
    return a < 0.98f * b ? f_sqrt(a / b) : 1.0f;
}

/* Reverb 1 (Surge's Reverb1Effect): 16 lines fed back through a -2/16 mix, each with a one-pole damper. It runs at
 * half the rate (half the lines' memory and half the work; the tail's top octave, which the damping mostly takes
 * anyway, goes), and tap by tap, a block at a time: every line is longer than a block, so a block's reads come before
 * its writes (Surge: sample by sample). */
static void rev_run(int s, rev_t *r, float *L, float *R)
{
    const float *p = P(s);
    float wL[BLK], wR[BLK], dv = f_clamp(p[R1_DAMP], 0.01f, 0.99f), dm, dmq;
    float decay = f_min(p[R1_DECAY], REV_DECAY_MAX), dd = 0.0f, g = 0.0f, dg = 0.0f;
    int k, t, pd, shape = (int)p[R1_SHAPE] & 3, newlen = 0, nxf;
    dv *= dv;                           /* (the damper's pole at half the rate) */
    dm = 1.0f - dv;
    dmq = dm * Q16_INV;
    if (shape != r->shape && !r->fresh && !r->ducking)
        r->ducking = -1;                /* a new shape: every tap moves a lot; out, cleared, in (as Surge clears it) */
    if (r->fresh || (r->ducking < 0 && r->duck <= 0.0f)) {
        for (t = 0; t < RTAPS; t++) {
            r->len[t] = r->nlen[t] = rev_len(r, shape, p[R1_SIZE], t);
            r->out[t] = 0.0f;
            if (!r->fresh) {            /* (a fresh one's lines are silent already) */
                int i;
                for (i = 0; i < r->cap[t]; i++)
                    r->tap[t][i] = 0;
            }
        }
        r->shape = shape, r->size = p[R1_SIZE], r->decay = -100.0f, r->xf = 0;
        if (!r->fresh)
            r->ducking = 1;
        r->fresh = 0;
    }
    if (!r->ducking && !r->xf && f_abs(p[R1_SIZE] - r->size) > 0.0005f) {
        for (t = 0; t < RTAPS; t++)     /* a new size (once the last has faded across): the new lengths */
            r->nlen[t] = rev_len(r, shape, p[R1_SIZE], t);
        r->size = p[R1_SIZE];
        r->xf = REV_XF;
        newlen = 1;
    }
    if (newlen || f_abs(decay - r->decay) > 0.001f) {   /* the feedback for the lengths faded to, and the decay */
        for (t = 0; t < RTAPS; t++)
            r->fb[t] = f_pow(DB60, 2.0f * (float)r->nlen[t] / (SFM_SR * f_exp2(decay)));
        r->decay = decay;
        r->lvl = rev_level(r, shape, p[R1_SIZE]);
    }
    if (r->xf) {
        g = (float)(REV_XF - r->xf) * (1.0f / (float)REV_XF);
        dg = 1.0f / (float)REV_XF;
    }
    if (r->ducking)
        dd = (float)r->ducking * REV_DUCK;
    bq_peak(&r->band, omega_p(p[R1_F1] * (1.0f / 12.0f)), 2.0f, p[R1_G1]);
    bq_hp(&r->lc, omega(p[R1_LC] * (1.0f / 12.0f)), 0.5f);
    bq_lp(&r->hc, omega(p[R1_HC] * (1.0f / 12.0f)), 0.5f);
    pd = (int)(0.5f * SFM_SR * f_exp2(p[R1_PRE]) * ts_rate(FL(s, R1_PRE)));   /* (Reverb1.h: the ratio, as Surge) */
    pd = pd < 1 ? 1 : pd > r->pcap - 1 ? r->pcap - 1 : pd;

    for (k = 0; k < BLK; k++)           /* the input, mono, to half the rate */
        rv_mono[k] = 0.5f * (L[k] + R[k]);
    hb_down(r->dh, rv_mono, rv_x);
    nxf = r->xf < RHB ? r->xf : RHB;    /* the samples of this block still fading across */
    for (k = 0; k < RHB; k++)
        rv_fbs[k] = 0.0f, rv_ls[k] = 0.0f, rv_rs[k] = 0.0f;
    for (t = 0; t < RTAPS; t++) {       /* each tap's block: read its length behind where it writes, damped */
        const int16_t *tp = r->tap[t];
        int cap = r->cap[t], i = r->wp[t] - r->len[t], j = r->wp[t] - r->nlen[t];
        float ot = r->out[t], *ob = rv_o[t];
        if (i < 0)
            i += cap;
        if (j < 0)
            j += cap;
        if (!r->xf && i + RHB <= cap) { /* (the usual: one length, no wrap in this block) */
            const int16_t *q = tp + i;
            for (k = 0; k < RHB; k++) {
                ot = ot * dv + (float)q[k] * dmq;
                ob[k] = ot;
                rv_fbs[k] += ot;
            }
        } else
            for (k = 0; k < RHB; k++) {
                float nw = (float)tp[i];
                if (k < nxf)            /* (a new size: the old length's sample faded into the new one's) */
                    nw += (g + dg * (float)k) * ((float)tp[j] - nw);
                else if (r->xf)
                    nw = (float)tp[j];
                ot = ot * dv + nw * dmq;
                ob[k] = ot;
                rv_fbs[k] += ot;
                i = i + 1 == cap ? 0 : i + 1;
                j = j + 1 == cap ? 0 : j + 1;
            }
        r->out[t] = ot;
    }
    for (k = 0; k < RHB; k++) {         /* the mix fed back, and the pre-delayed input */
        int rp = r->ppos - pd;
        if (rp < 0)
            rp += r->pcap;
        rv_fbs[k] = rv_fbs[k] * (-2.0f / (float)RTAPS) + (float)r->pre[rp] * Q16_INV;
        r->ppos = r->ppos + 1 == r->pcap ? 0 : r->ppos + 1;
        r->pre[r->ppos] = q16(rv_x[k]);
    }
    for (t = 0; t < RTAPS; t++) {       /* each tap's block written, and panned out */
        int16_t *tp = r->tap[t];
        int cap = r->cap[t], w = r->wp[t];
        float gt = r->fb[t], pl = r->panL[t], pr = r->panR[t], *ob = rv_o[t];
        if (w + RHB <= cap) {           /* (the usual: no wrap in this block) */
            int16_t *q = tp + w;
            for (k = 0; k < RHB; k++) {
                q[k] = q16z(gt * (rv_fbs[k] + ob[k]));
                rv_ls[k] += ob[k] * pl;
                rv_rs[k] += ob[k] * pr;
            }
            w += RHB;
            if (w == cap)
                w = 0;
        } else
            for (k = 0; k < RHB; k++) {
                tp[w] = q16z(gt * (rv_fbs[k] + ob[k]));
                w = w + 1 == cap ? 0 : w + 1;
                rv_ls[k] += ob[k] * pl;
                rv_rs[k] += ob[k] * pr;
            }
        r->wp[t] = w;
    }
    if (r->xf) {
        r->xf -= nxf;
        if (!r->xf)
            for (t = 0; t < RTAPS; t++)
                r->len[t] = r->nlen[t];
    }
    if (r->ducking)
        for (k = 0; k < RHB; k++) {
            r->duck = f_clamp(r->duck + dd, 0.0f, 1.0f);
            rv_ls[k] *= r->duck, rv_rs[k] *= r->duck;
        }
    if (r->lvl < 1.0f)
        for (k = 0; k < RHB; k++)
            rv_ls[k] *= r->lvl, rv_rs[k] *= r->lvl;
    hb_up(r->uh[0], rv_ls, wL);            /* back to the full rate */
    hb_up(r->uh[1], rv_rs, wR);
    if (r->ducking > 0 && r->duck >= 1.0f)
        r->ducking = 0;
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
        f->ph += env_rate(-p[PH_RATE]) * ts_rate(FL(s, PH_RATE));
    f->ph -= f_floor(f->ph);
    lv[0] = depth * ph_wave(wave, f->ph);
    lv[1] = depth * ph_wave(wave, f->ph + 0.5f * st);
    q = f_max(1.0f + 0.8f * p[PH_SHARP], 0.1f);   /* (modulated past -1.25 it would be an unstable filter) */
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
static inline float soft_ws(float x)    /* Surge's wst_soft lookup (the classic soft shaper) */
{
    float xx = x * x;
    return f_clamp(x * (27.0f + xx) / (27.0f + 9.0f * xx), -1.0f, 1.0f);
}

static void dist_run(int s, dist_t *d, float *L, float *R)
{
    const float *p = P(s);
    float drive = f_max(db_to_linear(fext(s, DI_DRIVE) ? p[DI_DRIVE] * 2.0f : p[DI_DRIVE]), 0.001f), fb = f_clamp(p[DI_FB], -1.0f, 1.0f);
    float out = db_to_linear(p[DI_GAIN]);
    int k, ws = (int)p[DI_MODEL] + 1;   /* the FX models start at Surge's soft shaper */
    if (ws < 1 || ws > 5)
        ws = 1;
    bq_peak(&d->pre, omega_p(p[DI_PREF] * (1.0f / 12.0f)), p[DI_PREBW], p[DI_PREG]);
    /* Surge runs the feedback, the high cuts and the shaper four times a sample (DistortionEffect.cpp, distortion_OS),
       the input held; its high cuts are set two octaves down for that. It decimates with two half-rate filters; here
       the four are averaged (-0.7 dB at 10 kHz, -3 dB at 20 kHz) */
    bq_lp(&d->prehc, omega(p[DI_PREHC] * (1.0f / 12.0f) - 2.0f), 0.707f);
    bq_lp(&d->posthc, omega(p[DI_POSTHC] * (1.0f / 12.0f) - 2.0f), 0.707f);
    bq_peak(&d->post, omega_p(p[DI_POSTF] * (1.0f / 12.0f)), p[DI_POSTBW], p[DI_POSTG]);
    bq_block(&d->pre, L, R);
    {
        int pre = !deact(s, DI_PREHC), post = !deact(s, DI_POSTHC), o;
        float l = d->L, r = d->R;
        for (k = 0; k < BLK; k++) {
            float li = L[k] * drive, ri = R[k] * drive, sl = 0.0f, sr = 0.0f;
            for (o = 0; o < 4; o++) {
                l = li + fb * l, r = ri + fb * r;
                if (pre)
                    l = bq_tick(&d->prehc, 0, l), r = bq_tick(&d->prehc, 1, r);
                if (ws == WS_SOFT)      /* (the commonest two here, not a call each: ws_tick's own) */
                    l = soft_ws(l), r = soft_ws(r);
                else if (ws == WS_HARD)
                    l = f_clamp(l, -1.0f, 1.0f), r = f_clamp(r, -1.0f, 1.0f);
                else
                    l = SFM_FAR(ws_tick)(ws, l, 1.0f), r = SFM_FAR(ws_tick)(ws, r, 1.0f);
                if (post)
                    l = bq_tick(&d->posthc, 0, l), r = bq_tick(&d->posthc, 1, r);
                sl += l, sr += r;
            }
            L[k] = 0.25f * sl, R[k] = 0.25f * sr;
        }
        d->L = l, d->R = r;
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
            bq_peak(&e->b[b], omega_p(p[b * 3 + 1] * (1.0f / 12.0f)), p[b * 3 + 2], p[b * 3]);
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
    gL = pre * 0.5f * f_clamp(1.0f - p[CO_BAL], -1.0f, 1.0f);   /* (ConditionerEffect.cpp: half, as Surge's) */
    gR = pre * 0.5f * f_clamp(1.0f + p[CO_BAL], -1.0f, 1.0f);
    post = db_to_linear(p[CO_GAIN]);
    if (!deact(s, CO_BASS)) {
        bq_peak(&c->b1, omega_p(-2.5f), 2.0f, p[CO_BASS]);
        bq_block(&c->b1, L, R);
    }
    if (!deact(s, CO_TREBLE)) {
        bq_peak(&c->b2, omega_p(4.75f), 2.0f, p[CO_TREBLE]);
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
    float fb = 0.5f * amp_to_linear(p[CH_FB]), rate = env_rate(-p[CH_RATE]) * ts_rate(FL(s, CH_RATE));
    float tm = f_exp2(p[CH_TIME]) * ts_time(FL(s, CH_TIME));   /* (temposync: ChorusEffectImpl.h) */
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
            a = c->wp + 1 + k - (int)dt;   /* this block's sample k is written at wp + 1 + k (Surge: wpos - dtime + k) */
            fr = dt - (float)(int)dt;
            if (a < 0)
                a += CH_LEN;
            if (a >= CH_LEN)
                a -= CH_LEN;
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

/* ---------------------------------------------------------------- shared by the newer effects */
static void width_k(float *L, float *R, float w)   /* the side times w (sst-effects WidthProvider) */
{
    int k;
    for (k = 0; k < BLK; k++) {
        float m = 0.5f * (L[k] + R[k]), s = 0.5f * (L[k] - R[k]) * w;
        L[k] = m + s, R[k] = m - s;
    }
}

static inline float cubic_sat(float x) { return 1.5f * x - 0.5f * x * x * x; }


/* Surge's half-rate filter (sst-filters HalfRateFilter.h, order 12, steep): two chains of six second-order allpasses,
 * their outputs a sample apart averaged; a low pass at a quarter of the rate, run without decimation */
#define HR_M 6
static const float HR_A[HR_M] = {0.036681502163648017f, 0.2746317593794541f, 0.56109896978791948f,
                                 0.769741833862266f,    0.8922608180038789f, 0.962094548378084f};
static const float HR_B[HR_M] = {0.13654762463195771f, 0.42313861743656667f, 0.6775400499741616f,
                                 0.839889624849638f,   0.9315419599631839f,  0.9878163707328971f};
typedef struct {
    float x1[2][HR_M], x2[2][HR_M], y1[2][HR_M], y2[2][HR_M], old;
} hr_t;

/* a 16-bit line of any length: the sample dt back from the last written (at w), linearly */
static inline float rdq(const int16_t *b, int len, int w, float dt)
{
    int i = (int)dt, a = w - i, c;
    float fr = dt - (float)i;
    if (a < 0)
        a += len;
    c = a - 1 < 0 ? a - 1 + len : a - 1;
    return ((float)b[a] + ((float)b[c] - (float)b[a]) * fr) * Q16_INV;
}

/* ---------------------------------------------------------------- Flanger (sst-effects Flanger.h) */
enum { FL_MODE, FL_WAVE, FL_RATE, FL_DEPTH, FL_VOICES, FL_PITCH, FL_SPACING, FL_FB, FL_DAMP, FL_W, FL_MIX };
#define FL_LEN 8192                     /* (Surge: 32768 floats) */
#define FL_COMBS 4
typedef struct {
    int16_t line[2][FL_LEN];
    int k, init;
    float lph[2][FL_COMBS], lval[2][FL_COMBS], snh[2][FL_COMBS], base[2][FL_COMBS], longph[2], lpa[2];
} flanger_t;

static void flanger_run(int s, flanger_t *f, float *L, float *R)
{
    const float *p = P(s);
    int mode = (int)p[FL_MODE], wave = (int)p[FL_WAVE], arp = mode >= 2, c, i, b;
    float rate = env_rate(-f_clamp(p[FL_RATE], -8.0f, 10.0f)) * ts_rate(FL(s, FL_RATE)), depth = f_clamp(p[FL_DEPTH], 0.0f, 2.0f);
    float voices = f_clamp(p[FL_VOICES], 1.0f, 4.0f), mix = f_clamp(p[FL_MIX], -1.0f, 1.0f), avg = 0.0f;
    float lv[2][FL_COMBS], dlv[2][FL_COMBS], bs[2][FL_COMBS], dbs[2][FL_COMBS], w[2][FL_COMBS];
    float fscale, fbv, fb, df, gadj, origw = (mode == 1 || mode == 3) ? 0.0f : 1.0f;
    for (c = 0; c < 2; c++) {
        f->longph[c] += rate;
        if (f->longph[c] >= (float)FL_COMBS)
            f->longph[c] -= (float)FL_COMBS;
    }
    for (c = 0; c < 2; c++)
        for (i = 0; i < FL_COMBS; i++) {
            int reset = 0;
            float ph, o = f->lval[c][i], nv, maxtap;
            f->lph[c][i] += rate;
            if (f->lph[c][i] > 1.0f)
                f->lph[c][i] -= 1.0f, reset = 1;
            ph = arp ? f->longph[c] - (float)(int)f->longph[c] : f->lph[c][i];
            switch (wave) {
            case 0: o = f_sin_turn(ph); break;
            case 1: o = 2.0f * f_abs(2.0f * ph - 1.0f) - 1.0f; break;
            case 2: o = ph < 0.98f ? ph * (2.0f / 0.98f) - 1.0f : (1.0f - (ph - 0.98f) * 50.0f) * 2.0f - 1.0f; break;
            case 5:                     /* a square with 2% slopes */
                if (ph < 0.49f)
                    o = 1.0f;
                else if (ph >= 0.51f && ph <= 0.98f)
                    o = -1.0f;
                else if (ph > 0.49f && ph < 0.51f)
                    o = -100.0f * ph + 50.0f;
                else
                    o = 100.0f * ph - 100.0f + 1.0f;
                break;
            default:                    /* 3 noise (gliding), 4 sample & hold */
                if (reset || !f->init)
                    f->snh[c][i] = rand01() - 1.0f;
                o = wave == 3 ? f->lval[c][i] + (f->snh[c][i] - f->lval[c][i]) * rate * 2.0f : f->snh[c][i];
                break;
            }
            if (!f->init)
                f->lval[c][i] = o;
            lv[c][i] = f->lval[c][i], dlv[c][i] = (o - f->lval[c][i]) * BLK_INV, f->lval[c][i] = o;
            nv = SFM_SR * (1.0f / 8.17579891564371f) * note_to_pitch(-(p[FL_PITCH] + p[FL_SPACING] * (float)i));
            maxtap = nv * (1.0f + depth) + 1.0f;
            if (maxtap >= (float)(FL_LEN - 2))
                nv = nv * 0.999f * (float)(FL_LEN - 2) / maxtap;
            if (!f->init)
                f->base[c][i] = nv;
            bs[c][i] = f->base[c][i], dbs[c][i] = (nv - f->base[c][i]) * BLK_INV, f->base[c][i] = nv;
            avg += nv;
        }
    f->init = 1;
    avg *= 1.0f / (2.0f * FL_COMBS);
    fscale = 0.4f * f_sqrt((f_clamp(rate * SFM_SR * BLK_INV * avg * depth, 2.0f, 60.0f) + 30.0f) * 0.01f);
    if (mode <= 1)
        fscale += (3.0f - (voices - 1.0f)) * 0.15f;
    else
        fscale += mode == 3 ? 0.5f : 0.3f;
    if (wave == 2 || wave == 4)
        fscale *= 0.7f;
    fbv = p[FL_FB];
    if (fbv > 0.0f && fbv < 1.0f)
        fbv = f_sqrt(fbv);
    fb = fscale * fbv;
    df = f_clamp(0.4f * p[FL_DAMP], 0.01f, 0.99f);
    for (c = 0; c < 2; c++) {
        for (i = 0; i < FL_COMBS; i++)
            w[c][i] = 0.0f;
        if (arp) {
            int il = (int)f->longph[c];
            float fl = f->longph[c] - (float)il;
            if (il >= FL_COMBS)
                il = 0;
            if (fl > 0.9f) {
                float dt = (fl - 0.9f) * 10.0f;
                w[c][il] = f_sqrt(1.0f - dt);
                w[c][(il + 1) % FL_COMBS] = f_sqrt(dt);
            } else
                w[c][il] = 1.0f;
        } else {
            int li = (int)voices;
            for (i = 0; i < li && i < FL_COMBS; i++)
                w[c][i] = 1.0f;
            if (li < FL_COMBS)
                w[c][li] = voices - (float)li;
        }
    }
    switch (mode) {
    case 0: gadj = -f_rsqrt(7.0f - voices); break;
    case 1: gadj = -f_rsqrt(8.0f - voices); break;
    case 2: gadj = -0.40824829f; break;
    default: gadj = -0.37796447f; break;
    }
    gadj = 1.0f + gadj - 0.07f * mix;
    for (b = 0; b < BLK; b++) {
        float comb[2], in[2] = {L[b], R[b]};
        for (c = 0; c < 2; c++) {
            comb[c] = 0.0f;
            for (i = 0; i < FL_COMBS; i++)
                if (w[c][i] > 0.0f) {
                    float tap = (bs[c][i] + dbs[c][i] * (float)b) * (1.0f + (lv[c][i] + dlv[c][i] * (float)b) * depth) + 1.0f;
                    int it = (int)f_min(tap, (float)(FL_LEN - 2)), k0 = (f->k - it - 1) & (FL_LEN - 1),
                        k1 = (f->k - it) & (FL_LEN - 1);
                    float fr = tap - (float)it;
                    comb[c] += w[c][i] * ((float)f->line[c][k0] * fr + (float)f->line[c][k1] * (1.0f - fr)) * Q16_INV;
                }
        }
        f->k = (f->k + 1) & (FL_LEN - 1);
        for (c = 0; c < 2; c++) {
            float fbx = 0.0f, o;
            if (fb > 0.0f) {
                fbx = cubic_sat(f_clamp(fb * comb[c], -1.0f, 1.0f));
                f->lpa[c] = f->lpa[c] * (1.0f - df) + fbx * df;
                fbx -= f->lpa[c];
            }
            f->line[c][f->k] = q16(in[c] - fbx);
            o = cubic_sat(f_clamp(gadj * (origw * in[c] + mix * comb[c]), -1.0f, 1.0f));
            if (c)
                R[b] = o;
            else
                L[b] = o;
        }
    }
    width_k(L, R, db_to_linear(p[FL_W]) * (1.0f / 3.0f));
}

/* ---------------------------------------------------------------- Rotary speaker (sst-effects RotarySpeaker.h) */
enum { RO_HORN, RO_DOPPLER, RO_TREM, RO_ROTOR, RO_DRIVE, RO_MODEL, RO_W, RO_MIX };
#define RO_LEN 1024                     /* the horn's doppler line (its delay is under 300 samples) */
typedef struct {
    float buf[RO_LEN];
    int wp, init;
    float hph, lph, dL, dR, aL, aR;
    bq_t xover, lowbass;
} rotary_t;

static void rotary_run(int s, rotary_t *r, float *L, float *R)
{
    static const uint8_t WS[8] = {WS_SOFT, WS_HARD, WS_ASYM, WS_SINE, WS_DIGITAL, WS_SOFT, WS_SOFT, WS_SOFT};
    const float *p = P(s);
    float hr = f_exp2(p[RO_HORN] * ts_rate(FL(s, RO_HORN))), hi = f_sin_turn(r->hph), hre = f_cos_turn(r->hph);
    float p0 = -2.0f - hi, p1 = -1.0f - hre, p2 = 1.0f - hre, lenL = f_sqrt(p0 * p0 + p1 * p1), lenR = f_sqrt(p0 * p0 + p2 * p2);
    float dly = SFM_SR * 0.0018f * p[RO_DOPPLER], tdL = dly * lenL, tdR = dly * lenR, a = p[RO_TREM] * 0.6f;
    float taL = (1.0f - a) + a * (p1 * hre + p0 * hi) / lenL, taR = (1.0f - a) + a * (p2 * hre + p0 * hi) / lenR;
    float linc = p[RO_ROTOR] * hr * SFM_SR_INV, up[BLK], lo[BLK], sub[BLK], wL[BLK], wR[BLK];
    float drive = p[RO_DRIVE], dfac = 1.0f + drive * drive * 15.0f, tweak = 1.0f, comp = 4.0f, from = 0.18f, gcomp = 1.0f;
    int k, model = (int)p[RO_MODEL], sq = 0, dr = !deact(s, RO_DRIVE);
    float (*ws)(int, float, float) = SFM_FAR(ws_tick);
    if (model < 0 || model > 7)
        model = 0;
    switch (model) {                    /* Surge's empirical gain compensation (hard falls through to asym there) */
    case 1: case 2: tweak = 1.15f, comp = 9.0f, from = 0.05f; break;
    case 3: tweak = 4.4f, comp = 10.0f, from = 0.0f, sq = 1; break;
    case 4: comp = 4.0f, from = 0.0f; break;
    case 6: case 7: comp = 2.0f, from = 0.0f; break;
    default: break;
    }
    if (dr && drive >= from)
        gcomp = 1.0f + ((sq ? drive * drive : drive) - from) * comp;
    r->hph += hr * (float)BLK * SFM_SR_INV;
    r->hph -= (float)(int)r->hph;
    if (!r->init) {
        bq_lp(&r->xover, omega(0.862496f), 0.707f);
        bq_lp(&r->lowbass, omega(-1.14f), 0.707f);
        r->dL = tdL, r->dR = tdR, r->aL = taL, r->aR = taR, r->init = 1;
    }
    for (k = 0; k < BLK; k++) {
        float in = 0.5f * (L[k] + R[k]);
        if (dr)
            in = ws(WS[model], in, dfac) * tweak / gcomp;
        up[k] = in;
        lo[k] = bq_tick(&r->xover, 0, in);
    }
    for (k = 0; k < BLK; k++) {
        float dl = r->dL + (tdL - r->dL) * (float)k * BLK_INV, drr = r->dR + (tdR - r->dR) * (float)k * BLK_INV;
        int i;
        float fr;
        sub[k] = bq_tick(&r->lowbass, 0, lo[k]);
        r->wp = (r->wp + 1) & (RO_LEN - 1);
        r->buf[r->wp] = up[k] - lo[k];
        dl = f_clamp(dl, (float)BLK, (float)(RO_LEN - 4));
        drr = f_clamp(drr, (float)BLK, (float)(RO_LEN - 4));
        i = (int)dl, fr = dl - (float)i;
        wL[k] = r->buf[(r->wp - i) & (RO_LEN - 1)] * (1.0f - fr) + r->buf[(r->wp - i - 1) & (RO_LEN - 1)] * fr;
        i = (int)drr, fr = drr - (float)i;
        wR[k] = r->buf[(r->wp - i) & (RO_LEN - 1)] * (1.0f - fr) + r->buf[(r->wp - i - 1) & (RO_LEN - 1)] * fr;
    }
    for (k = 0; k < BLK; k++) {
        float t = (float)k * BLK_INV, bass = sub[k] + (lo[k] - sub[k]) * (f_cos_turn(r->lph) * 0.6f + 0.3f);
        r->lph += linc;
        r->lph -= (float)(int)r->lph;
        wL[k] = (r->aL + (taL - r->aL) * t) * wL[k] + bass;
        wR[k] = (r->aR + (taR - r->aR) * t) * wR[k] + bass;
    }
    r->dL = tdL, r->dR = tdR, r->aL = taL, r->aR = taR;
    width_block(wL, wR, p[RO_W]);
    mix_block(L, R, wL, wR, p[RO_MIX]);
}

/* ---------------------------------------------------------------- Frequency shifter (FrequencyShifterEffect.cpp) */
enum { FS_SHIFT, FS_RMULT, FS_TIME, FS_FB, FS_MIX };
typedef struct {
    int16_t *buf[2];
    int len, wp;
    float t, ph1[2], ph2[2];
    hr_t fr[2], fi[2];
} fshift_t;

SFM_COLD static void *fshift_new(int n)
{
    fshift_t *f;
    uint32_t room = ar_left() > sizeof(fshift_t) + 64u ? ar_left() - sizeof(fshift_t) - 64u : 0u;
    if ((uint32_t)n * 4u > room)
        n = (int)(room / 4u);
    if (n < 1024)
        return 0;
    f = (fshift_t *)ar_take(sizeof *f);
    f->buf[0] = (int16_t *)ar_take((uint32_t)n * 2u);
    f->buf[1] = (int16_t *)ar_take((uint32_t)n * 2u);
    f->len = n;
    f->t = -1.0f;
    return f;
}

/* hr_tick over a block, a stage at a time (its state in registers: four times faster on the FM-1) */
static void hr_block(hr_t *h, float *x)
{
    float a[BLK], *v, x1, x2, y1, y2, g, y, old;
    int j, c, k;
    for (k = 0; k < BLK; k++)
        a[k] = x[k];
    for (c = 0; c < 2; c++) {
        v = c ? x : a;                  /* chain 0 in a, chain 1 in x */
        for (j = 0; j < HR_M; j++) {
            x1 = h->x1[c][j], x2 = h->x2[c][j], y1 = h->y1[c][j], y2 = h->y2[c][j], g = c ? HR_B[j] : HR_A[j];
            for (k = 0; k < BLK; k++) {
                y = x2 + (v[k] - y2) * g;
                x2 = x1, x1 = v[k], y2 = y1, y1 = y;
                v[k] = y;
            }
            h->x1[c][j] = x1, h->x2[c][j] = x2, h->y1[c][j] = y1, h->y2[c][j] = y2;
        }
    }
    old = h->old;
    h->old = x[BLK - 1];
    for (k = BLK - 1; k > 0; k--)
        x[k] = (a[k] + x[k - 1]) * 0.5f;
    x[0] = (a[0] + old) * 0.5f;
}

/* a block of cos and sin from ph, steps of i (turns), turned by rotation; ph moved on a block, exactly */
static void fs_osc(float *ph, float i, float *co, float *si)
{
    float c, sn, rc = f_cos_turn(i), rs = f_sin_turn(i), t;
    int k;
    *ph += i;
    *ph -= (float)(int)*ph;
    c = f_cos_turn(*ph), sn = f_sin_turn(*ph);
    for (k = 0; k < BLK; k++) {
        co[k] = c, si[k] = sn;
        t = c * rc - sn * rs, sn = sn * rc + c * rs, c = t;
    }
    *ph += (float)(BLK - 1) * i;
    *ph -= (float)(int)*ph;
}

/* a block at a time: the line is longer than a block (tt), so the block's reads come before its writes */
static void fshift_run(int s, fshift_t *f, float *L, float *R)
{
    const float *p = P(s);
    float fb = amp_to_linear(p[FS_FB]), w = p[FS_SHIFT] * (fext(s, FS_SHIFT) ? 1000.0f : 10.0f) * SFM_SR_INV, wr;
    float i1[2], i2[2], tt = SFM_SR * f_exp2(p[FS_TIME]) * ts_time(FL(s, FS_TIME));
    float wo[2][BLK], re[BLK], im[BLK], c1[BLK], s1[BLK], c2[BLK], s2[BLK];
    int k, c;
    while (tt > (float)(f->len - 4))    /* (as the delay's) */
        tt *= 0.5f;
    tt = f_max(tt, (float)BLK + 12.0f);
    i1[0] = 0.25f - f_min(0.0f, w), i2[0] = 0.25f + f_max(0.0f, w);
    if (p[FS_RMULT] == 1.0f)
        wr = w, f->ph1[1] = f->ph1[0], f->ph2[1] = f->ph2[0];
    else
        wr = w * p[FS_RMULT];
    i1[1] = 0.25f - f_min(0.0f, wr), i2[1] = 0.25f + f_max(0.0f, wr);
    if (f->t < 0.0f)
        f->t = tt;
    for (c = 0; c < 2; c++) {
        fs_osc(&f->ph1[c], i1[c], c1, s1);
        fs_osc(&f->ph2[c], i2[c], c2, s2);
        for (k = 0; k < BLK; k++) {
            float dt = f->t + (tt - f->t) * (float)k * BLK_INV, x;
            int wk = f->wp + k;
            x = rdq(f->buf[c], f->len, wk >= f->len ? wk - f->len : wk, dt);
            re[k] = x * c1[k], im[k] = x * s1[k];
        }
        hr_block(&f->fr[c], re);
        hr_block(&f->fi[c], im);
        for (k = 0; k < BLK; k++)
            wo[c][k] = 2.0f * (re[k] * c2[k] + im[k] * s2[k]);
    }
    for (k = 0; k < BLK; k++) {
        f->wp = f->wp + 1 == f->len ? 0 : f->wp + 1;
        f->buf[0][f->wp] = q16(L[k] + soft_ws(wo[0][k] * fb));
        f->buf[1][f->wp] = q16(R[k] + soft_ws(wo[1][k] * fb));
    }
    f->t = tt;
    mix_block(L, R, wo[0], wo[1], p[FS_MIX]);
}

/* ---------------------------------------------------------------- Ring modulator (RingModulatorEffect.cpp) */
enum { RM_SHAPE, RM_FREQ, RM_DETUNE, RM_VOICES, RM_BIAS, RM_LIN, RM_LC, RM_HC, RM_MIX };
#define RM_UNI 4                        /* (Surge: 16) */
typedef struct {
    float ph[RM_UNI], det[RM_UNI], panL[RM_UNI], panR[RM_UNI];
    int last;
    bq_t hp, lp;
} ringmod_t;

static inline float diode(float v, float vb, float vl)
{
    float d;
    if (v < vb)
        return 0.0f;
    if (v < vl)
        return (v - vb) * (v - vb) / (2.0f * vl - 2.0f * vb);
    d = vl - vb;
    return v - vl + d * d / (2.0f * vl - 2.0f * vb);
}

static void ringmod_run(int s, ringmod_t *m, float *L, float *R)
{
    const float *p = P(s);
    int uni = (int)p[RM_VOICES], shape = (int)p[RM_SHAPE], u, k;
    float vb = p[RM_BIAS], vl = f_max(p[RM_LIN], p[RM_BIAS] + 0.02f), g, dph[RM_UNI], wL[BLK], wR[BLK];
    uni = uni < 1 ? 1 : uni > RM_UNI ? RM_UNI : uni;
    if (shape < 0 || shape > 31)        /* (32, the audio input: none here) */
        shape = 0;
    if (uni != m->last) {
        m->last = uni;
        for (u = 0; u < uni; u++) {
            m->ph[u] = uni == 1 ? 0.0f : (float)u / (float)uni;
            m->det[u] = uni == 1 ? 0.0f : -1.0f + 2.0f * (float)u / (float)(uni - 1);
            m->panL[u] = uni == 1 ? 1.0f : (float)u / (float)(uni - 1);
            m->panR[u] = uni == 1 ? 1.0f : (float)(uni - 1 - u) / (float)(uni - 1);
        }
    }
    g = 0.4f + 0.6f * f_rsqrt((float)uni);
    for (u = 0; u < uni; u++)
        dph[u] = note_to_pitch(p[RM_FREQ] + ext(p[RM_DETUNE], fext(s, RM_DETUNE), 12.0f) * m->det[u]) *
                 8.17579891564371f * SFM_SR_INV;
    for (k = 0; k < BLK; k++) {
        /* (Surge's 2x upsampler halves the input, RingModulatorEffect.cpp never restores it: the diodes see half) */
        float rl = 0.0f, rr = 0.0f, in[2] = {0.5f * L[k], 0.5f * R[k]};
        for (u = 0; u < uni; u++) {
            float t = m->ph[u] - 0.5f, vc = osc_sine_shape(shape, f_sin_turn(t), f_cos_turn(t));
            int c;
            m->ph[u] += dph[u];
            m->ph[u] -= (float)(int)m->ph[u];
            for (c = 0; c < 2; c++) {   /* (both channels into both sides, as Surge) */
                float A = 0.5f * in[c] + vc, B = vc - 0.5f * in[c];
                float res = diode(A, vb, vl) + diode(-A, vb, vl) - diode(B, vb, vl) - diode(-B, vb, vl);
                rl += res * m->panL[u], rr += res * m->panR[u];
            }
        }
        wL[k] = cubic_sat(g * rl), wR[k] = cubic_sat(g * rr);
    }
    bq_hp(&m->hp, omega(p[RM_LC] * (1.0f / 12.0f)), 0.707f);
    bq_lp(&m->lp, omega(p[RM_HC] * (1.0f / 12.0f)), 0.707f);
    if (!deact(s, RM_HC))
        bq_block(&m->lp, wL, wR);
    if (!deact(s, RM_LC))
        bq_block(&m->hp, wL, wR);
    mix_block(L, R, wL, wR, p[RM_MIX]);
}

/* ---------------------------------------------------------------- Reverb 2 (sst-effects Reverb2.h) */
enum { R2_PRE, R2_SIZE, R2_DECAY, R2_DIFF, R2_BUILD, R2_MOD, R2_LFD, R2_HFD, R2_W, R2_MIX };
#define R2_PRECAP 4096                  /* pre-delay up to 186 ms (Surge: 2 s) */
#define R2_MODMAX 112                   /* the delays' modulation reaches this far past their length */
#define R2_SR (0.5f * SFM_SR)           /* it runs at half the rate, as reverb 1 (its cost was a third of a block) */
typedef struct {
    int16_t *d;
    int cap, len, k;
} r2l_t;
typedef struct {
    r2l_t inap[4], ap[4][2], dl[4], pre;
    float state, hf[4], lf[4], lph, kmax;
    float dh[30], uh[2][15];            /* the half-band filters' past: the input, the output */
} rev2_t;
static const float R2_INAP[4] = {4.76f, 6.81f, 10.13f, 16.72f};
static const float R2_AP[4][2] = {{38.2f, 53.4f}, {44.0f, 41.0f}, {48.3f, 60.5f}, {38.9f, 42.2f}};
static const float R2_DL[4] = {178.8f, 126.5f, 106.1f, 139.4f};
static const float R2_TL[4] = {80.3f, 59.3f, 97.7f, 122.6f}, R2_TR[4] = {35.5f, 101.6f, 73.9f, 80.3f};
static const float R2_G[4] = {1.5f / 4.0f, 1.2f / 4.0f, 1.0f / 4.0f, 0.8f / 4.0f};

static int ms_n(float ms, float m) { return (int)(R2_SR * ms * 0.001f * m); }

SFM_COLD static uint32_t rev2_full(int s, float k)  /* the same for reverb 2 */
{
    float sum = 0.0f;
    int i;
    for (i = 0; i < 4; i++)
        sum += R2_INAP[i] + R2_AP[i][0] + R2_AP[i][1] + R2_DL[i];
    sum *= R2_SR * 0.001f * 2.0f * f_exp2(f_clamp(P0(s)[R2_SIZE], -1.0f, 1.0f));
    return (uint32_t)f_max(sum * k, 8192.0f) + (uint32_t)sizeof(rev2_t) + 14u * 8u + R2_PRECAP * 2u +
           4u * (R2_MODMAX + 4) * 2u + 256u;
}

SFM_COLD static void *rev2_new(int s, uint32_t room)
{
    rev2_t *r;
    float sum = 0.0f, kmax = f_exp2(f_clamp(P0(s)[R2_SIZE], -1.0f, 1.0f) + 0.25f);
    uint32_t fixed = (uint32_t)sizeof(rev2_t) + 14u * 8u + R2_PRECAP * 2u + 4u * (R2_MODMAX + 4) * 2u + 64u;
    int i, j;
    if (room > ar_left())
        room = ar_left();
    if (room < fixed + 8192u)
        return 0;
    for (i = 0; i < 4; i++)
        sum += R2_INAP[i] + R2_AP[i][0] + R2_AP[i][1] + R2_DL[i];
    sum *= R2_SR * 0.001f * 2.0f;       /* bytes at a scale of 1 */
    if (kmax > 2.0f)
        kmax = 2.0f;
    if (sum * kmax > (float)(room - fixed))
        kmax = (float)(room - fixed) / sum;   /* a smaller room than asked */
    r = (rev2_t *)ar_take(sizeof *r);
    r->kmax = kmax;
#define R2_TAKE(l, n) ((l).cap = (n) < 4 ? 4 : (n), (l).d = (int16_t *)ar_take((uint32_t)(l).cap * 2u), (l).len = 1)
    R2_TAKE(r->pre, R2_PRECAP);
    for (i = 0; i < 4; i++) {
        R2_TAKE(r->inap[i], ms_n(R2_INAP[i], kmax) + 2);
        for (j = 0; j < 2; j++)
            R2_TAKE(r->ap[i][j], ms_n(R2_AP[i][j], kmax) + 2);
        R2_TAKE(r->dl[i], ms_n(R2_DL[i], kmax) + R2_MODMAX + 4);
    }
#undef R2_TAKE
    if (!r->pre.d)
        return 0;
    for (i = 0; i < 4; i++)
        if (!r->dl[i].d || !r->inap[i].d || !r->ap[i][0].d || !r->ap[i][1].d)
            return 0;
    return r;
}

static inline float r2_ap(r2l_t *a, float in, float g)
{
    float d, y;
    if (++a->k >= a->len)
        a->k = 0;
    d = (float)a->d[a->k] * Q16_INV;
    in -= g * d;
    y = d + g * in;
    a->d[a->k] = q16z(in);
    return y;
}

static inline int r2_at(const r2l_t *l, int i)   /* (i from -cap to cap - 1) */
{
    return i < 0 ? i + l->cap : i;
}

static void rev2_run(int s, rev2_t *r, float *L, float *R)
{
    const float *p = P(s);
    float m = f_min(f_exp2(p[R2_SIZE]), r->kmax), wL[BLK], wR[BLK], c, sn, rc, rs;
    float decay = f_exp2(-9.96578428f * 0.5508f * m / (4.0f * f_exp2(f_min(p[R2_DECAY], REV_DECAY_MAX))));
    float diff = 0.7f * p[R2_DIFF], build = 0.7f * p[R2_BUILD], hdc = f_clamp(0.8f * p[R2_HFD], 0.01f, 0.99f);
    float ldc = f_clamp(0.2f * p[R2_LFD], 0.01f, 0.99f), mod = p[R2_MOD] * R2_SR * 0.005f;
    int i, j, k, tl[4], tr[4], pdt = (int)f_clamp(R2_SR * f_exp2(p[R2_PRE]) * ts_time(FL(s, R2_PRE)), 1.0f, (float)(R2_PRECAP - 1));
    float lvl = f_exp2(p[R2_SIZE]);     /* (lines cut short: the level as reverb 1's, rev_level) */
    lvl = m < lvl ? f_sqrt(m / lvl) : 1.0f;
    hdc *= hdc;                         /* (the dampers' poles at half the rate) */
    ldc = 1.0f - (1.0f - ldc) * (1.0f - ldc);
    for (k = 0; k < BLK; k++)           /* the input, mono, to half the rate */
        rv_mono[k] = 0.5f * (L[k] + R[k]);
    hb_down(r->dh, rv_mono, rv_x);
    c = f_cos_turn(r->lph), sn = f_sin_turn(r->lph);   /* the LFO: turned a sample at a time */
    rc = f_cos_turn(0.25f / R2_SR), rs = f_sin_turn(0.25f / R2_SR);
    r->lph += 0.25f * (float)RHB / R2_SR;
    r->lph -= (float)(int)r->lph;
    for (i = 0; i < 4; i++) {
        r->inap[i].len = ms_n(R2_INAP[i], m) < r->inap[i].cap ? ms_n(R2_INAP[i], m) : r->inap[i].cap - 1;
        for (j = 0; j < 2; j++)
            r->ap[i][j].len = ms_n(R2_AP[i][j], m) < r->ap[i][j].cap ? ms_n(R2_AP[i][j], m) : r->ap[i][j].cap - 1;
        r->dl[i].len = ms_n(R2_DL[i], m);
        if (r->dl[i].len > r->dl[i].cap - R2_MODMAX - 2)
            r->dl[i].len = r->dl[i].cap - R2_MODMAX - 2;
        tl[i] = ms_n(R2_TL[i], m), tr[i] = ms_n(R2_TR[i], m);
        if (tl[i] >= r->dl[i].cap)
            tl[i] = r->dl[i].cap - 1;
        if (tr[i] >= r->dl[i].cap)
            tr[i] = r->dl[i].cap - 1;
    }
    for (k = 0; k < RHB; k++) {
        float in = rv_x[k], x = r->state, oL = 0.0f, oR = 0.0f, lfo[4], t;
        int pp;
        if (++r->pre.k >= R2_PRECAP)
            r->pre.k = 0;
        pp = r->pre.k - pdt;
        if (pp < 0)
            pp += R2_PRECAP;
        r->pre.d[r->pre.k] = q16(in);
        in = (float)r->pre.d[pp] * Q16_INV;
        for (i = 0; i < 4; i++)
            in = r2_ap(&r->inap[i], in, diff);
        lfo[0] = c, lfo[1] = sn, lfo[2] = -c, lfo[3] = -sn;
        t = c * rc - sn * rs, sn = sn * rc + c * rs, c = t;
        for (i = 0; i < 4; i++) {
            r2l_t *d = &r->dl[i];
            int mo = (int)(mod * lfo[i] * 256.0f), mi = mo >> 8, f1 = mo & 255;
            float y;
            x += in;
            x = r2_ap(&r->ap[i][0], x, build);
            x = r2_ap(&r->ap[i][1], x, build);
            r->hf[i] = r->hf[i] * hdc + x * (1.0f - hdc);
            x = r->hf[i];
            r->lf[i] = r->lf[i] * (1.0f - ldc) + x * ldc;
            x -= r->lf[i];
            if (++d->k >= d->cap)
                d->k = 0;
            oL += (float)d->d[r2_at(d, d->k - tl[i])] * Q16_INV * R2_G[i];
            oR += (float)d->d[r2_at(d, d->k - tr[i])] * Q16_INV * R2_G[i];
            y = ((float)d->d[r2_at(d, d->k - d->len + mi + 1)] * (float)f1 +
                 (float)d->d[r2_at(d, d->k - d->len + mi)] * (float)(256 - f1)) * (Q16_INV / 256.0f);
            d->d[d->k] = q16z(x);
            x = y * decay;
        }
        rv_ls[k] = oL * lvl, rv_rs[k] = oR * lvl;
        r->state = x;
    }
    hb_up(r->uh[0], rv_ls, wL);         /* back to the full rate */
    hb_up(r->uh[1], rv_rs, wR);
    width_block(wL, wR, p[R2_W]);
    mix_block(L, R, wL, wR, p[R2_MIX]);
}

/* ---------------------------------------------------------------- Graphic EQ (GraphicEQ11BandEffect.cpp) */
#define GEQ_N 11
typedef struct {
    bq_t b[GEQ_N];
    float g[GEQ_N];
    int init;
} geq_t;
static const float GEQ_HZ[GEQ_N] = {30, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 12000, 16000};

static void geq_run(int s, geq_t *e, float *L, float *R)
{
    const float *p = P(s);
    float g = db_to_linear(p[GEQ_N]);
    int i, k;
    for (i = 0; i < GEQ_N; i++) {
        if (!e->init || p[i] != e->g[i])
            bq_peak(&e->b[i], PI2F * GEQ_HZ[i] * SFM_SR_INV, 0.5f, p[i]), e->g[i] = p[i];
        if (!deact(s, i) && p[i] != 0.0f)   /* (a band at 0 dB passes all: skipped) */
            bq_block(&e->b[i], L, R);
    }
    e->init = 1;
    for (k = 0; k < BLK; k++)
        L[k] *= g, R[k] *= g;
}

/* ---------------------------------------------------------------- MS tool (MSToolEffect.cpp) */
enum { MS_MATRIX, MS_HPM, MS_PQM, MS_FM, MS_LPM, MS_HPS, MS_PQS, MS_FS, MS_LPS, MS_MG, MS_SG, MS_BAL };
typedef struct {
    bq_t f[6];                          /* mid: low cut, bell, high cut; side: the same */
} mstool_t;

static void mstool_run(int s, mstool_t *t, float *L, float *R)
{
    const float *p = P(s);
    int io = (int)p[MS_MATRIX], k, j;
    float am = db_to_linear(p[MS_MG]), as = db_to_linear(p[MS_SG]);
    float pl = f_clamp(1.0f - p[MS_BAL], -1.0f, 1.0f), pr = f_clamp(1.0f + p[MS_BAL], -1.0f, 1.0f);
    for (j = 0; j < 2; j++) {
        bq_hp(&t->f[3 * j], omega(p[MS_HPM + 4 * j] * (1.0f / 12.0f)), 0.4f);
        bq_peak(&t->f[3 * j + 1], omega_p(p[MS_FM + 4 * j] * (1.0f / 12.0f)), 1.0f, p[MS_PQM + 4 * j]);
        bq_lp(&t->f[3 * j + 2], omega(p[MS_LPM + 4 * j] * (1.0f / 12.0f)), 0.4f);
    }
    for (k = 0; k < BLK; k++) {
        float x[2];
        if (io == 2)
            x[0] = L[k], x[1] = R[k];
        else
            x[0] = 0.5f * (L[k] + R[k]), x[1] = 0.5f * (L[k] - R[k]);
        for (j = 0; j < 2; j++) {
            if (!deact(s, MS_HPM + 4 * j))
                x[j] = bq_tick(&t->f[3 * j], 0, x[j]);
            if (!deact(s, MS_PQM + 4 * j))
                x[j] = bq_tick(&t->f[3 * j + 1], 0, x[j]);
            if (!deact(s, MS_LPM + 4 * j))
                x[j] = bq_tick(&t->f[3 * j + 2], 0, x[j]);
        }
        x[0] *= am, x[1] *= as;
        if (io == 1)
            L[k] = x[0] * pl, R[k] = x[1] * pr;
        else
            L[k] = (x[0] + x[1]) * pl, R[k] = (x[0] - x[1]) * pr;
    }
}

/* ---------------------------------------------------------------- Resonator (Surge's ResonatorEffect.cpp) */
/* Three of Surge's 12 dB filters a channel, in parallel, after the asymmetric shaper (the Polymoog's supply), each
 * band soft-clipped into the sum. Surge runs it at twice the rate; here at the voices' rate with their filters
 * (sfm_filter.c: the same caps as the voices'). Its lags (cutoff, resonance, gain) move once a block. */
enum { RS_F1, RS_R1, RS_G1, RS_MODE = 9, RS_GAIN, RS_MIX };
typedef struct {
    sfm_filt_t f[3][2];
    float cut[3], res[3], gain[3];
    int on;
} reson_t;

static void reson_run(int s, reson_t *r, float *L, float *R)
{
    static const float LO[3] = {-34.4936f, -6.6305f, 21.23265f}, HI[3] = {-6.6305f, 21.23265f, 49.09578f};
    static const float RESCOMP[4] = {0.75f, 0.9f, 0.9f, 0.75f};
    const float *p = P(s);
    float in[2][BLK], b[3][2][BLK], g = db_to_linear(p[RS_GAIN]);
    int mode = (int)p[RS_MODE], e, c, k, type, sub = ST_DRIVEN;
    if (mode < 0 || mode > 3)
        mode = 1;
    type = mode == 0 ? FT_LP12 : mode == 3 ? FT_HP12 : FT_BP12;
    if (type == FT_BP12)
        sub = 3;                        /* st_bp12_LegacyDriven */
    for (e = 0; e < 3; e++) {
        float cu = f_clamp(p[RS_F1 + 3 * e], LO[e], HI[e]), re = p[RS_R1 + 3 * e], ga = p[RS_G1 + 3 * e];
        if (!fext(s, RS_R1 + 3 * e))
            re = f_clamp(re, 0.0f, 1.0f);
        ga = f_max(0.0f, ga), ga = ga * ga * ga;
        if (!r->on)
            r->cut[e] = cu, r->res[e] = re, r->gain[e] = ga;
        else                            /* Surge's lag (0.004 a sample) over a block */
            r->cut[e] += (cu - r->cut[e]) * 0.12f, r->res[e] += (re - r->res[e]) * 0.12f,
                r->gain[e] += (ga - r->gain[e]) * 0.12f;
        for (c = 0; c < 2; c++)
            SFM_FAR(filt_set)(&r->f[e][c], type, sub, r->cut[e], r->res[e] * RESCOMP[mode]);
    }
    r->on = 1;
    for (k = 0; k < BLK; k++) {
        in[0][k] = SFM_FAR(ws_tick)(WS_ASYM, 0.5f * L[k], 1.0f);   /* (Surge's upsampler halves the level) */
        in[1][k] = SFM_FAR(ws_tick)(WS_ASYM, 0.5f * R[k], 1.0f);
    }
    for (e = 0; e < 3; e++)
        for (c = 0; c < 2; c++) {
            for (k = 0; k < BLK; k++)
                b[e][c][k] = in[c][k];
            SFM_FAR(filt_block)(&r->f[e][c], b[e][c]);
        }
    {
        float g0 = r->gain[0], g1 = mode == 2 ? -r->gain[1] : r->gain[1], g2 = r->gain[2];
        for (c = 0; c < 2; c++)
            for (k = 0; k < BLK; k++) {
                float m = soft_ws(b[0][c][k] * g0);
                m = soft_ws(m + b[1][c][k] * g1);
                in[c][k] = soft_ws(m + b[2][c][k] * g2) * g;
            }
    }
    mix_block(L, R, in[0], in[1], p[RS_MIX]);
}

/* ---------------------------------------------------------------- Combulator (Surge's CombulatorEffect.cpp) */
/* Three of Surge's combs a channel (Coeff_COMB, extended: feedback the square root of FEEDBACK's, up to +-1), their
 * input the effect's halved (Surge's upsampler) plus noise shaped by the input's envelope; band 2 and 3 panned, the sum
 * soft-clipped, then its tone filters (two octaves under their settings: Surge sets them so and runs them after
 * decimating). Surge runs it at twice the rate with 12-tap sinc reads of lines up to 1.5 s; here at 44.1 kHz, linear
 * reads of 16-bit lines of CB_N (8192: down to 5.4 Hz) or less, as the arena allows. */
enum { CB_NOISE, CB_F1, CB_F2, CB_F3, CB_FB, CB_TONE, CB_G1, CB_G2, CB_G3, CB_PAN2, CB_PAN3, CB_MIX };
#define CB_N 8192
typedef struct {
    int16_t *line[3][2];
    int n, wp;
    float dt[3], gain[3], fb, env[2];
    bq_t lp, hp;
    int on;
} comb_t;

SFM_COLD static void *comb_new(int s)
{
    comb_t *c;
    int n = CB_N, e, k;
    uint32_t room = ar_left() > sizeof(comb_t) + 64u ? ar_left() - sizeof(comb_t) - 64u : 0u;
    while (n > 512 && (uint32_t)n * 12u > room)
        n >>= 1;
    if ((uint32_t)n * 12u > room)
        return 0;
    c = (comb_t *)ar_take(sizeof *c);
    for (e = 0; e < 3; e++)
        for (k = 0; k < 2; k++)
            c->line[e][k] = (int16_t *)ar_take((uint32_t)n * 2u);
    c->n = n;
    (void)s;
    return c;
}

static void pan_law(float pan, float *l, float *r)   /* Surge's table (4096 entries), its index as Surge takes it */
{
    int i = (int)((f_clamp(pan, -1.0f, 1.0f) + 1.0f) * (4095.0f / 2.0f)) & 4095;
    float a = (float)i * (1.0f / 4095.0f) * 1.5707963f;
    *l = f_sqrt((1.5707963f - a) * (1.0f / 1.5707963f) * f_cos_turn(a * (1.0f / PI2F)));
    *r = f_sqrt(a * f_sin_turn(a * (1.0f / PI2F)) * (1.0f / 1.5707963f));
}

static void comb_run(int s, comb_t *c, float *L, float *R)
{
    const float *p = P(s);
    float wL[BLK], wR[BLK], dt[3], ga[3], pn[3][2], fb = p[CB_FB], nm = f_clamp(p[CB_NOISE], 0.0f, 1.0f) * 3.0f;
    float fbs, mx = (float)(c->n - 4);
    const float envA = 0.97933f;        /* 0.01 over 5 ms (attack and release alike, as Surge's) */
    int e, k, n = c->n, m = n - 1;
    for (e = 0; e < 3; e++) {
        float f = p[CB_F1], g = f_clamp(p[CB_G1 + e], 0.0f, 2.0f);
        if (e)
            f = fext(s, CB_F1 + e) ? p[CB_F1 + e] : p[CB_F1] + p[CB_F1 + e];
        dt[e] = f_clamp(SFM_SR / (440.0f * f_exp2(f * (1.0f / 12.0f))), 2.0f, mx);
        ga[e] = g * g * g;
    }
    fb = f_clamp(fb, -1.0f, 1.0f);
    fbs = (fb < 0.0f ? -1.0f : 1.0f) * f_sqrt(f_abs(fb));
    if (!c->on) {
        for (e = 0; e < 3; e++)
            c->dt[e] = dt[e], c->gain[e] = ga[e];
        c->fb = fbs, c->on = 1;
    }
    pn[0][0] = pn[0][1] = 1.0f;         /* band 1 in the middle (0.59 / 0.59); 2 and 3 by Surge's law, over 0.59 */
    for (e = 1; e < 3; e++) {
        pan_law(p[CB_PAN2 + e - 1], &pn[e][0], &pn[e][1]);
        pn[e][0] *= 1.0f / 0.59f, pn[e][1] *= 1.0f / 0.59f;
    }
    for (k = 0; k < BLK; k++) {
        float in[2] = {0.5f * L[k], 0.5f * R[k]}, ml = 0.0f, mr = 0.0f;
        int ch;
        for (ch = 0; ch < 2; ch++) {    /* the envelope (Surge's) and the noise it scales */
            float v = in[ch], ev = c->env[ch];
            ev = envA * (ev - v) + v;
            c->env[ch] = ev;
            in[ch] += nm * ev * rand11();
        }
        for (e = 0; e < 3; e++) {
            float rp = (float)c->wp - c->dt[e], fr, a, b, ol, orr, gg = c->gain[e];
            int i0;
            if (rp < 0.0f)
                rp += (float)n;
            i0 = (int)rp;
            fr = rp - (float)i0;
            a = (float)c->line[e][0][i0 & m], b = (float)c->line[e][0][(i0 + 1) & m];
            ol = (a + (b - a) * fr) * Q16_INV;
            a = (float)c->line[e][1][i0 & m], b = (float)c->line[e][1][(i0 + 1) & m];
            orr = (a + (b - a) * fr) * Q16_INV;
            c->line[e][0][c->wp] = q16z(softclip(in[0] + ol * c->fb));
            c->line[e][1][c->wp] = q16z(softclip(in[1] + orr * c->fb));
            ml += ol * gg * pn[e][0];
            mr += orr * gg * pn[e][1];
        }
        c->wp = (c->wp + 1) & m;
        wL[k] = soft_ws(ml), wR[k] = soft_ws(mr);
    }
    for (e = 0; e < 3; e++)             /* Surge's lags (0.004 a sample) over a block */
        c->dt[e] += (dt[e] - c->dt[e]) * 0.12f, c->gain[e] += (ga[e] - c->gain[e]) * 0.12f;
    c->fb += (fbs - c->fb) * 0.12f;
    if (!deact(s, CB_TONE)) {
        float t = f_clamp(p[CB_TONE], -1.0f, 1.0f), hpc = -33.0f, lpc = 67.0f;
        if (t > 0.0f)
            hpc = t * (67.0f + 33.0f) - 33.0f;
        else
            lpc = -t * (-12.0f - 67.0f) + 67.0f;
        bq_lp(&c->lp, omega(lpc * (1.0f / 12.0f) - 2.0f), 0.707f);
        bq_hp(&c->hp, omega(hpc * (1.0f / 12.0f) - 2.0f), 0.707f);
        bq_block(&c->lp, wL, wR);
        bq_block(&c->hp, wL, wR);
    }
    mix_block(L, R, wL, wR, p[CB_MIX]);
}

/* ---------------------------------------------------------------- Exciter (Surge's chowdsp ExciterEffect.cpp) */
/* The input times DRIVE, high-passed at TONE, times its level (a diode-like detector: one for both channels, as
 * Surge's, which feeds it the left then the right), through tanh; added to the dry by MIX. Surge runs it at twice the
 * rate (its upsampler halving the level): here each sample twice, the input held, the two averaged. */
enum { EX_DRIVE, EX_TONE, EX_ATT, EX_REL, EX_MIX };
typedef struct {
    bq_t hp;
    float z;
} excite_t;

static inline float tanh_f(float x)
{
    float e;
    x = f_clamp(x, -9.0f, 9.0f);
    e = f_exp2(2.8853901f * x);
    return (e - 1.0f) / (e + 1.0f);
}

static void excite_run(int s, excite_t *x, float *L, float *R)
{
    const float *p = P(s);
    float tone = f_clamp(p[EX_TONE], 0.0f, 1.0f), cut, drive, att, rel, ta, tr, mix = f_clamp(p[EX_MIX], 0.0f, 1.0f);
    int k, o;
    cut = f_clamp(500.0f * f_pow(20.0f, tone), 10.0f, 0.48f * SFM_SR);
    bq_hp(&x->hp, cut * PI2F * SFM_SR_INV * 0.5f, 0.7071f);   /* (set for twice the rate, as Surge's) */
    drive = 8.0f * f_pow(f_clamp(p[EX_DRIVE], 0.0f, 1.0f), 1.5f) * f_pow(0.2f, 1.0f - tone);
    att = f_clamp(f_exp2(6.6438562f * p[EX_ATT]), 2.5f, 40.0f);
    rel = f_clamp(10.0f * f_exp2(6.6438562f * p[EX_REL]), 25.0f, 400.0f);
    /* exp(-2 pi 1000 / 44100 / ms): Surge's time constants, from the base rate though run at twice it */
    ta = f_exp2(-0.20554f / att), tr = f_exp2(-0.20554f / rel);
    for (k = 0; k < BLK; k++) {
        float il = 0.5f * drive * L[k], ir = 0.5f * drive * R[k], sl = 0.0f, sr = 0.0f;
        for (o = 0; o < 2; o++) {
            float l = bq_tick(&x->hp, 0, il), r = bq_tick(&x->hp, 1, ir), d, lv;
            d = 5.0f * (f_exp2(2.7856f * l) - 1.0f);      /* 25 * 0.2 * (exp(0.05 / 0.0259 x) - 1) */
            x->z = d + (d > x->z ? ta : tr) * (x->z - d);
            lv = x->z;
            sl += tanh_f(l) * lv;
            d = 5.0f * (f_exp2(2.7856f * r) - 1.0f);
            x->z = d + (d > x->z ? ta : tr) * (x->z - d);
            sr += tanh_f(r) * x->z;
        }
        L[k] += 0.5f * sl * mix, R[k] += 0.5f * sr * mix;
    }
}

/* ---------------------------------------------------------------- Neuron (Surge's chowdsp NeuronEffect.cpp) */
/* A gated recurrent unit a channel, its past output read back through a short delay (a comb, tuned by COMB FREQ and
 * SEPARATION, the LFO moving it); then a 5.6 Hz high pass, the makeup gain, the width and the gain. Surge runs it at
 * four times the rate (its two upsamplers each halving the level: the input a quarter): here too, each sample four
 * times, the input held, the four averaged (its recurrence is a one-pole filter a step: at 44.1 kHz it is 9 dB dull). Its LFO
 * (sst FXModControl) is stepped four times a sample against a block's interpolation; here it moves across each block
 * as written. */
enum { NE_DRIVE, NE_SQUASH, NE_STAB, NE_ASYM, NE_BIAS, NE_FREQ, NE_SEP, NE_WAVE, NE_RATE, NE_DEPTH, NE_WIDTH, NE_GAIN };
#define NE_N 2048                       /* (at four times the rate: COMB FREQ's lowest, LFO at 1.5, 1,535) */
typedef struct {
    float line[2][NE_N];
    int wp;
    float y[2], wf, wh, uf, uh, bf, d[2], ph, lfo;
    bq_t dc;
    int on;
} neuron_t;

static inline float sigm(float x) { return 1.0f / (1.0f + f_exp2(-1.4426950f * f_clamp(x, -60.0f, 60.0f))); }

static void neuron_run(int s, neuron_t *n, float *L, float *R)
{
    const float *p = P(s);
    float wf = f_clamp(p[NE_SQUASH], 0.0f, 1.0f) * 20.0f, whc = f_clamp(p[NE_DRIVE], 0.0f, 1.0f);
    float wh = db_to_linear(whc), uf = f_clamp(p[NE_STAB], 0.0f, 1.0f) * 5.0f;
    float uh = f_clamp(p[NE_ASYM], 0.0f, 1.0f) * 0.9f, bfc = f_clamp(p[NE_BIAS], 0.0f, 1.0f), bf = bfc * 6.0f - 1.0f;
    float d[2], lfo0, lfo1, depth = f_clamp(p[NE_DEPTH], 0.0f, 2.0f), mk;
    int k, c;
    d[0] = 2.0f * SFM_SR / (PI2F * 440.0f * f_exp2(p[NE_FREQ] * (1.0f / 12.0f)));
    d[1] = 2.0f * SFM_SR / (PI2F * 440.0f * f_exp2((p[NE_FREQ] + p[NE_SEP]) * (1.0f / 12.0f)));
    if (deact(s, NE_RATE))              /* off: RATE places the phase (its range -8..10) */
        n->ph = f_clamp((p[NE_RATE] + 8.0f) * (1.0f / 18.0f), 0.0f, 1.0f);
    else
        n->ph += env_rate(-f_clamp(p[NE_RATE], -8.0f, 10.0f)) * ts_rate(FL(s, NE_RATE));
    n->ph -= f_floor(n->ph);
    lfo1 = depth * ph_wave((int)p[NE_WAVE], n->ph);
    if (!n->on) {
        n->wf = wf, n->wh = wh, n->uf = uf, n->uh = uh, n->bf = bf, n->d[0] = d[0], n->d[1] = d[1], n->lfo = lfo1;
        n->on = 1;
    }
    lfo0 = n->lfo;
    /* (Surge's smoothing: 200 steps at four times the rate, 50 samples: 0.64 of the way a block) */
    n->wf += (wf - n->wf) * 0.64f, n->wh += (wh - n->wh) * 0.64f, n->uf += (uf - n->uf) * 0.64f;
    n->uh += (uh - n->uh) * 0.64f, n->bf += (bf - n->bf) * 0.64f;
    for (c = 0; c < 2; c++)
        n->d[c] += (d[c] - n->d[c]) * 0.64f;
    for (k = 0; k < BLK; k++) {
        float lv = 1.0f + 0.5f * (lfo0 + (lfo1 - lfo0) * (float)k * BLK_INV);
        float x0 = 0.25f * L[k], x1 = 0.25f * R[k], a0 = 0.0f, a1 = 0.0f;
        int o;
        for (o = 0; o < 4; o++) {
            for (c = 0; c < 2; c++) {
                float x = c ? x1 : x0, yp = n->y[c], f, out, dt, rp, fr, *ln = n->line[c];
                int i0;
                f = sigm(n->wf * x + n->uf * yp + n->bf);
                out = f * yp + (1.0f - f) * tanh_f(n->wh * x + n->uh * f * yp);
                ln[n->wp] = out;
                dt = f_clamp(n->d[c] * lv, 0.0f, (float)NE_N - 2.0f);   /* 0: the sample just written */
                rp = (float)n->wp - dt;
                if (rp < 0.0f)
                    rp += (float)NE_N;
                i0 = (int)rp;
                fr = rp - (float)i0;
                n->y[c] = ln[i0 & (NE_N - 1)] + (ln[(i0 - 1) & (NE_N - 1)] - ln[i0 & (NE_N - 1)]) * fr;
                if (c)
                    a1 += out;
                else
                    a0 += out;
            }
            n->wp = (n->wp + 1) & (NE_N - 1);
        }
        L[k] = 0.25f * a0, R[k] = 0.25f * a1;
    }
    n->lfo = lfo1;
    bq_hp(&n->dc, 35.0f * SFM_SR_INV, 0.707f);   /* (Surge's coeff_HP(35 / samplerate): an omega of that, 5.6 Hz) */
    bq_block(&n->dc, L, R);
    mk = (f_exp2(-0.11898f * 1.4426950f * whc) + 1.0f) * (6.0f * f_pow(bfc, 7.5f) + 0.9f);
    for (k = 0; k < BLK; k++)
        L[k] *= mk, R[k] *= mk;
    width_block(L, R, p[NE_WIDTH]);
    mk = db_to_linear(p[NE_GAIN]);
    for (k = 0; k < BLK; k++)
        L[k] *= mk, R[k] *= mk;
}

/* ---------------------------------------------------------------- CHOW (Surge's chowdsp CHOWEffect.cpp) */
/* Above THRESHOLD (below its negative with FLIP) the level rises 1/RATIO as fast; then a makeup gain and MIX. Surge
 * runs it at four times the rate, its input a quarter and its output four times: the same, here at 44.1 kHz, as a
 * threshold four times higher (the knee alone aliases more). */
enum { CW_THRESH, CW_RATIO, CW_FLIP, CW_MIX };
typedef struct {
    float th, ra;
    int on;
} chow_t;

static void chow_run(int s, chow_t *c, float *L, float *R)
{
    const float *p = P(s);
    float thdb = f_clamp(p[CW_THRESH], -96.0f, 0.0f), th = 4.0f * db_to_linear(thdb), ra = f_clamp(p[CW_RATIO], 1.0f, 20.0f);
    float mk = db_to_linear((thdb / 12.0f) * (1.0f / ra - 1.0f) - 1.0f), wL[BLK], wR[BLK], ir;
    int k, flip = p[CW_FLIP] > 0.5f;
    if (!c->on)
        c->th = th, c->ra = ra, c->on = 1;
    c->th += (th - c->th) * 0.12f, c->ra += (ra - c->ra) * 0.12f;
    th = c->th, ir = 1.0f / c->ra;
    for (k = 0; k < BLK; k++) {
        float l = L[k], r = R[k];
        if (!flip) {
            if (l > th) l = th + (l - th) * ir;
            if (r > th) r = th + (r - th) * ir;
        } else {
            if (l < -th) l = -th + (l + th) * ir;
            if (r < -th) r = -th + (r + th) * ir;
        }
        wL[k] = l * mk, wR[k] = r * mk;
    }
    mix_block(L, R, wL, wR, p[CW_MIX]);
}

/* ---------------------------------------------------------------- Treemonster (sst-effects TreemonsterCore.h) */
/* A pitch found from the input's rising zero crossings (above the threshold, after its own low and high cuts) plays
 * a sine, ring modulated with the input; its envelope scales the sine (both channels by the left's, as Surge). */
enum { TM_THRESH, TM_SPEED, TM_HP, TM_LP, TM_PITCH, TM_RING, TM_WIDTH, TM_MIX };
typedef struct {
    bq_t hp, lp;
    float r[2], i[2], len[2], tgt[2], sm[2], last[2], env[2];
    int first[2], on;
} tree_t;

static void tree_run(int s, tree_t *t, float *L, float *R)
{
    const float *p = P(s);
    float tb[2][BLK], wL[BLK], wR[BLK], es[2][BLK], e0[BLK];
    float thr = db_to_linear(f_clamp(p[TM_THRESH], -96.0f, 0.0f)), qs = f_clamp(p[TM_SPEED], 0.0f, 1.0f), speed;
    float tp = f_exp2(p[TM_PITCH] * (1.0f / 12.0f)), rm = f_clamp(p[TM_RING], 0.0f, 1.0f);
    const float envA = 0.97933f, envR = 0.99979f;   /* 0.01 over 5 ms and 500 ms at 44.1 kHz */
    int c, k;
    if (!t->on) {
        for (c = 0; c < 2; c++)
            t->len[c] = t->tgt[c] = t->sm[c] = 100.0f, t->first[c] = 1, t->env[c] = 0.0f, t->last[c] = 0.0f;
        t->r[0] = 0.0f, t->i[0] = -1.0f, t->r[1] = 1.0f, t->i[1] = 0.0f;
        t->on = 1;
    }
    for (k = 0; k < BLK; k++)
        tb[0][k] = L[k], tb[1][k] = R[k];
    if (!deact(s, TM_HP)) {
        bq_hp(&t->hp, omega(p[TM_HP] * (1.0f / 12.0f)), 0.707f);
        bq_block(&t->hp, tb[0], tb[1]);
    }
    if (!deact(s, TM_LP)) {
        bq_lp(&t->lp, omega(p[TM_LP] * (1.0f / 12.0f)), 0.707f);
        bq_block(&t->lp, tb[0], tb[1]);
    }
    qs *= qs * qs * qs;
    speed = 0.9999f - qs * 0.0999f / 128.0f;
    for (k = 0; k < 35; k++)            /* (a block's 48 kHz steps: 32 * 48000 / 44100, rounded up as Surge's loop) */
        for (c = 0; c < 2; c++)
            t->sm[c] = speed * t->sm[c] + (1.0f - speed) * t->tgt[c];
    for (c = 0; c < 2; c++) {           /* SurgeQuadrOsc::set_rate: the step, the vector made unit again */
        float w = PI2F / f_max(2.0f, t->sm[c]) * tp, dc, dsn, n;
        n = 1.0f / f_sqrt(t->r[c] * t->r[c] + t->i[c] * t->i[c]);
        t->r[c] *= n, t->i[c] *= n;
        cs(f_min(w, 3.1f), &dc, &dsn);
        for (k = 0; k < BLK; k++) {
            float v = c ? R[k] : L[k], e = t->env[c], lr = t->r[c], li = t->i[c];
            e = v > e ? envA * (e - v) + v : envR * (e - v) + v;
            t->env[c] = e;
            if (!c)
                e0[k] = e;
            if (t->last[c] < 0.0f && tb[c][k] >= 0.0f) {
                if (tb[c][k] > thr && t->len[c] > 16.0f) {
                    t->tgt[c] = t->len[c] > t->sm[c] * 10.0f ? t->sm[c] : t->len[c];
                    if (t->first[c])
                        t->sm[c] = t->len[c];
                    t->first[c] = 0;
                }
                t->len[c] = 0.0f;
            }
            t->r[c] = dc * lr - dsn * li, t->i[c] = dc * li + dsn * lr;
            es[c][k] = t->r[c];
            t->len[c] += 1.0f;
            t->last[c] = tb[c][k];
        }
    }
    for (k = 0; k < BLK; k++) {         /* the sine scaled by the envelope (the right's too by the left's: Surge's),
                                           faded to the sine times the input by RING MOD */
        float a = es[0][k] * e0[k], b = es[1][k] * e0[k];
        wL[k] = a + (es[0][k] * L[k] - a) * rm;
        wR[k] = b + (es[1][k] * R[k] - b) * rm;
    }
    width_block(wL, wR, p[TM_WIDTH]);
    mix_block(L, R, wL, wR, p[TM_MIX]);
}

/* ---------------------------------------------------------------- Waveshaper (WaveShaperEffect.cpp) */
enum { WV_PRELC, WV_PREHC, WV_SHAPE, WV_BIAS, WV_DRIVE, WV_POSTLC, WV_POSTHC, WV_GAIN, WV_MIX };
typedef struct {
    bq_t prelc, prehc, postlc, posthc;
} wshape_t;

static void wshape_run(int s, wshape_t *w, float *L, float *R)
{
    const float *p = P(s);
    float wL[BLK], wR[BLK], drive = db_to_linear(f_max(3.0f * ext(p[WV_DRIVE], fext(s, WV_DRIVE), 2.0f), -120.0f));
    float boost = db_to_linear(ext(p[WV_GAIN], fext(s, WV_GAIN), 2.0f)), bias = f_clamp(p[WV_BIAS], -1.0f, 1.0f);
    float (*ws)(int, float, float) = SFM_FAR(ws_tick);
    int k, shape = (int)p[WV_SHAPE];
    for (k = 0; k < BLK; k++)
        wL[k] = L[k], wR[k] = R[k];
    bq_hp(&w->prelc, omega(p[WV_PRELC] * (1.0f / 12.0f)), 0.707f);
    bq_lp(&w->prehc, omega(p[WV_PREHC] * (1.0f / 12.0f)), 0.707f);
    bq_hp(&w->postlc, omega(p[WV_POSTLC] * (1.0f / 12.0f)), 0.707f);
    bq_lp(&w->posthc, omega(p[WV_POSTHC] * (1.0f / 12.0f)), 0.707f);
    if (!deact(s, WV_PREHC))
        bq_block(&w->prehc, wL, wR);
    if (!deact(s, WV_PRELC))
        bq_block(&w->prelc, wL, wR);
    if (shape != WS_NONE)
        for (k = 0; k < BLK; k++) {
            wL[k] = ws(shape, 3.0f * wL[k] + bias, drive) * (1.0f / 3.0f);
            wR[k] = ws(shape, 3.0f * wR[k] + bias, drive) * (1.0f / 3.0f);
        }
    else                                /* no shape: Surge's 2x upsampler's halving stays (its x2 is in the shaper) */
        for (k = 0; k < BLK; k++)
            wL[k] *= 0.5f, wR[k] *= 0.5f;
    if (!deact(s, WV_POSTHC))
        bq_block(&w->posthc, wL, wR);
    if (!deact(s, WV_POSTLC))
        bq_block(&w->postlc, wL, wR);
    for (k = 0; k < BLK; k++)
        wL[k] *= boost, wR[k] *= boost;
    mix_block(L, R, wL, wR, p[WV_MIX]);
}

/* ---------------------------------------------------------------- Airwindows (AirWindowsEffect.cpp; sfm_aw.c)
 * The algorithm the slot's first parameter names, its state after this header in the arena. As Surge: blocks of 4
 * samples, each parameter eased toward its value (Surge's lag: from 0 at the start, 0.016 a sub-block), a whole one
 * given as is (its value over its largest). */
#define AW_SUB 4
typedef struct {
    const sfm_aw_t *a;
    float lag[FX_N - 2];
    float hd[2][30], hu[2][15];         /* a half-rate algorithm's half-band filters (Galactic, Chamber, Verbity) */
} airwin_t;

SFM_COLD static void *airwin_new(int s)
{
    const sfm_aw_t *a = sfm_aw_find((int)P0(s)[0]);
    airwin_t *t;
    if (!a)
        return 0;
    t = (airwin_t *)ar_take((uint32_t)sizeof(airwin_t) + a->size);
    if (t) {
        t->a = a;
        a->init(t + 1);
    }
    return t;
}

static void airwin_set(airwin_t *t, const float *p)
{
    const sfm_aw_t *a = t->a;
    int i;
    for (i = 0; i < a->np && i < FX_N - 2; i++) {
        if (i == a->int_p)
            a->set(t + 1, i, a->int_max > 0 ? f_clamp(p[1 + i], 0.0f, (float)a->int_max) / (float)a->int_max : 0.0f);
        else
            a->set(t + 1, i, t->lag[i]);
        t->lag[i] = t->lag[i] * (1.0f - 0.016f) + f_clamp(p[1 + i], 0.0f, 1.0f) * 0.016f;
    }
}

static void airwin_run(int s, airwin_t *t, float *L, float *R)
{
    const float *p = P(s);
    const sfm_aw_t *a = t->a;
    float oL[BLK], oR[BLK];
    int k;
    if (a->half) {                      /* at 22.05 kHz, the wet alone; the dry mixed here at the full rate */
        float dL[RHB], dR[RHB], wL[RHB], wR[RHB], e, wet;
        hb_down(t->hd[0], L, dL);
        hb_down(t->hd[1], R, dR);
        for (k = 0; k < RHB; k += AW_SUB / 2) {
            airwin_set(t, p);
            a->run(t + 1, dL + k, dR + k, wL + k, wR + k, AW_SUB / 2);
        }
        hb_up(t->hu[0], wL, oL);
        hb_up(t->hu[1], wR, oR);
        e = t->lag[a->half - 1];
        if (a->mix == 1) {              /* (Chamber, Verbity: "both at full volume", wet 2W and dry 2 - 2W, at most 1) */
            float dry = f_clamp(2.0f - 2.0f * e, 0.0f, 1.0f);
            wet = f_clamp(2.0f * e, 0.0f, 1.0f);
            for (k = 0; k < BLK; k++)
                L[k] = L[k] * dry + oL[k] * wet, R[k] = R[k] * dry + oR[k] * wet;
            return;
        }
        e = 1.0f - e;
        wet = 1.0f - e * e * e;         /* (Galactic's: 1 - (1 - E)^3) */
        for (k = 0; k < BLK; k++)
            L[k] += (oL[k] - L[k]) * wet, R[k] += (oR[k] - R[k]) * wet;
        return;
    }
    for (k = 0; k < BLK; k += AW_SUB) {
        airwin_set(t, p);
        a->run(t + 1, L + k, R + k, oL + k, oR + k, AW_SUB);
    }
    for (k = 0; k < BLK; k++)
        L[k] = oL[k], R[k] = oR[k];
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

SFM_COLD static void *fx_new(int s, int t, int n)   /* (n: a delay's or a frequency shifter's line) */
{
    void *st = 0;
    switch (t) {
    case 1: st = delay_new(n); break;
    case 3: st = ar_take(sizeof(phaser_t)); break;
    case 5: st = ar_take(sizeof(dist_t)); break;
    case 6: st = ar_take(sizeof(eq_t)); break;
    case 8: st = ar_take(sizeof(cond_t)); break;
    case 9:
        st = ar_take(sizeof(chorus_t));
        if (st)
            chorus_init((chorus_t *)st);
        break;
    case FXT_ROTARY: st = ar_take(sizeof(rotary_t)); break;
    case FXT_FREQSHIFT: st = fshift_new(n); break;
    case FXT_FLANGER: st = ar_take(sizeof(flanger_t)); break;
    case FXT_RINGMOD: st = ar_take(sizeof(ringmod_t)); break;
    case FXT_GEQ: st = ar_take(sizeof(geq_t)); break;
    case FXT_WAVESHAPER: st = ar_take(sizeof(wshape_t)); break;
    case FXT_MSTOOL: st = ar_take(sizeof(mstool_t)); break;
    case FXT_RESONATOR: st = ar_take(sizeof(reson_t)); break;
    case FXT_COMBULATOR: st = comb_new(s); break;
    case FXT_EXCITER: st = ar_take(sizeof(excite_t)); break;
    case FXT_NEURON: st = ar_take(sizeof(neuron_t)); break;
    case FXT_CHOW: st = ar_take(sizeof(chow_t)); break;
    case FXT_TREEMONSTER: st = ar_take(sizeof(tree_t)); break;
    case FXT_AIRWIN: st = airwin_new(s); break;
    default: break;
    }
    return st;
}

void fx_arena(void *base, uint32_t bytes)
{
    ar_base = ar_at = (uint8_t *)base;
    ar_end = base ? ar_base + bytes : ar_base;
    for (int s = 0; s < 16; s++)
        sig_types[s] = -1, slot[s].type = 0, slot[s].st = 0;
}

static int sig_now[16];                 /* the lines' lengths then, at the times as set */
static int sig_got[16];                 /* what they got */
static int sig_tight;                   /* the lines got no more than that */

static uint32_t rev_mem(int s, int type, float k) { return type == FXT_REVERB1 ? rev_full(s, k) : rev2_full(s, k); }

/* The arena's layout for the patch (the render, at a load or an edit): kept while the effects, their order and the
 * lines' lengths stay; else built again (the lines start silent). comb: bytes for the comb filters first, given to
 * *comb (0 when they do not fit). Returns 1 when built again.
 * The effects of a fixed size come first. The delays' and frequency shifters' lines are a power of two over their
 * times, for a tempo of 60 at the slowest, when the reverbs at their full size fit too. When they do not, a line is as
 * long as its time now and a twentieth, or longer in what is left over (built again at the next edit that asks
 * for more); and when even that is too much, each reverb keeps at least two fifths of its
 * lines (a smaller room) and the longest delays play at half their time, or a quarter. */
SFM_COLD int fx_layout(int force, uint32_t comb_bytes, void **comb)
{
    int s, same = !force, tight;
    int t[16], need[16], now[16], got[16], k;
    uint32_t full = 0, tonow = 0, rfull = 0, rleast = 0, lines, left;
    for (s = 0; s < 16; s++) {
        t[s] = slot_on(s);
        need[s] = now[s] = 0;
        if (t[s] == FXT_DELAY)
            need[s] = line_need(delay_secs(s, 1)), now[s] = line_len(delay_secs(s, 0), 1.05f);
        else if (t[s] == FXT_FREQSHIFT)
            need[s] = line_need(f_exp2(f_min(P0(s)[FS_TIME] + ts_room(s, FS_TIME), 2.0f))),
            now[s] = line_len(f_exp2(f_min(P0(s)[FS_TIME], 2.0f)) * ts_time(FL(s, FS_TIME)), 1.05f);
        else if (t[s] == FXT_AIRWIN)
            need[s] = (int)P0(s)[0];
        if (t[s] != sig_types[s] || need[s] > sig_need[s] || (t[s] == FXT_AIRWIN && need[s] != sig_need[s]) ||
            (sig_tight && now[s] > sig_now[s] + (sig_now[s] >> 5) && now[s] > sig_got[s]))
            same = 0;                   /* (another Airwindows algorithm: its state anew) */
    }
    if (same)
        return 0;
    ar_at = ar_base;
    *comb = comb_bytes ? ar_take(comb_bytes) : 0;
    for (s = 0; s < 16; s++) {
        sig_types[s] = t[s], sig_need[s] = need[s], sig_now[s] = got[s] = now[s];
        slot[s].type = 0, slot[s].st = 0;
        if (t[s] == FXT_REVERB1 || t[s] == FXT_REVERB2) {
            rfull += rev_mem(s, t[s], 1.0f), rleast += rev_mem(s, t[s], 0.4f);
        } else if (t[s] == FXT_DELAY || t[s] == FXT_FREQSHIFT) {
            uint32_t st = (uint32_t)(t[s] == FXT_DELAY ? sizeof(delay_t) : sizeof(fshift_t)) + 80u;
            full += (uint32_t)need[s] * 4u + st, tonow += (uint32_t)now[s] * 4u + st;
        } else if (t[s]) {
            slot[s].st = fx_new(s, t[s], 0);
            slot[s].type = slot[s].st ? t[s] : 0;
        }
    }
    left = ar_left();
    tight = full + rfull > left;
    sig_tight = tight;
    lines = left > rleast ? left - rleast : 0u;   /* what the lines share at most */
    while (tight && tonow > lines) {    /* the longest line halved, with room over half its time */
        int m = 0;
        for (s = 1; s < 16; s++)
            if (got[s] > got[m])
                m = s;
        if (got[m] < 4096)
            break;
        k = got[m] / 2 - 512;
        got[m] -= k, tonow -= (uint32_t)k * 4u;
    }
    if (tight && left > tonow + rfull) {    /* what no one needs now: the lines longer, for a slower tempo */
        float k1 = (float)(left - rfull) / (float)tonow;
        for (s = 0; s < 16; s++) {
            k = (int)((float)got[s] * k1);
            got[s] = k < need[s] ? k : need[s];
        }
    }
    for (s = 0; s < 16; s++)
        if (t[s] == FXT_DELAY || t[s] == FXT_FREQSHIFT) {
            sig_got[s] = tight ? got[s] : need[s];
            slot[s].st = fx_new(s, t[s], sig_got[s]);
            slot[s].type = slot[s].st ? t[s] : 0;
        }
    left = ar_left();
    for (s = 0; s < 16; s++)
        if (t[s] == FXT_REVERB1 || t[s] == FXT_REVERB2) {   /* each its share by size, what is over included */
            uint32_t w = rev_mem(s, t[s], left < rfull ? 0.4f : 1.0f);
            uint32_t room = (uint32_t)((float)left * ((float)w / (float)(left < rfull ? rleast : rfull))) & ~7u;
            slot[s].st = t[s] == FXT_REVERB1 ? rev_new(s, room) : rev2_new(s, room);
            slot[s].type = slot[s].st ? t[s] : 0;
        }
    return 1;
}

/* each slot's time: the longest block since sfm_fx_ticks last read it (the clock's ticks; the debug log's "fx slot") */
void fx_set_clock(uint32_t (*ticks)(void)) { fx_clock = ticks; }
uint32_t sfm_fx_ticks(int s, int *type)
{
    uint32_t t = fx_pk[s & 15];
    fx_pk[s & 15] = 0;
    *type = slot[s & 15].type;
    return t;
}

static void fx_run1(int s, float *L, float *R);
static void fx_run(int s, float *L, float *R)
{
    uint32_t t0, d;
    if (!fx_clock) {
        fx_run1(s, L, R);
        return;
    }
    t0 = fx_clock();
    fx_run1(s, L, R);
    d = (fx_clock() - t0) & 0xFFFFFFu;
    if (d > fx_pk[s])
        fx_pk[s] = d;
}

static void fx_run1(int s, float *L, float *R)
{
    switch (slot[s].type) {
    case 1: delay_run(s, (delay_t *)slot[s].st, L, R); break;
    case 2: rev_run(s, (rev_t *)slot[s].st, L, R); break;
    case 3: phaser_run(s, (phaser_t *)slot[s].st, L, R); break;
    case 5: dist_run(s, (dist_t *)slot[s].st, L, R); break;
    case 6: eq_run(s, (eq_t *)slot[s].st, L, R); break;
    case 8: cond_run(s, (cond_t *)slot[s].st, L, R); break;
    case 9: chorus_run(s, (chorus_t *)slot[s].st, L, R); break;
    case FXT_ROTARY: rotary_run(s, (rotary_t *)slot[s].st, L, R); break;
    case FXT_FREQSHIFT: fshift_run(s, (fshift_t *)slot[s].st, L, R); break;
    case FXT_REVERB2: rev2_run(s, (rev2_t *)slot[s].st, L, R); break;
    case FXT_FLANGER: flanger_run(s, (flanger_t *)slot[s].st, L, R); break;
    case FXT_RINGMOD: ringmod_run(s, (ringmod_t *)slot[s].st, L, R); break;
    case FXT_GEQ: geq_run(s, (geq_t *)slot[s].st, L, R); break;
    case FXT_WAVESHAPER: wshape_run(s, (wshape_t *)slot[s].st, L, R); break;
    case FXT_MSTOOL: mstool_run(s, (mstool_t *)slot[s].st, L, R); break;
    case FXT_RESONATOR: reson_run(s, (reson_t *)slot[s].st, L, R); break;
    case FXT_COMBULATOR: comb_run(s, (comb_t *)slot[s].st, L, R); break;
    case FXT_EXCITER: excite_run(s, (excite_t *)slot[s].st, L, R); break;
    case FXT_NEURON: neuron_run(s, (neuron_t *)slot[s].st, L, R); break;
    case FXT_CHOW: chow_run(s, (chow_t *)slot[s].st, L, R); break;
    case FXT_TREEMONSTER: tree_run(s, (tree_t *)slot[s].st, L, R); break;
    case FXT_AIRWIN: airwin_run(s, (airwin_t *)slot[s].st, L, R); break;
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
        ret = amp_to_linear(fm_ret[i]);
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
