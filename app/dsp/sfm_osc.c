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
 *  Window   WindowOscillator.cpp: a grain of the patch's wavetable at each cycle, read at the formant's rate, times one
 *           of Surge's nine windows (windows.wt), both through its 8-tap int16 sinc; at 1x (Surge: 2x).
 *  Alias    AliasOscillator.cpp: its 8-bit phase, mask, threshold and waves, bit crushing, FM; at 1x (Surge: 2x).
 *
 * Unison follows sst-basic-blocks' UnisonSetup (detune spread, pan law, 1/sqrt(n)), at most SFM_UNI voices; drift is
 * its DriftLFO. Surge XT is Copyright 2018-2024 its authors (and 2004-2018 Claes Johanson, Vember Audio). */
#include "sfm_dsp.h"

#define PI2 6.28318530718f

int osc_played_type(int t, int has_table)
{
    switch (t) {
    case OT_CLASSIC: case OT_SINE: case OT_FM2: case OT_FM3: case OT_MODERN: case OT_SHNOISE: case OT_ALIAS:
        return t;
    case OT_WAVETABLE: case OT_WINDOW:
        return has_table ? t : OT_CLASSIC;
    case OT_AUDIOIN:
        return -1;                      /* no audio input: silent */
    default:
        return OT_CLASSIC;              /* wavetable, window, string, twist, alias: a saw stands in (LIM_*) */
    }
}

/* Once a block (a voice's pitch, its unison place, a wavetable's frame): flash code, called from the RAM code through
 * SFM_FAR, so that RAM keeps only the sample loops (f_exp2 and the rest are inlined wherever they are used). */
__attribute__((noinline)) static float pitch_dp_far(float pitch)       /* periods per sample */
{
    float dp = 440.0f * f_exp2((pitch - 69.0f) * (1.0f / 12.0f)) * SFM_SR_INV;
    return dp > 0.45f ? 0.45f : dp;
}
#define pitch_dp(p) SFM_FAR(pitch_dp_far)(p)

__attribute__((noinline)) static float exp2_far(float x) { return f_exp2(x); }

__attribute__((noinline)) static float uni_att(int n) { return n == 1 ? 1.0f : f_rsqrt((float)n); }

static int uni_count(int type, sfm_oscp_t q)
{
    int n;
    if (SFM_OSC_TABLE(type) && (q.wt->flags & WTF_SAMPLE) && q.dt[O_P6] == 1)
        return 1;                       /* SAMPLE_PLAY_COUNT: the voices are plays */
    if (type != OT_CLASSIC && type != OT_MODERN && type != OT_SINE && type != OT_WAVETABLE && type != OT_ALIAS &&
        type != OT_WINDOW)
        return 1;
    n = (int)q.p[O_P6];
    return n < 1 ? 1 : n > SFM_UNI ? SFM_UNI : n;
}

/* ================================================================ Wavetable (WavetableOscillator.cpp)
 * Surge's: a step at each of the table's samples, its level the morphed frames' (deform*), skewed and saturated
 * (distort_level), band-limited, then integrated with a slight leak. SurgeFM band-limits each step with a polyBLEP
 * at 1x (Surge: a windowed sinc at 2x), and picks the mipmap from the pitch and the formant so that a sample has
 * one step at most. The morph's lag takes its modulation too (Surge's, in 1.4 mode, the unmodulated value only). */
static void wt_frame_pos(const sfm_wtr_t *w, float morph, int nointerp, int legacy, float *ipol,
                         int *tid)
{
    float shape = morph * ((float)w->frames - 1.0f + (float)nointerp) * 0.99999f;
    int id = (int)shape, hi = w->frames - 2 + nointerp;
    if (shape < 0.0f)
        id = 0;
    *ipol = legacy ? shape - (float)id : shape;
    *tid = id < 0 ? 0 : id > hi ? (hi < 0 ? 0 : hi) : id;
}

static void wt_start(sfm_osc_t *o, sfm_oscp_t q, int retrig)
{
    const sfm_wtr_t *w = q.wt;
    int nointerp = !(q.fl[O_P0] & PF_EXT), legacy = !(q.dt[O_P0] & 1), i, tid, plays = 1;
    float ipol, a = f_clamp(q.p[O_P2], 0.0f, 1.0f);
    o->w_shape = q.p[O_P0];
    o->w_vskew = f_clamp(q.p[O_P1], -1.0f, 1.0f);
    o->w_hskew = f_clamp(q.p[O_P4], -1.0f, 1.0f);
    o->w_clip = -8.0f * a * a * a;
    o->w_skew = 0.0f;
    o->w_form = f_max(0.0f, q.p[O_P3]);
    o->w_hpf = 1.0f;
    o->w_first = 1;
    wt_frame_pos(w, f_clamp(o->w_shape, 0.0f, 1.0f), nointerp, legacy, &ipol, &tid);
    if (w->flags & WTF_SAMPLE) {
        ipol = 0.0f, tid -= 1;
        if (q.dt[O_P6] == 1)
            plays = (int)f_clamp(q.p[O_P6], 1.0f, 16.0f);
        if (w->flags & WTF_LOOP)
            plays = 1000000;
    }
    o->w_ipol = o->w_lipol = ipol;
    for (i = 0; i < SFM_UNI; i++) {
        sfm_uni_t *u = &o->u[i];
        u->ph = 0.0f;
        u->sync_ph = (float)tid;
        u->tf = (float)plays;
        u->last = u->last2 = 0.0f;
        u->prevL = 0.0f;
        u->prevR = 0.0f;
        u->seg = retrig || (w->flags & WTF_SAMPLE) ? 0 : (int)(rand01() * (float)w->size) & (w->size - 1);
    }
}

/* ================================================================ Window (WindowOscillator.cpp) */
#include "sfm_window.h"
#define WIN_LOOP_INF 127                /* (Surge's infinite_sampleloop) */

__attribute__((noinline)) static void win_start(sfm_osc_t *o, sfm_oscp_t q, int retrig)
{
    const sfm_wtr_t *w = q.wt;
    int i, n = o->n, plays = 1, start = 0;
    o->n_morph = f_clamp(q.p[O_P0], 0.0f, 1.0f);
    for (i = 0; i < 2; i++)
        o->n_hp[i][0] = o->n_hp[i][1] = o->n_lp[i][0] = o->n_lp[i][1] = 0.0f;
    if (w->flags & WTF_SAMPLE) {
        if (q.dt[O_P6] == 1)
            plays = (int)f_clamp(q.p[O_P6], 1.0f, 16.0f);
        if (w->flags & WTF_LOOP)
            plays = WIN_LOOP_INF;
        start = (int)f_clamp((float)w->frames * o->n_morph, 0.0f, (float)(w->frames - 1));
    }
    for (i = 0; i < SFM_UNI; i++) {
        sfm_uni_t *u = &o->u[i];
        if (n == 1)
            u->aph = (uint32_t)(WIN_SIZE + (retrig ? WIN_SIZE : (int)(sfm_rand() & (WIN_SIZE - 1)))) << 16;
        else
            u->aph = (uint32_t)(WIN_SIZE + (retrig ? WIN_SIZE * i / n : (int)(sfm_rand() & (WIN_SIZE - 1)))) << 16;
        u->wfm = 65536u;
        u->wframe = (int16_t)(start - 1);
        u->wloop = (int8_t)plays;
        u->wdone = 0;
        u->wt0 = u->wt1 = 0;
    }
}

void osc_start(sfm_osc_t *o, sfm_oscp_t q, float pitch)
{
    int i, retrig = q.p[O_RETRIGGER] > 0.5f, t = osc_played_type((int)q.p[O_TYPE], q.wt && q.wt->t);
    (void)pitch;
    o->type = t;
    o->n = uni_count(t, q);
    if (t == OT_FM2 || t == OT_FM3) {   /* (the type's own state: a union) */
        o->ph_rm1 = o->ph_rm2 = o->ph_am = 0.0f;
        o->om_prev = -1.0f;
    } else if (t == OT_CLASSIC) {
        o->pw = f_clamp(q.p[O_P1], 0.001f, 0.999f);
        o->pw2 = 2.0f * f_clamp(q.p[O_P2], 0.001f, 0.999f);
    }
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
        if (t == OT_ALIAS) {            /* (the union's other half: after last, last2 and seg) */
            u->aph = retrig ? 0u : sfm_rand();
            u->rx = 21, u->ry = 229, u->rz = 181, u->ra = (uint8_t)sfm_rand(), u->rc = 0;
        }
    }
    if (t == OT_WAVETABLE)
        wt_start(o, q, retrig);
    if (t == OT_WINDOW)
        SFM_FAR(win_start)(o, q, retrig);
}

/* DriftLFO::next (sst-basic-blocks OscillatorDriftUnisonCharacter.h): heavily filtered noise, about +-0.5 */
SFM_HOT static inline float drift_next(sfm_uni_t *u)
{
    u->drift = u->drift * (1.0f - 0.00001f) + rand11() * 0.00001f;
    return u->drift * 316.227766f;
}

/* UnisonSetup: voice v's detune in units of the spread, and its pans */
__attribute__((noinline)) static void uni_setup_far(int n, int v, float *det, float *pl, float *pr)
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

#define uni_setup(n, v, d, l, r) SFM_FAR(uni_setup_far)(n, v, d, l, r)

/* the frames' level at sample st of mipmap m (frames past the end are silent: a sample's padding) */
SFM_HOT static inline float wt_read(const sfm_wtr_t *w, int m, int fr, int st)
{
    int ls = w->size >> m;
    if (fr < 0 || fr >= w->frames)
        return 0.0f;
    return (float)w->t[w->frames * (2 * w->size - 2 * ls) + fr * ls + st] * (1.0f / 16384.0f);
}

SFM_HOT static void run_wavetable(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm,
                                  float fmdepth, float *L, float *R)
{
    const sfm_wtr_t *w = q.wt;
    int nointerp = !(q.fl[O_P0] & PF_EXT), legacy = !(q.dt[O_P0] & 1), sample = w->flags & WTF_SAMPLE;
    int nt = w->frames + (sample ? 3 : 0);              /* (Surge pads a sample with three silent frames) */
    int pad_loop = legacy ? 3 - nointerp : 4, pad_end = legacy ? 2 - nointerp : 1, v, k;
    float spread = ext(q.p[O_P5], q.fl[O_P5] & PF_EXT, 12.0f), att = SFM_FAR(uni_att)(o->n);
    float a = f_clamp(q.p[O_P2], 0.0f, 1.0f), formant_t = f_max(0.0f, q.p[O_P3]), t_ipol, t_lipol;
    float c0, invt, hpf, fa, fb;
    /* update_lagvals and the frame position (process_block) */
    o->w_shape += (q.p[O_P0] - o->w_shape) * 0.05f;
    o->w_vskew += (f_clamp(q.p[O_P1], -1.0f, 1.0f) - o->w_vskew) * 0.05f;
    o->w_hskew += (f_clamp(q.p[O_P4], -1.0f, 1.0f) - o->w_hskew) * 0.05f;
    o->w_clip += (-8.0f * a * a * a - o->w_clip) * 0.05f;
    c0 = 440.0f * SFM_FAR(exp2_far)((f_min(pitch, 148.0f) - 69.0f) * (1.0f / 12.0f)) * SFM_SR_INV;
    invt = f_min(1.0f, c0 * 0.5f);
    hpf = f_min(0.99818737f, SFM_FAR(exp2_far)(4.0f * invt * -0.00723183f));   /* (1 - 40/SR)^2 and 0.995^(4 f/2SR), a 2x sample */
    hpf *= hpf;
    if (w->frames == 1) {
        t_ipol = t_lipol = 0.0f;
        for (v = 0; v < o->n; v++)
            o->u[v].sync_ph = 0.0f;
    } else if (sample) {
        t_ipol = t_lipol = 0.0f;        /* (each voice's frame: its own) */
    } else {
        float shape = f_clamp(o->w_shape, 0.0f, 1.0f) * ((float)w->frames - 1.0f + (float)nointerp) * 0.99999f;
        int id = (int)shape, last = (int)o->u[0].sync_ph, hi = w->frames - 2 + nointerp;
        t_lipol = o->w_ipol;
        t_ipol = legacy ? shape - (float)id : shape;
        id = id < 0 ? 0 : id > hi ? hi : id;
        if (legacy) {                   /* XT 1.3.4 and before: one frame boundary a block at most */
            if (id > last) {
                if (t_lipol != 1.0f)
                    id = last, t_ipol = 1.0f;
                else
                    t_lipol = 0.0f;
            } else if (id < last) {
                if (t_lipol != 0.0f)
                    id = last, t_ipol = 0.0f;
                else
                    t_lipol = 1.0f;
            }
        }
        for (v = 0; v < o->n; v++)
            o->u[v].sync_ph = (float)id;
    }
    o->w_ipol = t_ipol;
    o->w_lipol = t_lipol;
    fa = SFM_FAR(exp2_far)(-o->w_form * (1.0f / 12.0f));  /* the formant's ratio, from last block's to this one's */
    fb = (SFM_FAR(exp2_far)(-formant_t * (1.0f / 12.0f)) - fa) * (1.0f / (float)BLK);
    for (v = 0; v < o->n; v++) {
        sfm_uni_t *u = &o->u[v];
        float det, pl, pr, c, prev = u->prevL, lev = u->last2;
        int m = (int)u->prevR, st = u->seg;
        uni_setup(o->n, v, &det, &pl, &pr);
        pl *= att, pr *= att;
        c = 440.0f *
            SFM_FAR(exp2_far)((f_min(pitch + drift * drift_next(u) + spread * det, 148.0f) - 69.0f) * (1.0f / 12.0f)) *
            SFM_SR_INV;
        c = f_min(c, 0.5f);
        for (k = 0; k < BLK; k++) {
            float d = c, bprev = 0.0f, bcur = 0.0f, cur;
            int guard = 0;
            if (fm)
                d *= f_clamp(1.0f + fmdepth * fm[k], 0.1f, 1.9f);
            while (u->ph < d && guard++ < 16) {     /* the steps in this sample */
                float x, bp, lvl, dt, xt, form, g, ip;
                int ls, fr;
                form = fa + fb * (float)k;
                if (st == 0 || o->w_first) {   /* a cycle starts: the skew, the mipmap; a sample's next frame */
                    o->w_skew = o->w_hskew;
                    if (sample && st == 0) {
                        int f = (int)u->sync_ph + 1;
                        if (f > nt - pad_loop) {
                            if (u->tf < 1000000.0f)
                                u->tf -= 1.0f;
                            if (u->tf > 0.0f) {
                                f = 0;
                            } else {
                                u->sync_ph = (float)(nt - pad_end);
                                u->ph = 1.0e9f;     /* it has ended */
                                break;
                            }
                        }
                        u->sync_ph = (float)f;
                    }
                    for (m = 0; m < w->levels - 1 && (w->size >> (m + 1)) >= 2 &&
                                (float)(w->size >> m) * d > form;
                         m++)
                        ;
                }
                ls = w->size >> m;
                st &= ls - 1;
                bp = ((float)k + u->ph / d) * (1.0f / (float)BLK);
                fr = (int)u->sync_ph;
                if (legacy) {           /* deformLegacy */
                    ip = (1.0f - (float)nointerp) * ((1.0f - bp) * t_lipol + bp * t_ipol);
                    lvl = wt_read(w, m, fr, st) * (1.0f - ip) + wt_read(w, m, fr + 1 - nointerp, st) * ip;
                } else {                /* deformContinuous */
                    float tb, pp = nointerp ? 1.0f : bp;
                    int f0, f1;
                    tb = sample ? u->sync_ph : (1.0f - pp) * t_lipol + pp * t_ipol;
                    f0 = (int)tb;
                    f1 = f0 + 1 < nt - 1 ? f0 + 1 : nt - 1;
                    ip = (tb - (float)f0) * (float)(1 - nointerp);
                    lvl = wt_read(w, m, f0, st) * (1.0f - ip) + wt_read(w, m, f1, st) * ip;
                }
                {                       /* distort_level */
                    float sk = o->w_vskew * 0.5f, cl = o->w_clip;
                    lvl = lvl - sk * lvl * lvl + sk;
                    lvl = f_clamp(lvl * (1.0f - cl) + cl * lvl * lvl * lvl, -1.0f, 1.0f);
                }
                g = lvl - u->last;
                u->last = lvl;
                x = 1.0f - f_clamp(u->ph / d, 0.0f, 1.0f);  /* this sample's part after the step */
                lev += g;
                bcur -= g * 0.5f * (1.0f - x) * (1.0f - x);
                bprev += g * 0.5f * x * x;
                /* the step's length: skewed, the formant's share (the cycle's last step takes the rest) */
                dt = 1.0f / (float)ls;
                xt = ((float)st + 0.5f) * dt;
                xt = 1.0f + o->w_skew * 4.0f * xt * (xt - 1.0f) * (2.0f * xt - 1.0f) * 2.59807621f;
                dt *= form * xt;
                if (st >= ls - 1)
                    dt += 1.0f - form;
                u->ph += f_max(dt, 0.0f);
                st = (st + 1) & (ls - 1);
            }
            u->ph -= d;
            lev *= hpf;
            cur = lev + bcur;
            prev += bprev;
            if (stereo) {
                L[k] += prev * pl;
                R[k] += prev * pr;
            } else {
                L[k] += prev * att;
            }
            prev = cur;
        }
        u->prevL = prev;
        u->prevR = (float)m;
        u->seg = st;
        u->last2 = lev;
    }
    o->w_form = formant_t;
    o->w_first = 0;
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
SFM_HOT __attribute__((noinline)) static void classic_shape(classic_shape_t *c, float wf, float sub, float pw, float pw2)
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
    float att = SFM_FAR(uni_att)(o->n);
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
    float att = SFM_FAR(uni_att)(o->n);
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
    float att = SFM_FAR(uni_att)(o->n);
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
__attribute__((noinline)) static float fm3_ratio(float f, int extended, int absolute, float omega_carrier)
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
        r1 = SFM_FAR(fm3_ratio)(q.p[O_P1], q.fl[O_P1] & PF_EXT, q.fl[O_P1] & PF_ABS, omega);
        r2 = SFM_FAR(fm3_ratio)(q.p[O_P3], q.fl[O_P3] & PF_EXT, q.fl[O_P3] & PF_ABS, omega);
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

/* ================================================================ Alias (AliasOscillator.cpp) */
#include "sfm_alias.h"
enum { AW_SINE, AW_RAMP, AW_PULSE, AW_NOISE, AW_MEM_ALIAS, AW_MEM_OSC, AW_MEM_SCENE, AW_MEM_DAW, AW_MEM_SEQ,
       AW_AUDIO, AW_TX2, AW_TX8 = AW_TX2 + 6, AW_ADDITIVE };

/* a unison voice's phase step, in 2^32 a turn (pitch_to_dphase_with_absolute_offset: an offset in Hz) */
__attribute__((noinline)) static uint32_t alias_dp_far(float pitch, float off)
{
    float hz = 440.0f * f_exp2((pitch - 69.0f) * (1.0f / 12.0f)) + off, dp;
    dp = (hz < 1.0f ? 1.0f : hz) * SFM_SR_INV;
    return (uint32_t)((dp > 0.49f ? 0.49f : dp) * 4294967296.0f);
}

/* UInt8RNG::step, stepTo: the noise steps once every `every` of the phase's top byte */
uint8_t osc_alias_sine(int i) { return alias_sine[i & 0xFF]; }

SFM_HOT static inline uint8_t rng8_step(sfm_uni_t *u)
{
    uint8_t t = (uint8_t)(u->rx ^ (u->rx << 3));
    u->rx = u->ry, u->ry = u->rz, u->rz = u->ra;
    u->ra = (uint8_t)(u->ra ^ (u->ra >> 5) ^ (t ^ (t >> 2)));
    return u->ra;
}

SFM_HOT static inline uint8_t rng8_to(sfm_uni_t *u, uint8_t sc, uint8_t every)
{
    uint8_t r = u->ra;
    while (u->rc != sc) {
        u->rc++;
        if (u->rc % every == 0)
            r = rng8_step(u);
    }
    return r;
}

SFM_HOT static inline uint32_t turns_u32(float x)   /* a fraction of a turn, as Surge's wrapping 32-bit phase */
{
    x -= f_floor(x);
    return (uint32_t)(x * 4294967040.0f);
}

SFM_HOT static void run_alias(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm,
                              float fmdepth, float *L, float *R)
{
    int wave = (int)q.p[O_P0], v, k, wtm = 1, ramp_un = q.dt[O_P2] != 0, crush;
    float ud = ext(q.p[O_P5], q.fl[O_P5] & PF_EXT, 12.0f), absoff = 0.0f, att = SFM_FAR(uni_att)(o->n);
    float wrap = 1.0f + f_clamp(q.p[O_P1], 0.0f, 1.0f) * 15.0f, bits = f_clamp(q.p[O_P4], 1.0f, 8.0f), quant, dequant;
    float fv = 16.0f * fmdepth * fmdepth * fmdepth;
    uint32_t mask = (uint32_t)(255.0f * f_clamp(q.p[O_P2], 0.0f, 1.0f));
    uint8_t thr = (uint8_t)(255.0f * f_clamp(q.p[O_P3], 0.0f, 1.0f)), every = (uint8_t)(thr | 8u);
    const uint8_t *tab = alias_sine;
    uint32_t mlen = 256u;
    if (q.fl[O_P5] & PF_ABS)
        absoff = ud * 16.0f, ud = 0.0f;
    crush = bits < 8.0f;
    quant = crush ? SFM_FAR(exp2_far)(bits) : 0.0f;
    dequant = crush ? 1.0f / quant : 0.0f;
    if (wave >= AW_TX2 && wave <= AW_TX8)
        tab = alias_tx[wave - AW_TX2];
    else
        switch (wave) {
        case AW_RAMP: case AW_PULSE: case AW_NOISE: wtm = 0; break;
        case AW_MEM_ALIAS: tab = (const uint8_t *)o, mlen = (uint32_t)sizeof *o; break;
        case AW_MEM_OSC: tab = (const uint8_t *)q.p; break;   /* (its values and the next oscillators') */
        case AW_MEM_SCENE: tab = q.mem[0]; break;
        case AW_MEM_SEQ: tab = q.mem[1]; break;
        case AW_MEM_DAW: tab = q.mem[2]; break;
        case AW_ADDITIVE: tab = q.atab; break;
        case AW_AUDIO: return;          /* no audio input (sfm_needs_input refuses such a patch) */
        default: break;
        }
    for (v = 0; v < o->n; v++) {
        sfm_uni_t *u = &o->u[v];
        float det, pl, pr;
        uint32_t dph;
        uni_setup(o->n, v, &det, &pl, &pr);
        pl *= att, pr *= att;
        if (!stereo)
            pl = 0.5f * (pl + pr);      /* (Surge's mono: the two sides' average) */
        dph = SFM_FAR(alias_dp_far)(pitch + drift * drift_next(u) + ud * det, absoff * det);
        for (k = 0; k < BLK; k++) {
            uint32_t ph = u->aph;
            uint8_t upper, masked, res;
            float out;
            if (wave == AW_PULSE) {     /* (uint32_t)((float)phase * wrap): past 2^32 C leaves it undefined; Surge
                                           on ARM (the owner's Mac) holds it at the top, on x86 it wraps */
                float x = (float)ph * wrap;
                ph = x >= 4294967040.0f ? 0xFFFFFFFFu : (uint32_t)x;
            }
            upper = (uint8_t)(ph >> 24);
            masked = (uint8_t)(upper ^ mask);
            res = masked;
            if (wave == AW_RAMP) {
                if (upper > thr)
                    res = (uint8_t)(255u - (ramp_un ? upper : masked));
            } else if (wave == AW_PULSE) {
                res = masked > thr ? 255u : 0u;
            } else if (wave == AW_NOISE) {
                int sh = (int)((float)((int)rng8_to(u, upper, every) - 0x7F) * wrap);
                res = (uint8_t)((sh < -0x7F ? -0x7F : sh > 0x7E ? 0x7E : sh) + 0x7F);
            }
            if (wave != AW_NOISE && wave != AW_PULSE)
                res = (uint8_t)(int)((float)res * wrap);
            out = ((float)res - 127.0f) * (1.0f / 255.0f);
            if (wtm) {
                uint32_t at;
                if (res > thr)
                    res = (uint8_t)(res + 0x7F - thr);
                at = 0xFFu - res;
                out = ((float)tab[mlen < 256u ? at % mlen : at] - 127.0f) * (1.0f / 255.0f);
            }
            if (crush)
                out = dequant * (float)(int)(out * quant);
            if (stereo) {
                L[k] += out * pl;
                R[k] += out * pr;
            } else {
                L[k] += out * pl;
            }
            if (fm)
                u->aph += turns_u32(fv * fm[k]);
            u->aph += dph;
        }
    }
}

/* (a * b) >> 16, mod 2^32, without a 64-bit multiply (BigMULr16) */
F_AI uint32_t mulr16(uint32_t a, uint32_t b)
{
    uint32_t ah = a >> 16, al = a & 0xFFFFu, bh = b >> 16, bl = b & 0xFFFFu;
    return ((ah * bh) << 16) + ah * bl + al * bh + ((al * bl) >> 16);
}

F_AI int bitw(uint32_t x) { return x ? 32 - __builtin_clz(x) : 0; }   /* std::bit_width */

/* _mm_madd_epi16 over 8 taps: a level's samples from at on (wrapping at m: Surge pads its tables so) */
F_AI int32_t dot8(const int16_t *s, const int16_t *t, uint32_t at, uint32_t m)
{
    if (at + 7u <= m) {                 /* (the taps inside the table: no wrap) */
        const int16_t *a = t + at;
        return (int32_t)s[0] * a[0] + (int32_t)s[1] * a[1] + (int32_t)s[2] * a[2] + (int32_t)s[3] * a[3] +
               (int32_t)s[4] * a[4] + (int32_t)s[5] * a[5] + (int32_t)s[6] * a[6] + (int32_t)s[7] * a[7];
    }
    return (int32_t)s[0] * t[at & m] + (int32_t)s[1] * t[(at + 1) & m] + (int32_t)s[2] * t[(at + 2) & m] +
           (int32_t)s[3] * t[(at + 3) & m] + (int32_t)s[4] * t[(at + 4) & m] + (int32_t)s[5] * t[(at + 5) & m] +
           (int32_t)s[6] * t[(at + 6) & m] + (int32_t)s[7] * t[(at + 7) & m];
}

typedef struct {                        /* a block's settings (win_block, flash) */
    float base[SFM_UNI], fmk, ftab, att, hp[5], lp[5];
    int32_t ratio[SFM_UNI], gain[SFM_UNI][2];
    uint32_t fmul;
    int table, table1, mipb_max, win, hp_on, lp_on, sample, last_frame;
} win_blk_t;

/* the biquads' coefficients (sst-filters BiquadFilter.h coeff_HP, coeff_LP2B), normalised: b0 b1 b2 a1 a2 */
__attribute__((noinline)) static void win_cut(float *c, float note, int lp)
{
    float w = 440.0f * f_exp2(note * (1.0f / 12.0f)) * SFM_SR_INV, cs, sn, al, a0, b0, b1, b2;
    if (w >= 0.5f) {                    /* (omega > pi) */
        c[0] = lp ? 1.0f : 0.0f, c[1] = c[2] = c[3] = c[4] = 0.0f;
        return;
    }
    cs = cos_turn_lo(w), sn = f_sin_turn(w), al = sn / (2.0f * 0.707f);
    if (lp) {
        float om = w * PI2, wsq = om * om, pi2 = F_PI * F_PI;
        float den = wsq * wsq + pi2 * pi2 + wsq * pi2 * (1.0f / 0.707f - 2.0f);
        float g1 = f_min(1.0f, f_sqrt(wsq * wsq / den) * 0.5f), A = 2.0f * f_sqrt(g1) * f_sqrt(2.0f - g1);
        b0 = (1.0f - cs + g1 * (1.0f + cs) + A * sn) * 0.5f;
        b1 = 1.0f - cs - g1 * (1.0f + cs);
        b2 = (1.0f - cs + g1 * (1.0f + cs) - A * sn) * 0.5f;
    } else {
        b0 = (1.0f + cs) * 0.5f, b1 = -(1.0f + cs), b2 = (1.0f + cs) * 0.5f;
    }
    a0 = 1.0f / (1.0f + al);
    c[0] = b0 * a0, c[1] = b1 * a0, c[2] = b2 * a0, c[3] = -2.0f * cs * a0, c[4] = (1.0f - al) * a0;
}

__attribute__((noinline)) static void win_block(sfm_osc_t *o, sfm_oscp_t q, float pitch, const float *dr,
                                                float fmdepth, win_blk_t *b)
{
    const sfm_wtr_t *w = q.wt;
    int n = o->n, l, po2 = bitw((uint32_t)w->size) - 1, sh = 10 - po2, fr = w->frames;
    float det = ext(q.p[O_P5], q.fl[O_P5] & PF_EXT, 12.0f), bias = n == 1 ? 1.0f : 2.0f / (float)(n - 1);
    float off = n == 1 ? 0.0f : -1.0f, x, mid = (float)n * 0.5f - 0.5f;
    int32_t fm;
    o->n_morph += (f_clamp(q.p[O_P0], 0.0f, 1.0f) - o->n_morph) * 0.05f;   /* (l_morph: rate 0.05 a block) */
    if (q.fl[O_P5] & PF_ABS)
        det *= f_exp2(-f_min(148.0f, pitch) * (1.0f / 12.0f)) * 16.0f / 0.9443f;
    for (l = 0; l < n; l++) {
        float f = f_exp2((pitch + dr[l] + det * (off + bias * (float)l)) * (1.0f / 12.0f));
        b->base[l] = 8.175798915f * 65536.0f * f * (float)WIN_SIZE * SFM_SR_INV;   /* (Surge: 32768 at 2x) */
        b->ratio[l] = (int32_t)(b->base[l] + 0.5f);
        if (n == 1) {
            b->gain[l][0] = b->gain[l][1] = 128;
        } else {
            float d = f_abs((float)l - mid) / mid;
            if ((n & 1) && l >= (n >> 1))
                d = -d;
            if (l & 1)
                d = -d;
            b->gain[l][0] = (int32_t)f_clamp((float)(int)(128.0f * (1.0f - 0.75f * d - 0.25f * d * d)), 0.0f, 255.0f);
            b->gain[l][1] = (int32_t)f_clamp((float)(int)(128.0f * (1.0f + 0.75f * d - 0.25f * d * d)), 0.0f, 255.0f);
        }
    }
    b->fmk = 32.0f * F_PI * fmdepth * fmdepth * fmdepth;
    b->att = 1.0f / (f_sqrt((float)n) * 16777216.0f);
    x = (float)fr * o->n_morph;
    b->table = (int)f_clamp((float)(int)x, 0.0f, (float)(fr - 1));
    b->table1 = b->table + 1 > fr - 1 ? fr - 1 : b->table + 1;
    b->sample = (w->flags & WTF_SAMPLE) != 0;
    b->ftab = b->sample || !(q.fl[O_P0] & PF_EXT) ? 0.0f : f_clamp(x - (float)b->table, 0.0f, 1.0f);
    b->last_frame = fr - 1;
    fm = (int32_t)(65536.0f * f_exp2(q.p[O_P1] * (1.0f / 12.0f)));
    fm = sh < 0 ? fm << -sh : fm >> sh;
    b->fmul = (uint32_t)(fm < 1 ? 1 : fm);
    b->mipb_max = w->levels - 1;
    b->win = (int)f_clamp(q.p[O_P2], 0.0f, 8.0f);
    b->hp_on = !(q.fl[O_P3] & PF_DEACT);
    b->lp_on = !(q.fl[O_P4] & PF_DEACT);
    if (b->hp_on)
        win_cut(b->hp, f_clamp(q.p[O_P3], -60.0f, 70.0f), 0);
    if (b->lp_on)
        win_cut(b->lp, f_clamp(q.p[O_P4], -60.0f, 70.0f), 1);
}

SFM_HOT static void win_biquad(const float *c, float (*z)[2], float *x, int ch)
{
    float b0 = c[0], b1 = c[1], b2 = c[2], a1 = c[3], a2 = c[4], z0 = z[ch][0], z1 = z[ch][1];
    int k;
    for (k = 0; k < BLK; k++) {         /* transposed direct form II */
        float in = x[k], y = b0 * in + z0;
        z0 = b1 * in - a1 * y + z1;
        z1 = b2 * in - a2 * y;
        x[k] = y;
    }
    z[ch][0] = z0, z[ch][1] = z1;
}

SFM_HOT static void run_window(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm,
                               float fmdepth, float *L, float *R)
{
    const sfm_wtr_t *w = q.wt;
    win_blk_t b;
    int32_t IL[BLK], IR[BLK];
    float tL[BLK], tR[BLK];
    int so, k, size = w->size, fr = w->frames;
    uint32_t smask = ((uint32_t)size << 16) - 1u, wmask = ((uint32_t)WIN_SIZE << 16) - 1u;
    float dr[SFM_UNI];
    for (so = 0; so < o->n; so++)       /* (drift_next is RAM code: here, not in win_block) */
        dr[so] = drift * drift_next(&o->u[so]);
    SFM_FAR(win_block)(o, q, pitch, dr, fmdepth, &b);
    for (k = 0; k < BLK; k++)
        IL[k] = IR[k] = 0;
    for (so = 0; so < o->n; so++) {
        sfm_uni_t *u = &o->u[so];
        uint32_t pos = u->aph, ratio = (uint32_t)b.ratio[so], bs, r3;
        int mipa = 0, mipb = 0, lsz, wsz;
        const int16_t *lev, *wa, *wa1, *win;
        if (b.sample && u->wdone)
            continue;
        if (b.sample) {
            int f = u->wframe < 0 ? 0 : u->wframe > b.last_frame ? b.last_frame : u->wframe;
            u->wt0 = u->wt1 = (uint16_t)f;
        } else {
            if (u->wt0 >= fr || (q.fl[O_P0] & PF_EXT))
                u->wt0 = (uint16_t)b.table;
            if (u->wt1 >= fr || (q.fl[O_P0] & PF_EXT))
                u->wt1 = (uint16_t)b.table1;
        }
        bs = mulr16(ratio, 3u * b.fmul);
        if (bs > 0u)
            mipb = bitw(bs) - 18, mipb = mipb < 0 ? 0 : mipb > b.mipb_max ? b.mipb_max : mipb;
        r3 = 3u * ratio;
        if (r3 > 0u)
            mipa = bitw(r3) - 18, mipa = mipa < 0 ? 0 : mipa > WIN_LEVELS - 1 ? WIN_LEVELS - 1 : mipa;
        lsz = size >> mipb, wsz = WIN_SIZE >> mipa;
        lev = w->t + fr * (2 * size - 2 * lsz);
        wa = lev + u->wt0 * lsz, wa1 = lev + u->wt1 * lsz;
        win = win_table + WIN_N * (2 * WIN_SIZE - 2 * wsz) + b.win * wsz;
        for (k = 0; k < BLK; k++) {
            uint32_t fpos, mpos, ms, wpos, ws;
            int32_t iwin, iwave;
            pos += fm ? (uint32_t)(int32_t)(b.base[so] * (1.0f + b.fmk * fm[k]) + 0.5f) : ratio;
            if (pos & ~wmask) {         /* a new grain */
                u->wfm = b.fmul;
                if (b.sample) {
                    if (++u->wframe > b.last_frame) {
                        if (u->wloop < WIN_LOOP_INF)
                            u->wloop--;
                        if (u->wloop > 0) {
                            u->wframe = 0;
                        } else {
                            u->wdone = 1;
                            break;
                        }
                    }
                    u->wt0 = u->wt1 = (uint16_t)u->wframe;
                } else {
                    u->wt0 = (uint16_t)b.table, u->wt1 = (uint16_t)b.table1;
                }
                wa = lev + u->wt0 * lsz, wa1 = lev + u->wt1 * lsz;
                pos &= wmask;
            }
            wpos = pos >> (16 + mipa);
            ws = (pos >> (8 + mipa)) & 0xFFu;
            fpos = mulr16(u->wfm, pos) & smask;
            mpos = fpos >> (16 + mipb);
            ms = (fpos >> (8 + mipb)) & 0xFFu;
            iwin = dot8(win_sinc + ws * 8u, win, wpos, (uint32_t)wsz - 1u) >> 13;
            iwave = dot8(win_sinc + ms * 8u, wa, mpos, (uint32_t)lsz - 1u) >> 13;
            if (b.ftab != 0.0f) {
                int32_t iw1 = dot8(win_sinc + ms * 8u, wa1, mpos, (uint32_t)lsz - 1u) >> 13;
                iwave = (int32_t)((1.0f - b.ftab) * (float)iwave + b.ftab * (float)iw1);
            }
            if (stereo) {
                int32_t out = (iwin * iwave) >> 7;
                IL[k] += (out * b.gain[so][0]) >> 6;
                IR[k] += (out * b.gain[so][1]) >> 6;
            } else {
                IL[k] += (iwin * iwave) >> 6;
            }
        }
        u->aph = pos;
    }
    for (k = 0; k < BLK; k++)
        tL[k] = (float)IL[k] * b.att, tR[k] = (float)IR[k] * b.att;
    if (b.hp_on) {
        win_biquad(b.hp, o->n_hp, tL, 0);
        if (stereo)
            win_biquad(b.hp, o->n_hp, tR, 1);
    }
    if (b.lp_on) {
        win_biquad(b.lp, o->n_lp, tL, 0);
        if (stereo)
            win_biquad(b.lp, o->n_lp, tR, 1);
    }
    for (k = 0; k < BLK; k++) {
        L[k] += tL[k];
        if (stereo)
            R[k] += tR[k];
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
    case OT_WAVETABLE:
        run_wavetable(o, q, pitch, drift, stereo, fm, fmdepth, L, R);
        break;
    case OT_ALIAS:
        run_alias(o, q, pitch, drift, stereo, fm, fmdepth, L, R);
        break;
    case OT_WINDOW:
        run_window(o, q, pitch, drift, stereo, fm, fmdepth, L, R);
        break;
    default:
        break;                          /* silent */
    }
}
