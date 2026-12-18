/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Twist oscillator's insides: Mutable Instruments' Plaits (Emilie Gillet, MIT licence: the notice is in
 * sfm_tw_osc.c), ported from C++ to C (Surge XT's libs/eurorack/eurorack/plaits and stmlib, as Surge's
 * TwistOscillator.cpp plays them). Plaits runs at 48 kHz in blocks of at most 24 samples; sfm_osc.c's run_twist
 * resamples it to 44.1 kHz. Every engine keeps its state in tw_voice_t's union: one engine at a time (Surge
 * re-inits the whole voice at each note, all engines sharing one 16 KB buffer; here only the one played). The code
 * runs from flash. */
#ifndef SFM_TWIST_H
#define SFM_TWIST_H

#include <stdint.h>
#include <stddef.h>
#include "fmath.h"

#define TW_SR 48000.0f
#define TW_A0 ((440.0f / 8.0f) / TW_SR)
#define TW_MAXBLK 24
#define TW_BLK 12
#define TW_PI 3.14159265358979f
#define TW_CLAMP(x, lo, hi) do { if ((x) < (lo)) (x) = (lo); else if ((x) > (hi)) (x) = (hi); } while (0)

/* ---------------------------------------------------------------- tables (sfm_twist_tab.h, app/tools/plaits_tables.py) */
extern const float tw_lut_sine[];
extern const float tw_lut_fm_frequency_quantizer[];
extern const float tw_lut_fold[];
extern const float tw_lut_fold_2[];
extern const float tw_lut_stiffness[];
extern const float tw_lut_svf_shift[];
extern const int16_t tw_lut_ws_inverse_tan[], tw_lut_ws_inverse_sin[], tw_lut_ws_linear[], tw_lut_ws_bump[],
    tw_lut_ws_double_bump[];
extern const int8_t tw_lut_lpc_excitation_pulse[];
extern const float tw_lut_pitch_ratio_high[], tw_lut_pitch_ratio_low[];
extern const int16_t tw_chord_waves[];           /* the chord engine's 15 waves of wav_integrated_waves, 260 each */

/* ---------------------------------------------------------------- stmlib */
extern uint32_t tw_rng;                          /* stmlib's Random: one state for all voices, as Surge's */
F_AI uint32_t tw_word(void) { return tw_rng = tw_rng * 1664525u + 1013904223u; }
F_AI float tw_rand(void) { return (float)tw_word() / 4294967296.0f; }
F_AI int16_t tw_rand16(void) { return (int16_t)(tw_word() >> 16); }

F_AI float tw_interp(const float *t, float i, float size)
{
    int32_t n;
    float f;
    i *= size;
    n = (int32_t)i, f = i - (float)n;
    return t[n] + (t[n + 1] - t[n]) * f;
}
F_AI float tw_interp_wrap(const float *t, float i, float size)
{
    i -= (float)(int32_t)i;
    return tw_interp(t, i, size);
}
F_AI float tw_interp_hermite(const float *t, float i, float size)
{
    int32_t n;
    float f, xm1, x0, x1, x2, c, v, w, a, b;
    i *= size;
    n = (int32_t)i, f = i - (float)n;
    xm1 = t[n - 1], x0 = t[n], x1 = t[n + 1], x2 = t[n + 2];
    c = (x1 - xm1) * 0.5f, v = x0 - x1, w = c + v;
    a = w + v + (x2 - x0) * 0.5f, b = w + a;
    return (((a * f) - b) * f + c) * f + x0;
}
F_AI float tw_semi(float s)                      /* SemitonesToRatio */
{
    float p = s + 128.0f;
    int32_t n = (int32_t)p;
    float f = p - (float)n;
    return tw_lut_pitch_ratio_high[n] * tw_lut_pitch_ratio_low[(int32_t)(f * 256.0f)];
}
F_AI float tw_note_freq(float note)              /* NoteToFrequency */
{
    note -= 9.0f;
    TW_CLAMP(note, -128.0f, 127.0f);
    return TW_A0 * 0.25f * tw_semi(note);
}
F_AI float tw_xfade(float a, float b, float f) { return a + (b - a) * f; }
F_AI float tw_softlimit(float x) { return x * (27.0f + x * x) / (27.0f + 9.0f * x * x); }
F_AI float tw_softclip(float x) { return x < -3.0f ? -1.0f : x > 3.0f ? 1.0f : tw_softlimit(x); }
F_AI int32_t tw_clip16(int32_t x) { return x < -32768 ? -32768 : x > 32767 ? 32767 : x; }
F_AI float tw_this_blep(float t) { return 0.5f * t * t; }
F_AI float tw_next_blep(float t) { t = 1.0f - t; return -0.5f * t * t; }
F_AI float tw_next_iblep(float t)
{
    const float t1 = 0.5f * t, t2 = t1 * t1, t4 = t2 * t2;
    return 0.1875f - t1 + 1.5f * t2 - t4;
}
F_AI float tw_this_iblep(float t) { return tw_next_iblep(1.0f - t); }
F_AI float tw_rsqrt_carmack(float x)
{
    union { float f; uint32_t i; } u;
    float x2 = x * 0.5f, y;
    u.f = x, u.i = 0x5f3759dfu - (u.i >> 1), y = u.f;
    return y * (1.5f - (x2 * y * y));
}
F_AI float tw_sqrt(float x) { return f_sqrt(x); }

typedef struct { float *s, v, inc; } tw_pi_t;    /* ParameterInterpolator: pi_end writes it back */
F_AI void pi_init(tw_pi_t *p, float *s, float nv, size_t n) { p->s = s, p->v = *s, p->inc = (nv - *s) / (float)n; }
F_AI void pi_step(tw_pi_t *p, float *s, float nv, float step) { p->s = s, p->v = *s, p->inc = (nv - *s) * step; }
F_AI float pi_next(tw_pi_t *p) { return p->v += p->inc; }
F_AI float pi_sub(const tw_pi_t *p, float t) { return p->v + p->inc * t; }
F_AI void pi_end(tw_pi_t *p) { *p->s = p->v; }

/* OnePole::tan: the approximations (their constants: the C++'s double expressions, rounded once) */
F_AI float tw_tan_dirty(float f) { return f * (TW_PI + 11.5839453f * f * f); }
F_AI float tw_tan_fast(float f) { float f2 = f * f; return f * (TW_PI + f2 * (10.1080465f + 55.7873878f * f2)); }
F_AI float tw_tan_accurate(float f)
{
    float f2 = f * f;
    return f * (TW_PI + f2 * (10.3353653f + f2 * (40.8207016f + f2 * (161.205307f + f2 * (86.4620361f + f2 * 2799.88354f)))));
}
F_AI float tw_tan_exact(float f) { return f_tan_pi(f < 0.497f ? f : 0.497f); }

typedef struct { float g, gi, state; } tw_onepole_t;
F_AI void op_reset(tw_onepole_t *o) { o->state = 0.0f; }
F_AI void op_init(tw_onepole_t *o) { o->g = tw_tan_dirty(0.01f), o->gi = 1.0f / (1.0f + o->g), o->state = 0.0f; }
F_AI void op_set_g(tw_onepole_t *o, float g) { o->g = g, o->gi = 1.0f / (1.0f + g); }
F_AI float op_lp(tw_onepole_t *o, float in)
{
    float lp = (o->g * in + o->state) * o->gi;
    o->state = o->g * (in - lp) + lp;
    return lp;
}
F_AI float op_hp(tw_onepole_t *o, float in) { return in - op_lp(o, in); }

typedef struct { float g, r, h, s1, s2; } tw_svf_t;
F_AI void svf_reset(tw_svf_t *f) { f->s1 = f->s2 = 0.0f; }
F_AI void svf_g_r(tw_svf_t *f, float g, float r) { f->g = g, f->r = r, f->h = 1.0f / (1.0f + r * g + g * g); }
F_AI void svf_g_q(tw_svf_t *f, float g, float q) { svf_g_r(f, g, 1.0f / q); }
F_AI void svf_init(tw_svf_t *f) { svf_g_q(f, tw_tan_dirty(0.01f), 100.0f), svf_reset(f); }
enum { TW_LP, TW_BP, TW_BPN, TW_HP };
F_AI float svf_tick(tw_svf_t *f, float in, float *lp, float *bp)
{
    float hp = (in - f->r * f->s1 - f->g * f->s1 - f->s2) * f->h, b, l;
    b = f->g * hp + f->s1;
    f->s1 = f->g * hp + b;
    l = f->g * b + f->s2;
    f->s2 = f->g * b + l;
    *lp = l, *bp = b;
    return hp;
}
F_AI float svf_proc(tw_svf_t *f, float in, int mode)
{
    float lp, bp, hp = svf_tick(f, in, &lp, &bp);
    return mode == TW_LP ? lp : mode == TW_BP ? bp : mode == TW_BPN ? bp * f->r : hp;
}

typedef struct { float f, damp, lp, bp; } tw_nsvf_t;   /* NaiveSvf */
F_AI void nsvf_f_q(tw_nsvf_t *s, float f, float q, int exact)
{
    f = f < 0.497f ? f : 0.497f;
    s->f = exact ? 2.0f * f_sin_turn(0.5f * f) : 2.0f * TW_PI * f;
    s->damp = 1.0f / q;
}
F_AI float nsvf_proc(tw_nsvf_t *s, float in, int mode)
{
    float bpn = s->bp * s->damp, notch = in - bpn, hp;
    s->lp += s->f * s->bp;
    hp = notch - s->lp;
    s->bp += s->f * hp;
    return mode == TW_LP ? s->lp : mode == TW_BP ? s->bp : mode == TW_BPN ? bpn : hp;
}

typedef struct { float y1, y0, coef, amp0; } tw_cosine_t;   /* CosineOscillator */
F_AI void cos_start(tw_cosine_t *c) { c->y1 = c->amp0, c->y0 = 0.5f; }
F_AI void cos_init_approx(tw_cosine_t *c, float frequency)
{
    float sign = 16.0f;
    frequency -= 0.25f;
    if (frequency < 0.0f)
        frequency = -frequency;
    else if (frequency > 0.5f)
        frequency -= 0.5f;
    else
        sign = -16.0f;
    c->coef = sign * frequency * (1.0f - 2.0f * frequency);
    c->amp0 = c->coef * 0.25f;
    cos_start(c);
}
F_AI void cos_init_exact(tw_cosine_t *c, float frequency)
{
    c->coef = 2.0f * f_cos_turn(frequency);
    c->amp0 = c->coef * 0.25f;
    cos_start(c);
}
F_AI float cos_value(const tw_cosine_t *c) { return c->y1 + 0.5f; }
F_AI float cos_next(tw_cosine_t *c)
{
    float t = c->y0;
    c->y0 = c->coef * c->y0 - c->y1;
    c->y1 = t;
    return t + 0.5f;
}

typedef struct { int q; } tw_hq_t;               /* HysteresisQuantizer */
F_AI int hq_proc(tw_hq_t *h, int base, float value, int n, float hyst)
{
    int q;
    value *= (float)(n - 1);
    value += (float)base;
    q = (int)(value + (value > (float)h->q ? -hyst : hyst) + 0.5f);
    TW_CLAMP(q, 0, n - 1);
    return h->q = q;
}

F_AI float tw_sine(float phase) { return tw_interp_wrap(tw_lut_sine, phase, 1024.0f); }

/* ---------------------------------------------------------------- oscillators (sfm_tw_osc.c) */
enum { OSH_IMPULSE, OSH_SAW, OSH_TRIANGLE, OSH_SLOPE, OSH_SQUARE, OSH_SQUARE_BRIGHT, OSH_SQUARE_DARK, OSH_SQUARE_TRI };
#define TW_MAXF 0.25f
#define TW_MINF 0.000001f
typedef struct { float phase, next, lp, hp; int high; float freq, pw; } tw_osc_t;
void tw_osc_init(tw_osc_t *o);
void tw_osc_render(tw_osc_t *o, int shape, float frequency, float pw, const float *fm, float *out, size_t n);

typedef struct { float mphase, sphase, next, prev_pw; int high; float mfreq, sfreq, pw, ws; } tw_vshape_t;
void tw_vshape_init(tw_vshape_t *o);
void tw_vshape_render(tw_vshape_t *o, int sync, float mfreq, float freq, float pw, float ws, float *out, size_t n);

typedef struct { float phase, next, prev_pw; int high; float freq, pw, ws; } tw_vsaw_t;
void tw_vsaw_init(tw_vsaw_t *o);
void tw_vsaw_render(tw_vsaw_t *o, float freq, float pw, float ws, float *out, size_t n);

typedef struct { float phase, freq, amp; } tw_sine_t;
F_AI void tw_sine_init(tw_sine_t *o) { o->phase = o->freq = o->amp = 0.0f; }
F_AI float tw_sine_next(tw_sine_t *o, float f)
{
    if (f >= 0.5f)
        f = 0.5f;
    o->phase += f;
    if (o->phase >= 1.0f)
        o->phase -= 1.0f;
    return tw_interp(tw_lut_sine, o->phase, 1024.0f);
}
void tw_sine_render(tw_sine_t *o, float f, float amp, int add, float *out, size_t n);

typedef struct { float x, y, eps, amp; } tw_fsine_t;   /* FastSineOscillator */
F_AI void tw_fsine_init(tw_fsine_t *o) { o->x = 1.0f, o->y = 0.0f, o->eps = 0.0f, o->amp = 0.0f; }
void tw_fsine_render(tw_fsine_t *o, float f, float amp, int add, float *out, size_t n);

typedef struct { float phase, next; int segment; float freq, g8, g4, g2, g1; } tw_strsyn_t;
void tw_strsyn_init(tw_strsyn_t *o);
void tw_strsyn_render(tw_strsyn_t *o, float freq, const float *reg, float gain, float *out, size_t n);

typedef struct { float cph, fph, next, cf, ff, ps; } tw_formant_t;
void tw_formant_init(tw_formant_t *o);
void tw_formant_render(tw_formant_t *o, float cf, float ff, float ps, float *out, size_t n);

typedef struct { float cph, f1ph, f2ph, cf, f1, f2, shape; } tw_vosim_t;
void tw_vosim_init(tw_vosim_t *o);
void tw_vosim_render(tw_vosim_t *o, float cf, float f1, float f2, float shape, float *out, size_t n);

typedef struct { float cph, dph, fph, next, cf, ff, shape, mode; } tw_z_t;
void tw_z_init(tw_z_t *o);
void tw_z_render(tw_z_t *o, float cf, float ff, float shape, float mode, float *out, size_t n);

typedef struct { float cph, fph, next, cf, ff, shape, bleed; } tw_grainlet_t;
void tw_grainlet_init(tw_grainlet_t *o);
void tw_grainlet_render(tw_grainlet_t *o, float cf, float ff, float shape, float bleed, float *out, size_t n);

#define TW_HARM_N 12
typedef struct { float phase, freq, amp[TW_HARM_N]; } tw_harm_t;
void tw_harm_init(tw_harm_t *o);
void tw_harm_render(tw_harm_t *o, int first, float frequency, const float *amps, float *out, size_t n);

typedef struct { float phase, freq, amp, wave, lp, dlp, dprev; } tw_wto_t;
void tw_wto_init(tw_wto_t *o);
void tw_wto_render(tw_wto_t *o, int nwaves, float frequency, float amplitude, float waveform, const int16_t *const *table,
                   float *out, size_t n);

/* ---------------------------------------------------------------- engines (sfm_tw_eng.c) */
enum { TW_TRIG_LOW, TW_TRIG_RISING, TW_TRIG_UNPATCHED };
typedef struct { int trigger; float note, timbre, morph, harmonics, accent; } tw_par_t;

typedef struct { tw_vshape_t primary, auxiliary, sync; tw_vsaw_t saw; float aux_amount, xmod_amount, temp[TW_MAXBLK]; } tw_va_t;
void tw_va_init(tw_va_t *e);
void tw_va_render(tw_va_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct { tw_osc_t slope, triangle; float prev_shape, prev_wf_gain, prev_ot_gain; } tw_ws_t;
void tw_ws_init(tw_ws_t *e);
void tw_ws_render(tw_ws_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct { uint32_t cph, mph, sph; float prev_cf, prev_mf, prev_amount, prev_fb, prev_sample, sub_fir, car_fir; } tw_fm_t;
void tw_fm_init(tw_fm_t *e);
void tw_fm_render(tw_fm_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct { tw_grainlet_t g[2]; tw_z_t z; tw_onepole_t dc[2]; } tw_grain_t;
void tw_grain_init(tw_grain_t *e);
void tw_grain_render(tw_grain_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct { tw_harm_t h[3]; float amps[36]; } tw_add_t;
void tw_add_init(tw_add_t *e);
void tw_add_render(tw_add_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct { float phase, xp, yp, zp, xl, yl, zl, px, py, pz, pf0, dlp, dprev; } tw_wt_t;
#ifdef TW_WAVES
extern const int16_t tw_waves[];                 /* wav_integrated_waves: 192 waves of 260 */
#endif
void tw_wt_init(tw_wt_t *e);
void tw_wt_render(tw_wt_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct { tw_strsyn_t dd[5]; tw_wto_t wt[5]; float morph_lp, timbre_lp, ratios[44]; } tw_chord_t;
void tw_chord_init(tw_chord_t *e);
void tw_chord_reset(tw_chord_t *e);
void tw_chord_render(tw_chord_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct {
    float rank, from, interval, phase, fm, amp, prev_ratio, coef;   /* its GrainEnvelope */
    float sphase, snext, sfreq, sgain;                              /* its AdditiveSawOscillator */
    tw_fsine_t sine;
} tw_swarm_voice_t;
typedef struct { tw_swarm_voice_t v[8]; } tw_swarm_t;
void tw_swarm_init(tw_swarm_t *e);
void tw_swarm_render(tw_swarm_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct { float phase, sample, next, freq; } tw_cnoise_t;
typedef struct { tw_cnoise_t cn[2]; tw_svf_t lphp, bp[2]; float pf0, pf1, pq, pmode, temp[TW_MAXBLK]; } tw_noise_t;
void tw_noise_init(tw_noise_t *e);
void tw_noise_render(tw_noise_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct {
    float pre_gain[6];
    tw_svf_t pf[6], post;
    tw_cosine_t dlfo;
    float dlp;
    int32_t dwp;
    uint16_t dbuf[8192];                         /* the diffuser's lines (16 KB) */
} tw_particle_t;
void tw_particle_init(tw_particle_t *e);
void tw_particle_reset(tw_particle_t *e);
void tw_particle_render(tw_particle_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct {
    float line[1024], stretch[256];
    uint32_t wp, swp;
    tw_svf_t damp;
    float dc_pole, dc_x, dc_y, delay, dnoise, bridge, src_phase, out[2];
} tw_pstring_t;
typedef struct {
    tw_pstring_t s[3];
    tw_svf_t exc[3];
    uint32_t noise_left[3], f0_wp;
    float f0[3], f0_line[16], temp[TW_MAXBLK];
    int active;
} tw_string_t;
void tw_string_init(tw_string_t *e);
void tw_string_reset(tw_string_t *e);
void tw_string_render(tw_string_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct { float harm_lp, exc_s1, exc_s2, amp[24], s1[24], s2[24], temp[TW_MAXBLK]; } tw_modal_t;
void tw_modal_init(tw_modal_t *e);
void tw_modal_reset(tw_modal_t *e);
void tw_modal_render(tw_modal_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct {
    int pulse_left, fm_left;
    float pulse, pulse_height, pulse_lp, fm_lp, retrig, lp_out, tone_lp, sustain_gain;
    tw_svf_t res;
    tw_sine_t osc;
} tw_abd_t;
typedef struct {
    float phase, pnoise, f0, fm, fm_lp, body_lp, body, tr, tr_lp, tone_lp, sustain_gain;
    float click_lp, click_hp, noise_lp, noise_hp;
    tw_svf_t click_f;
    int body_pw, fm_pw;
} tw_sbd_t;
typedef struct { tw_abd_t a; tw_sbd_t s; float od_pre, od_post; } tw_bd_t;
void tw_bd_init(tw_bd_t *e);
void tw_bd_render(tw_bd_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct {
    int pulse_left;
    float pulse, pulse_height, pulse_lp, noise_env, sustain_gain;
    tw_svf_t res[5], noise_f;
    tw_sine_t osc[5];
} tw_asd_t;
typedef struct {
    float phase[2], drum_amp, snare_amp, fm, sustain_gain;
    int hold;
    tw_onepole_t drum_lp, snare_hp;
    tw_svf_t snare_lp;
} tw_ssd_t;
typedef struct { tw_asd_t a; tw_ssd_t s; } tw_sd_t;
void tw_sd_init(tw_sd_t *e);
void tw_sd_render(tw_sd_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

typedef struct {
    float env, nclock, nsample, sustain_gain;
    uint32_t sq[6];
    tw_osc_t osc[6];
    tw_svf_t color, hpf;
} tw_hh_t;
typedef struct { tw_hh_t h[2]; float t1[TW_MAXBLK], t2[TW_MAXBLK]; } tw_hihat_t;
void tw_hh_init(tw_hh_t *e);
void tw_hihat_render(tw_hihat_t *e, const tw_par_t *p, float *out, float *aux, size_t n);

/* @more */

#endif
