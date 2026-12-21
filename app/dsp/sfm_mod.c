/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Surge XT's envelopes and LFOs, ported to scalar float C: ADSRModulationSource.h (digital and analog modes, shapes,
 * gated release) and LFOModulationSource.cpp (sine, triangle, square, ramp, noise, S&H, envelope, step sequencer;
 * deform types 1-3; the DAHDSR envelope; unipolar; magnitude). MSEG and Formula play as a sine (LIM_LFO). Tempo sync as
 * Surge's (temposyncratio: sfm_tsr, the arpeggiator's TEMPO or the MIDI clock's); the free-running LFO's phase is not
 * locked to a song position (the FM-1 has none). Surge XT is Copyright 2018-2024 its authors (and 2004-2018 Claes
 * Johanson, Vember Audio), GPL-3.0-or-later. */
#include "sfm_dsp.h"

#define PI2 6.28318530718f

uint32_t sfm_rng = 0x12345678u;

/* ================================================================ ADSR */
enum { EN_IDLE, EN_ATTACK, EN_DECAY, EN_RELEASE, EN_UBER };

void env_attack(sfm_env_t *e, const float *lc)
{
    e->phase = 0.0f;
    e->output = 0.0f;
    e->idle = 0;
    e->scalestage = 1.0f;
    e->v_c1 = e->v_c1d = e->discharge = 0.0f;
    e->state = EN_ATTACK;
    if (lc[E_A] - -8.0f < 0.01f) {
        e->state = EN_DECAY;
        e->output = 1.0f;
        e->phase = 1.0f;
    }
}

/* attackFrom (ADSRModulationSource.h): the attack again from start, where the envelope is (a key's voice reused) */
void env_attack_from(sfm_env_t *e, const float *lc, float start)
{
    env_attack(e, lc);
    if (start > 0.0f && e->state == EN_ATTACK) {
        int sh = (int)lc[E_AS];
        e->output = start;
        e->phase = sh == 0 ? start * start : sh == 1 ? start : f_sqrt(start);
        e->v_c1 = e->v_c1d = start;
    }
}

/* retriggerFrom: a held note's envelope again, from 0 or from where it is */
void env_retrigger(sfm_env_t *e, const float *lc, int from_now)
{
    if (e->state == EN_ATTACK || e->state == EN_DECAY)
        env_attack_from(e, lc, from_now ? e->output : 0.0f);
}

void env_release(sfm_env_t *e)
{
    if (e->state == EN_IDLE)
        return;
    e->scalestage = e->output;
    e->phase = 1.0f;
    e->state = EN_RELEASE;
}

void env_run(sfm_env_t *e, const float *lc, const uint8_t *fl, const uint16_t *dt)
{
    int r_gated = dt[E_R] != 0;
    float tA = ts_rate(fl[E_A]), tD = ts_rate(fl[E_D]), tR = ts_rate(fl[E_R]);   /* (Surge: temposync) */
    if (lc[E_MODE] > 0.5f) {            /* analog: Surge's capacitor model */
        const float v_cc = 1.5f, coeff_offset = 2.0f - 10.42882f;    /* log2(44100 / 32) */
        int gate = e->state == EN_ATTACK || e->state == EN_DECAY;
        float v_gate = gate ? v_cc : 0.0f, S, v_attack, v_decay, dva, dvd, dvr, cA, cD, cR;
        int dis = (e->v_c1d > 1.0f || e->discharge != 0.0f) && gate;
        e->discharge = dis ? 1.0f : 0.0f;
        e->v_c1d = e->v_c1;
        S = f_clamp(lc[E_S], 0.0f, 1.0f);
        S *= S;
        v_attack = dis ? 0.0f : v_gate;
        v_decay = dis ? S : v_cc;
        dva = f_max(0.0f, v_attack - e->v_c1);
        dvd = (dis && gate) ? v_decay - e->v_c1 : f_min(0.0f, v_decay - e->v_c1);
        dvr = f_min(0.0f, v_gate - e->v_c1);
        /* (Surge multiplies the time's log2 by the tempo ratio here, not the rate: kept as Surge does it) */
        cA = f_exp2(f_min(0.0f, coeff_offset - lc[E_A] * tA));
        cD = f_exp2(f_min(0.0f, coeff_offset - lc[E_D] * tD));
        cR = e->state == EN_UBER ? 6.0f : f_exp2(f_min(0.0f, coeff_offset - lc[E_R] * tR));
        e->v_c1 += dva * cA + dvd * cD + dvr * f_min(cR, 1.0f);
        if (gate)
            e->output = e->v_c1, e->scalestage = e->output;
        else
            e->output = r_gated ? e->scalestage : e->v_c1;
        if (!gate && !dis && e->v_c1 < 1e-6f) {
            e->state = EN_IDLE;
            e->output = 0.0f;
            e->idle++;
        }
        return;
    }
    switch (e->state) {
    case EN_ATTACK: {
        int sh = (int)lc[E_AS];
        e->phase += env_rate(lc[E_A]) * tA;
        if (e->phase >= 1.0f) {
            e->phase = 1.0f;
            e->state = EN_DECAY;
        }
        e->output = sh == 0 ? f_sqrt(e->phase) : sh == 1 ? e->phase : e->phase * e->phase;
        break;
    }
    case EN_DECAY: {
        float rate = env_rate(lc[E_D]) * tD, lo, hi, s = lc[E_S];
        int sh = (int)lc[E_DS];
        if (sh == 1) {
            float sx = f_sqrt(e->phase);
            lo = e->phase - 2.0f * sx * rate + rate * rate;
            hi = e->phase + 2.0f * sx * rate + rate * rate;
            if ((s < 1e-3f && e->phase < 1e-4f) || (s == 0.0f && lc[E_D] < -7.0f))
                lo = 0.0f;
            if (rate > 1.0f && lo > s)
                lo = s;
        } else if (sh == 2) {
            float sx = f_pow(e->phase, 0.3333333f);
            lo = e->phase - 3.0f * sx * sx * rate + 3.0f * sx * rate * rate - rate * rate * rate;
            hi = e->phase + 3.0f * sx * sx * rate + 3.0f * sx * rate * rate + rate * rate * rate;
        } else {
            lo = e->phase - rate;
            hi = e->phase + rate;
        }
        e->phase = f_clamp(s, lo, hi);
        e->output = e->phase;
        break;
    }
    case EN_RELEASE:
    case EN_UBER: {
        int i, sh = (int)lc[E_RS];
        e->phase -= e->state == EN_UBER ? env_rate(-6.5f) : env_rate(lc[E_R]) * tR;
        if (!r_gated) {
            float o = e->phase;
            for (i = 0; i < sh; i++)
                o *= e->phase;
            e->output = o * e->scalestage;
        }
        if (e->phase < 0.0f) {
            e->state = EN_IDLE;
            e->output = 0.0f;
        }
        break;
    }
    default:
        e->idle++;
        break;
    }
    e->output = f_clamp(e->output, 0.0f, 1.0f);
}

/* ================================================================ LFO */
enum { LE_DELAY, LE_ATTACK, LE_HOLD, LE_DECAY, LE_RELEASE, LE_STUCK };


static inline float cubic_ipol(float y0, float y1, float y2, float y3, float mu)
{
    float a = (3.0f * (y1 - y2) - y0 + y3) * 0.5f, b = 2.0f * y2 + y0 - (5.0f * y1 + y3) * 0.5f;
    float c = (y2 - y0) * 0.5f;
    return ((a * mu + b) * mu + c) * mu + y1;
}

static float start_phase(const float *lc, const uint8_t *fl)
{
    float p = ext(lc[L_PHASE], fl[L_PHASE] & PF_EXT, 1.0f);
    if (fl[L_PHASE] & PF_EXT)
        p = 2.0f * lc[L_PHASE] - 1.0f;
    return p - f_floor(p);
}

/* the LFO's envelope alone from its start (retriggerEnvelopeFrom): the wave goes on */
SFM_COLD void lfo_env_attack(sfm_lfo_t *l, const float *lc)
{
    l->env_state = LE_DELAY;
    l->env_val = 0.0f;
    l->env_phase = 0.0f;
    if (lc[L_DELAY] <= -8.0f) {
        l->env_state = LE_ATTACK;
        if (lc[L_ATTACK] <= -8.0f) {
            l->env_state = LE_HOLD;
            l->env_val = 1.0f;
            if (lc[L_HOLD] <= -8.0f)
                l->env_state = LE_DECAY;
        }
    }
}

/* the step sequencer's next step: the shuffle's rate, the loop, the values' history (hist[0] is the step to come) */
static void seq_next(sfm_lfo_t *l, const float *lc, const uint8_t *fl, const sfm_seq_t *seq)
{
    float sh = f_clamp(ext(lc[L_PHASE], fl[L_PHASE] & PF_EXT, 1.0f), -1.99f, 1.99f);
    l->step++;
    l->shuffle_id = (l->shuffle_id + 1) & 1;
    l->ratemult = l->shuffle_id ? 1.0f / (1.0f - 0.5f * sh) : 1.0f / (1.0f + 0.5f * sh);
    if (seq->loop_end >= seq->loop_start) {
        if (l->step > seq->loop_end)
            l->step = seq->loop_start;
    } else if (l->step >= seq->loop_start) {
        l->step = (int16_t)(seq->loop_end + 1);
    }
    l->hist[0] = seq->steps[l->step & 15];
}

/* LFOModulationSource.cpp attackFrom */
SFM_COLD void lfo_attack(sfm_lfo_t *l, const float *lc, const uint8_t *fl, const uint16_t *dt, const sfm_seq_t *seq)
{
    int shape = (int)lc[L_SHAPE], i, trig = (int)lc[L_TRIG];
    if (shape == LT_MSEG || shape == LT_FORMULA)
        shape = LT_SINE;                /* (played so: lfo_run) */
    lfo_env_attack(l, lc);
    l->ratemult = 1.0f;
    l->shuffle_id = 0;
    l->retrig = 0;
    if (shape != LT_ENVELOPE) {
        float ps = shape == LT_STEPSEQ ? 0.0f : start_phase(lc, fl);
        switch (trig) {
        case LM_RANDOM:
            l->phase = rand01();
            l->step = seq && seq->loop_end > 0 ? (int16_t)(sfm_rand() % (uint32_t)seq->loop_end & 15u) : 0;
            break;
        default:                        /* key trigger; free run without a transport starts at its phase too */
            l->phase = ps;
            l->step = seq && trig == LM_FREERUN ? seq->loop_start & 15 : 0;
            break;
        }
    } else {
        l->step = 0;
    }
    for (i = 0; i < 4; i++)
        l->hist[i] = 0.0f;
    switch (shape) {
    case LT_SNH:
    case LT_NOISE: {                    /* (moved on a few values first: from silence the first is always the same) */
        float c = dt[L_DEFORM] == 1 && shape == LT_SNH ? 0.0f : f_clamp(lc[L_DEFORM], -1.0f, 1.0f);
        l->noise1 = l->noise2 = 0.0f;
        for (i = 0; i < 2; i++)
            correlated_noise(&l->noise1, &l->noise2, c);
        for (i = 3; i >= 0; i--)
            l->hist[i] = correlated_noise(&l->noise1, &l->noise2, c) * (shape == LT_NOISE ? l->phase : 1.0f);
        l->iout = l->hist[0];
        if (shape == LT_NOISE)
            l->phase = 0.0f;
        break;
    }
    case LT_STEPSEQ:                    /* (hist[1] is the step playing, hist[0] the next) */
        if (seq) {
            l->hist[1] = seq->steps[l->step & 15];
            l->hist[2] = seq->steps[(l->step + 15) & 15];
            l->hist[3] = seq->steps[(l->step + 14) & 15];
            seq_next(l, lc, fl, seq);
        }
        break;
    case LT_TRI:                        /* a bipolar triangle and a unipolar sine start from their zero */
        if (lc[L_UNI] <= 0.5f)
            l->phase += 0.25f;
        break;
    case LT_SINE:
        if (lc[L_UNI] > 0.5f)
            l->phase += 0.75f;
        break;
    default:
        break;
    }
    if (l->phase >= 1.0f)
        l->phase -= 1.0f;
}

void lfo_release(sfm_lfo_t *l, const float *lc, const uint8_t *fl)
{
    (void)fl;
    if (lc[L_RELEASE] < 5.0f) {
        l->env_release_start = l->env_val;
        l->env_phase = 0.0f;
        l->env_state = LE_RELEASE;
    }
}

static float bend1(float x, float d)
{
    float a = 0.5f * f_clamp(d, -3.0f, 3.0f);
    x = x - a * x * x + a;
    return x - a * x * x + a;
}
static float bend2(float x, float d) { return x + 4.5f * d * f_sin_turn(x) / PI2; }
static float bend3(float x, float d)
{
    x += 0.25f;
    x += 4.5f * d * f_sin_turn(x) / PI2;
    return x - (0.25f + d / PI2);
}
static float bend(float x, float d, int type)
{
    if (type == 1)
        return d >= -1.0f / 4.5f ? bend2(x, d) : bend2(x, d) / (1.0f - ((d + 1.0f / 4.5f) / 1.6f));
    if (type == 2)
        return bend3(x, d) / (1.0f + 0.5f * f_abs(d)) - 0.06f * d;
    return bend1(x, d);
}

void lfo_run(sfm_lfo_t *l, const float *lc, const uint8_t *fl, const uint16_t *dt, const sfm_seq_t *seq)
{
    int shape = (int)lc[L_SHAPE], dtype = dt[L_DEFORM];
    float frate, useenv, mag, io2, d = lc[L_DEFORM];
    if (shape == LT_MSEG || shape == LT_FORMULA)
        shape = LT_SINE;
    l->retrig = 0;
    if ((fl[L_RATE] & PF_DEACT) && (int)lc[L_TRIG] == LM_KEYTRIGGER) {   /* RATE off: PHASE moves the wave by hand */
        l->phase = start_phase(lc, fl) + (shape == LT_TRI && lc[L_UNI] <= 0.5f ? 0.25f : 0.0f);
        l->phase -= f_floor(l->phase);
    }
    frate = (fl[L_RATE] & PF_DEACT) ? 0.0f : (float)BLK * SFM_SR_INV * f_exp2(lc[L_RATE]) * ts_rate(fl[L_RATE]);
    l->phase += frate * l->ratemult;
    if (frate == 0.0f && l->phase == 0.0f && shape == LT_STEPSEQ)
        l->phase = 0.001f;
    /* the DAHDSR envelope */
    if (l->env_state != LE_STUCK) {
        float er = 0.0f, sus = lc[L_SUSTAIN];
        switch (l->env_state) {
        case LE_DELAY: er = env_rate(lc[L_DELAY]) * ts_rate(fl[L_DELAY]); break;
        case LE_ATTACK: er = env_rate(lc[L_ATTACK]) * ts_rate(fl[L_ATTACK]); break;
        case LE_HOLD: er = env_rate(lc[L_HOLD]) * ts_rate(fl[L_HOLD]); break;
        case LE_DECAY: er = env_rate(lc[L_DECAY]) * ts_rate(fl[L_DECAY]); break;
        case LE_RELEASE: er = env_rate(lc[L_RELEASE]) * ts_rate(fl[L_RELEASE]); break;
        default: break;
        }
        l->env_phase += er;
        if (l->env_phase > 1.0f) {
            switch (l->env_state) {
            case LE_DELAY: l->env_state = LE_ATTACK; l->env_phase = 0.0f; break;
            case LE_ATTACK: l->env_state = LE_HOLD; l->env_phase = 0.0f; break;
            case LE_HOLD: l->env_state = LE_DECAY; l->env_phase = 0.0f; break;
            case LE_DECAY: l->env_state = LE_STUCK; l->env_phase = 0.0f; l->env_val = sus; break;
            case LE_RELEASE: l->env_state = LE_STUCK; l->env_phase = 0.0f; l->env_val = 0.0f; break;
            default: break;
            }
        }
        switch (l->env_state) {
        case LE_DELAY: l->env_val = 0.0f; break;
        case LE_ATTACK: l->env_val = l->env_phase; break;
        case LE_HOLD: l->env_val = 1.0f; break;
        case LE_DECAY: l->env_val = (1.0f - l->env_phase) + l->env_phase * sus; break;
        case LE_RELEASE: l->env_val = (1.0f - l->env_phase) * l->env_release_start; break;
        default: break;
        }
    }
    /* a new cycle */
    if (l->phase >= 1.0f || l->phase < 0.0f) {
        l->phase -= f_floor(l->phase);
        switch (shape) {
        case LT_SNH:
            if (dtype == 1) {
                l->hist[3] = l->hist[2], l->hist[2] = l->hist[1], l->hist[1] = l->hist[0];
                l->hist[0] = correlated_noise(&l->noise1, &l->noise2, 0.0f);
            } else {
                l->iout = correlated_noise(&l->noise1, &l->noise2, f_clamp(d, -1.0f, 1.0f));
            }
            break;
        case LT_NOISE:
            l->hist[3] = l->hist[2], l->hist[2] = l->hist[1], l->hist[1] = l->hist[0];
            l->hist[0] = correlated_noise(&l->noise1, &l->noise2, f_clamp(d, -1.0f, 1.0f));
            break;
        case LT_STEPSEQ:
            if (seq) {
                /* the step gone to retriggers the envelopes (its bit in each 16: both, the filter's, the amp's) */
                uint32_t st = (uint32_t)l->step & 15u;
                l->retrig = (uint8_t)((seq->trigmask >> st & 1u ? 3u : 0u) | (seq->trigmask >> (16u + st) & 1u) << 1 |
                                      ((uint32_t)seq->trigmask_hi >> st & 1u));
                l->hist[3] = l->hist[2], l->hist[2] = l->hist[1], l->hist[1] = l->hist[0];
                seq_next(l, lc, fl, seq);
            }
            break;
        default:
            break;
        }
    }
    useenv = (fl[L_DELAY] & PF_DEACT) ? 1.0f : l->env_val;
    switch (shape) {
    case LT_SINE:
        l->iout = bend(f_sin_turn(l->phase), d, dtype);
        break;
    case LT_TRI:
        l->iout = bend(-1.0f + 4.0f * (l->phase > 0.5f ? 1.0f - l->phase : l->phase), d, dtype);
        break;
    case LT_RAMP:
        l->iout = bend(1.0f - 2.0f * l->phase, d, dtype);
        break;
    case LT_SQUARE:
        l->iout = l->phase > 0.5f + 0.5f * d ? -1.0f : 1.0f;
        break;
    case LT_SNH:
        if (dtype == 1) {
            float ph = l->phase;
            if (d > 0.5f) {
                float lin = (1.0f - ph) * l->hist[2] + ph * l->hist[1];
                float cub = cubic_ipol(l->hist[3], l->hist[2], l->hist[1], l->hist[0], ph);
                l->iout = (2.0f - 2.0f * d) * lin + (2.0f * d - 1.0f) * cub;
            } else if (d > -0.0001f) {
                float cf = f_clamp(ph / (2.0f * d + 0.00001f), 0.0f, 1.0f);
                l->iout = (1.0f - cf) * l->hist[2] + cf * l->hist[1];
            } else if (d > -0.5f) {
                l->iout = f_clamp((1.0f - ph) / (-2.0f * d + 0.00001f), 0.0f, 1.0f) * l->hist[1];
            } else {
                l->iout = (1.0f - f_clamp(ph / (2.0f + 2.0f * d + 0.00001f), 0.0f, 1.0f)) * l->hist[1];
            }
        }
        break;
    case LT_NOISE:
        l->iout = cubic_ipol(l->hist[3], l->hist[2], l->hist[1], l->hist[0], l->phase);
        break;
    case LT_ENVELOPE:
        if (dtype == 1) {
            float ev = l->env_val;
            l->iout = ev > 0.0f ? (d > 0.0f ? f_pow(ev, 1.0f + 9.0f * d) : f_pow(ev, 1.0f / (1.0f + 4.0f * f_abs(d)))) / ev
                                : 0.0f;
        } else if (dtype == 2) {        /* noise on the envelope, or the envelope in steps */
            float ev = l->env_val, q = 24.0f * d;
            if (d < 0.0f)
                ev += 0.2f * correlated_noise(&l->noise1, &l->noise2, 1.0f + f_max(d, -1.0f));
            else if (q > 1.0f)
                ev = f_floor(ev * q + 0.5f) / q;
            l->iout = l->env_val != 0.0f ? ev / l->env_val : ev;
        } else {
            l->iout = (1.0f - d) + d * l->env_val;
        }
        break;
    case LT_STEPSEQ: {
        float ph = l->phase;
        if (frate == 0.0f && seq) {     /* no rate: the phase picks the step out of all 16 */
            int st = (int)(ph * 16.0f) & 15, last = seq->loop_end > seq->loop_start ? seq->loop_end : seq->loop_start;
            int n = seq->loop_end - seq->loop_start;
            n = (n < 0 ? -n : n) + 1;
            ph = ph * 16.0f - (float)st;
            while (st > last && st >= 0)
                st -= n;
            for (int i = 0; i < 4; i++)
                l->hist[i] = seq->steps[(st + 17 - i) & 15];
        }
        if (dtype == 1 && d > -0.0001f) {   /* (type 2, from Shortcircuit: each step's value in its middle) */
            int hi = ph > 0.5f;
            float a = l->hist[hi ? 1 : 2], b = l->hist[hi ? 0 : 1], cf;
            if (d > 0.5f) {
                float lin, qbs = 0.5f * (l->hist[0] * ph * ph + l->hist[1] * (-2.0f * ph * ph + 2.0f * ph + 1.0f) +
                                         l->hist[2] * (ph * ph - 2.0f * ph + 1.0f));
                cf = hi ? ph - 0.5f : ph + 0.5f;
                lin = (1.0f - cf) * a + cf * b;
                l->iout = (2.0f - 2.0f * d) * lin + (2.0f * d - 1.0f) * qbs;
            } else {
                cf = f_clamp(0.5f + (hi ? ph - 1.0f : ph) / (2.0f * d + 0.00001f), 0.0f, 1.0f);
                l->iout = (1.0f - cf) * a + cf * b;
            }
        } else if (d > 0.5f) {
            float lin = (1.0f - ph) * l->hist[2] + ph * l->hist[1];
            float cub = cubic_ipol(l->hist[3], l->hist[2], l->hist[1], l->hist[0], ph);
            l->iout = (2.0f - 2.0f * d) * lin + (2.0f * d - 1.0f) * cub;
        } else if (d > -0.0001f) {
            float cf = f_clamp(ph / (2.0f * d + 0.00001f), 0.0f, 1.0f);
            l->iout = (1.0f - cf) * l->hist[2] + cf * l->hist[1];
        } else if (d > -0.5f) {
            l->iout = f_clamp((1.0f - ph) / (-2.0f * d + 0.00001f), 0.0f, 1.0f) * l->hist[1];
        } else {
            l->iout = (1.0f - f_clamp(ph / (2.0f + 2.0f * d + 0.00001f), 0.0f, 1.0f)) * l->hist[1];
        }
        break;
    }
    default:
        break;
    }
    io2 = l->iout;
    if (lc[L_UNI] > 0.5f)
        io2 = shape != LT_STEPSEQ ? 0.5f + 0.5f * io2 : f_max(0.0f, io2);
    mag = f_clamp(ext(lc[L_MAG], 0, 1.0f), -3.0f, 3.0f);
    l->out[0] = useenv * mag * io2;
    l->out[1] = io2;
    l->out[2] = useenv;
}
