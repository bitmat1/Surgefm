/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Twist: Plaits' voice (plaits/dsp/voice.cc: its engines, decay and LPG envelopes, low pass gate, limiter and output
 * stage, as int16 frames) and Surge's wrapper (src/common/dsp/oscillators/TwistOscillator.cpp: its lags, its blocks of 1
 * or 4 samples, its Lanczos resampler from 48 kHz, its FM, the aux mix, the note's start).
 * Plaits: Copyright 2016-2021 Emilie Gillet, MIT licence (its notice: sfm_tw_osc.c). Surge XT is Copyright 2018-2024
 * its authors. */
#include "sfm_tw_voice.h"

/* ---------------------------------------------------------------- the engines (Plaits: 16 objects, here a union) */
static void eng_init(tw_state_t *s, int e)
{
    switch (e) {
    case 0: tw_va_init(&s->e.va); break;
    case 1: tw_ws_init(&s->e.ws); break;
    case 2: tw_fm_init(&s->e.fm); break;
    case 3: tw_grain_init(&s->e.grain); break;
    case 4: tw_add_init(&s->e.add); break;
    case 5: tw_wt_init(&s->e.wt); break;
    case 6: tw_chord_init(&s->e.chord); break;
    case 7: tw_speech_init(&s->e.speech); break;
    case 8: tw_swarm_init(&s->e.swarm); break;
    case 9: tw_noise_init(&s->e.noise); break;
    case 10: tw_particle_init(&s->e.particle); break;
    case 11: tw_string_init(&s->e.string); break;
    case 12: tw_modal_init(&s->e.modal); break;
    case 13: tw_bd_init(&s->e.bd); break;
    case 14: tw_sd_init(&s->e.sd); break;
    default: tw_hh_init(s->e.hihat.h); break;
    }
}

static void eng_reset(tw_state_t *s, int e)
{
    switch (e) {
    case 6: tw_chord_reset(&s->e.chord); break;
    case 7: tw_speech_reset(&s->e.speech); break;
    case 10: tw_particle_reset(&s->e.particle); break;
    case 11: tw_string_reset(&s->e.string); break;
    case 12: tw_modal_reset(&s->e.modal); break;
    default: break;
    }
}

/* engine e's post processing (voice.cc's registry): already enveloped, out gain, aux gain */
static const struct { uint8_t env; float out, aux; } eng_pp[16] = {
    { 0, 0.8f, 0.8f }, { 0, 0.7f, 0.6f }, { 0, 0.6f, 0.6f }, { 0, 0.7f, 0.6f },
    { 0, 0.8f, 0.8f }, { 0, 0.6f, 0.6f }, { 0, 0.8f, 0.8f }, { 0, -0.7f, 0.8f },
    { 0, -3.0f, 1.0f }, { 0, -1.0f, -1.0f }, { 0, -2.0f, 1.0f }, { 1, -1.0f, 0.8f },
    { 1, -1.0f, 0.8f }, { 1, 0.8f, 0.8f }, { 1, 0.8f, 0.8f }, { 1, 0.8f, 0.8f },
};

static void eng_render(tw_state_t *s, int e, const tw_par_t *p, int *env, size_t n)
{
    switch (e) {
    case 0: tw_va_render(&s->e.va, p, s->out, s->aux, n); break;
    case 1: tw_ws_render(&s->e.ws, p, s->out, s->aux, n); break;
    case 2: tw_fm_render(&s->e.fm, p, s->out, s->aux, n); break;
    case 3: tw_grain_render(&s->e.grain, p, s->out, s->aux, n); break;
    case 4: tw_add_render(&s->e.add, p, s->out, s->aux, n); break;
#ifdef TW_WAVES
    case 5: tw_wt_render(&s->e.wt, p, s->out, s->aux, n); break;
#endif
    case 6: tw_chord_render(&s->e.chord, p, s->out, s->aux, n); break;
    case 7: tw_speech_render(&s->e.speech, p, s->out, s->aux, n, env); break;
    case 8: tw_swarm_render(&s->e.swarm, p, s->out, s->aux, n); break;
    case 9: tw_noise_render(&s->e.noise, p, s->out, s->aux, n); break;
    case 10: tw_particle_render(&s->e.particle, p, s->out, s->aux, n); break;
    case 11: tw_string_render(&s->e.string, p, s->out, s->aux, n); break;
    case 12: tw_modal_render(&s->e.modal, p, s->out, s->aux, n); break;
    case 13: tw_bd_render(&s->e.bd, p, s->out, s->aux, n); break;
    case 14: tw_sd_render(&s->e.sd, p, s->out, s->aux, n); break;
    default: tw_hihat_render(&s->e.hihat, p, s->out, s->aux, n); break;
    }
}

/* ChannelPostProcessor::Process: the limiter (gain < 0), then the low pass gate or not, to int16 */
static void post(tw_state_t *s, int c, float gain, int bypass, float *in, int16_t *out, size_t n)
{
    float pg;
    if (gain < 0.0f) {
        float pre = -gain, *x = in, pk = s->peak[c];
        size_t k = n;
        while (k--) {
            float v = *x * pre, e = f_abs(v) - pk;
            pk += (e > 0.0f ? 0.05f : 0.00002f) * e;
            *x++ = v * (pk <= 1.0f ? 1.0f : 1.0f / pk) * 0.8f;
        }
        s->peak[c] = pk;
    }
    pg = (gain < 0.0f ? 1.0f : gain) * -32767.0f;
    if (!bypass) {
        tw_pi_t gm;
        pi_init(&gm, &s->lpg_prev[c], pg * s->lpg_gain, n);
        svf_g_q(&s->lpg_f[c], tw_tan_dirty(s->lpg_freq), 0.4f);
        while (n--) {
            const float v = *in++ * pi_next(&gm), lp = svf_proc(&s->lpg_f[c], v, TW_LP);
            *out++ = (int16_t)tw_clip16(1 + (int32_t)(lp + (v - lp) * s->lpg_bleed));
        }
        pi_end(&gm);
    } else
        while (n--)
            *out++ = (int16_t)tw_clip16(1 + (int32_t)(*in++ * pg));
}

F_AI float apply_mod(float base, float amount, int ext, float extv, int internal, float env, float def, float lo, float hi)
{
    amount *= f_max(f_abs(amount) - 0.05f, 0.05f);
    amount *= 1.05f;
    base += amount * (ext ? extv : (internal ? env : def));
    return f_clamp(base, lo, hi);
}

/* LPGEnvelope::ProcessPing (f: the note's frequency) */
static void lpg_ping(tw_state_t *s, float f, float short_decay)
{
    const float hf = s->col.v;
    const float tail = (20.0f * TW_BLK) / TW_SR * tw_semi(-72.0f * s->dec.v + 12.0f * hf) - short_decay;
    float level, err, s2, s4, t, t2;
    if (s->ramp_up) {
        s->vactrol += f * (float)TW_BLK * 2.0f;
        if (s->vactrol >= 1.0f)
            s->vactrol = 1.0f, s->ramp_up = 0;
    }
    level = s->ramp_up ? s->vactrol : 0.0f;
    err = level - s->vactrol;
    s2 = s->vactrol * s->vactrol, s4 = s2 * s2;
    t = 1.0f - s->vactrol, t2 = t * t;
    s->vactrol += (err > 0.0f ? 0.6f : short_decay + (1.0f - s4) * tail) * err;
    s->lpg_gain = s->vactrol;
    s->lpg_freq = 0.003f + 0.3f * s4 + hf * 0.04f;
    s->lpg_bleed = (t2 + (1.0f - t2) * hf) * hf * hf;
}

/* Voice::Render for n samples (Surge: 1 or 4), out and aux at 1/32768 */
static void voice_render(tw_state_t *s, int engine, const tw_in_t *in, float fm_note, float fm_amount, int16_t *o,
                         int16_t *a, size_t n)
{
    const int trig_patched = in->lpg_on, freq_patched = in->fm;
    const float trigger = in->lpg_on && in->gate ? 1.0f : 0.0f;
    const int prev_state = s->trig_state;
    float note, short_decay, iea = 1.0f, de;
    int env, bypass;
    tw_par_t p;
    if (!prev_state) {
        if (trigger > 0.3f)
            s->trig_state = 1, s->ramp_up = 1, s->decay_env = 1.0f;
    } else if (trigger < 0.1f)
        s->trig_state = 0;
    if (engine != s->engine) {          /* (Plaits keeps every engine's state; here a new one starts afresh) */
        eng_init(s, engine);
        eng_reset(s, engine);
        s->peak[0] = 0.5f;              /* out_post_processor_.Reset() */
        s->engine = engine;
    }
    note = s->prev_note * 0.5f;         /* ((modulations.note: 0) + previous) / 2 */
    s->prev_note = 0.0f;
    p.trigger = trig_patched ? (s->trig_state && !prev_state ? TW_TRIG_RISING : TW_TRIG_LOW) : TW_TRIG_UNPATCHED;
    short_decay = (200.0f * TW_BLK) / TW_SR * tw_semi(-96.0f * s->dec.v);
    s->decay_env *= 1.0f - short_decay * 2.0f;
    p.accent = 0.8f;
    p.harmonics = f_clamp(s->harm.v, 0.0f, 1.0f);
    if (engine == 7) {
        iea = f_clamp(2.0f - p.harmonics * 6.0f, 0.0f, 1.0f);
        s->e.speech.prosody = 0.0f;     /* (!trigger_patched || frequency_patched ? 0 : fm amount (0)) */
        s->e.speech.speed = 0.0f;       /* (Surge leaves the morph's modulation amount 0) */
    }
    de = s->decay_env;
    p.note = apply_mod(in->note + note, fm_amount, freq_patched, fm_note, trig_patched, iea * de * de * 48.0f, 1.0f,
                       -119.0f, 120.0f);
    p.timbre = apply_mod(s->timb.v, 0.0f, 0, 0.0f, trig_patched, de, 0.0f, 0.0f, 1.0f);
    p.morph = apply_mod(s->morph.v, 0.0f, 0, 0.0f, trig_patched, iea * de, 0.0f, 0.0f, 1.0f);
    env = eng_pp[engine].env;
    eng_render(s, engine, &p, &env, n);
    bypass = env || !trig_patched;
    if (!bypass)
        lpg_ping(s, tw_note_freq(p.note), short_decay);
    post(s, 0, eng_pp[engine].out, bypass, s->out, o, n);
    post(s, 1, eng_pp[engine].aux, bypass, s->aux, a, n);
}

/* ---------------------------------------------------------------- Surge's wrapper */
F_AI void lag_set(tw_lag_t *l, float v)
{
    l->target = v;
    if (l->first)
        l->v = v, l->first = 0;
}
F_AI void lag_run(tw_lag_t *l) { l->v = l->v * (1.0f - 0.004f) + l->target * 0.004f; }

#ifndef TW_CAP
#define TW_CAP 192
#endif
#define TW_DPO (48000.0f / 44100.0f)    /* the resampler's step: 48 kHz samples an output sample */

/* LanczosResampler::read: xback samples before the newest; its kernel (A = 4) a 64-row table, rows interpolated
 * (Surge: 8,192) */
F_AI void rs_read(const tw_state_t *s, float xback, float *l, float *r)
{
    float p0 = (float)s->wp - xback, off, fr, rl = 0.0f, rr = 0.0f;
    int idx = (int)f_floor(p0), t, i;
    const float *a, *b;
    off = (1.0f - (p0 - (float)idx)) * 64.0f;
    idx = idx & (TW_RS - 1);
    if (idx <= 4)
        idx += TW_RS;
    t = (int)off;
    fr = off - (float)t;
    if (t >= 64)
        t = 63, fr = 1.0f;
    a = tw_lanczos[t], b = tw_lanczos[t + 1];
    for (i = 0; i < 8; i++) {
        const float w = a[i] + (b[i] - a[i]) * fr;
        rl += w * s->in[0][idx - 4 + i];
        rr += w * s->in[1][idx - 4 + i];
    }
    *l = rl, *r = rr;
}

static void rs_reset(tw_state_t *s)
{
    int i;
    for (i = 0; i < TW_RS * 2; i++)
        s->in[0][i] = s->in[1][i] = 0.0f;
    s->wp = 0, s->phase_i = s->phase_o = 0.0f;
}

/* renders Plaits until the resampler can give `want` samples */
static void gen(tw_state_t *s, const tw_in_t *in, int want, float fmn)
{
    const int sub = in->lpg_on || in->fm ? 1 : 4, engine = in->engine & 15;
    const float need = (float)want * TW_DPO + 5.0f;
    int16_t o[4], a[4];
    while (s->phase_i - s->phase_o <= need) {
        float fm_note = 0.0f;
        int k;
        if (in->fm) {
            fm_note = 137.0f * s->fmbuf[s->fm_rp];
            s->fm_rp = (s->fm_rp + 1) & (TW_RS - 1);
        }
        voice_render(s, engine, in, fm_note, in->fm ? fmn : 0.0f, o, a, (size_t)sub);
        lag_run(&s->harm), lag_run(&s->timb), lag_run(&s->morph), lag_run(&s->dec), lag_run(&s->col);
        for (k = 0; k < sub; k++) {     /* push */
            const float l = (float)o[k] * (1.0f / 32768.0f), r = (float)a[k] * (1.0f / 32768.0f);
            s->in[0][s->wp] = s->in[0][s->wp + TW_RS] = l;
            s->in[1][s->wp] = s->in[1][s->wp + TW_RS] = r;
            s->wp = (s->wp + 1) & (TW_RS - 1);
            s->phase_i += 1.0f;
        }
    }
}

/* the lags take this block's values; the lags were Surge's harm .. auxmix (the patch's values smoothed at 0.004 a
 * Plaits block, the aux mix at 0.004 a sample) */
static void lags_in(tw_state_t *s, const tw_in_t *in)
{
    lag_set(&s->harm, f_clamp((in->harmonics + 1.0f) * 0.5f, 0.0f, 1.0f));
    lag_set(&s->timb, f_clamp((in->timbre + 1.0f) * 0.5f, 0.0f, 1.0f));
    lag_set(&s->morph, f_clamp((in->morph + 1.0f) * 0.5f, 0.0f, 1.0f));
    lag_set(&s->col, f_clamp(in->lpg_col, 0.0f, 1.0f));
    lag_set(&s->dec, f_clamp(in->lpg_dec, 0.0f, 1.0f));
    lag_set(&s->auxmix, f_clamp((in->aux_mix + 1.0f) * 0.5f, 0.0f, 1.0f));
}

/* init: Plaits' voice afresh, then a cycle or two of it thrown away (Surge: a random 1-2 cycles, at least 10 samples,
 * at 2x; here at most 192 samples, for the note's start's time) */
void tw_start(tw_state_t *s, const tw_in_t *in, int retrig, float rnd)
{
    float cyc, f;
    int n;
    s->engine = -1;
    s->trig_state = 0, s->prev_note = 0.0f, s->decay_env = 0.0f;
    s->vactrol = 0.0f, s->lpg_gain = 1.0f, s->lpg_freq = 0.5f, s->lpg_bleed = 0.0f, s->ramp_up = 0;
    s->peak[0] = s->peak[1] = 0.5f;
    s->lpg_prev[0] = s->lpg_prev[1] = 0.0f;
    svf_init(&s->lpg_f[0]), svf_init(&s->lpg_f[1]);
    rs_reset(s);                        /* (Surge: a new oscillator, its resampler and lags new) */
    s->harm.first = s->timb.first = s->morph.first = s->col.first = s->dec.first = s->auxmix.first = 1;
    s->fresh = 0;
    for (n = 0; n < TW_RS; n++)
        s->fmbuf[n] = 0.0f;
    s->fm_rp = 0, s->fm_wp = 17, s->fm_prev = 0.0f, s->fm_ph = 0.0f;
    lags_in(s, in);
    f = 440.0f * f_exp2((f_min(in->note, 148.0f) - 69.0f) * (1.0f / 12.0f)) * (1.0f / 88200.0f);   /* (Surge's 2x) */
    cyc = f_max(1.0f, 1.0f / f);
    while (cyc < 10.0f)
        cyc *= 2.0f;
    if (!retrig)
        cyc *= 1.0f + rnd;
    n = (int)(cyc * 0.5f + 0.999f);     /* (at 1x) */
    {
        tw_in_t t = *in;
        const int m = n > TW_CAP ? TW_CAP : n;
        int k;
        t.fm = 0;
        gen(s, &t, m, 0.0f);
        s->phase_o += (float)m * TW_DPO;
        s->phase_i -= s->phase_o, s->phase_o = 0.0f;
        if (in->lpg_on && s->engine >= 0) {   /* the rest: the envelopes alone, a Plaits sample each (with the LPG,
                                                 Surge's blocks are 1), for the time they would have run */
            const float sd = (200.0f * TW_BLK) / TW_SR * tw_semi(-96.0f * s->dec.v);
            const float f = tw_note_freq(f_clamp(in->note, -119.0f, 120.0f));
            const int bypass = eng_pp[s->engine].env;
            for (k = (int)((float)(n - m) * TW_DPO); k > 0; k--) {
                s->decay_env *= 1.0f - sd * 2.0f;
                if (!bypass)
                    lpg_ping(s, f, sd);
            }
            s->lpg_prev[0] = -32767.0f * f_max(eng_pp[s->engine].out, 0.0f) * s->lpg_gain;   /* (post's gain: 1 with */
            s->lpg_prev[1] = -32767.0f * f_max(eng_pp[s->engine].aux, 0.0f) * s->lpg_gain;   /* the limiter) */
            if (eng_pp[s->engine].out < 0.0f)
                s->lpg_prev[0] = -32767.0f * s->lpg_gain;
            if (eng_pp[s->engine].aux < 0.0f)
                s->lpg_prev[1] = -32767.0f * s->lpg_gain;
        }
    }
}

void tw_block(tw_state_t *s, const tw_in_t *in, const float *fm, float *L, float *R, int n)
{
    float fmn = 0.0f, r0;
    int i;
    lags_in(s, in);
    if (in->fm && fm) {                 /* the FM source to 48 kHz (Surge: a Lanczos resampler; here linear) */
        float db = in->fm_depth > 0.0f ? 18.0f * f_log2(in->fm_depth) : -192.0f;
        db = f_clamp(db, -143.5f, 71.7f);
        fmn = f_clamp((db + 143.5f) * (1.0f / (71.7f + 143.5f)), 0.0f, 1.0f);
        while (s->fm_ph < (float)n) {
            const int k = (int)s->fm_ph;
            const float fr = s->fm_ph - (float)k, a = k ? fm[k - 1] : s->fm_prev;
            s->fmbuf[s->fm_wp] = a + (fm[k] - a) * fr;
            s->fm_wp = (s->fm_wp + 1) & (TW_RS - 1);
            s->fm_ph += 44100.0f / 48000.0f;
        }
        s->fm_ph -= (float)n;
        s->fm_prev = fm[n - 1];
    }
    gen(s, in, n, fmn);
    r0 = s->phase_i - s->phase_o;
    for (i = 0; i < n; i++) {
        float tl, tr, m = s->auxmix.v;
        rs_read(s, r0 - (float)i * TW_DPO, &tl, &tr);
        if (in->stereo_aux) {
            L[i] += m * tl + (1.0f - m) * tr;
            if (R)
                R[i] += m * tr + (1.0f - m) * tl;
        } else {
            const float v = m * tr + (1.0f - m) * tl;
            L[i] += v;
            if (R)
                R[i] += v;
        }
        lag_run(&s->auxmix);
    }
    s->phase_o += (float)n * TW_DPO;
    s->phase_i -= s->phase_o, s->phase_o = 0.0f;
}
