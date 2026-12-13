/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's sound engine (sfm.h). The oscillator is Surge XT's "Modern" oscillator
 * (src/common/dsp/oscillators/ModernOscillator.cpp: differentiated polynomial waveforms, DPW), ported from C++ doubles
 * to C floats, one unison voice. The filter is the Cytomic (Andy Simper) state-variable filter that Surge's sst-filters
 * and sst-basic-blocks use. The envelopes follow Surge's ADSR times (log2 seconds, -8 .. 5).
 * Surge XT is Copyright 2018-2024 its authors (and 2004-2018 Claes Johanson, Vember Audio), GPL-3.0-or-later. */
#include "sfm.h"
#include "fmath.h"

volatile sfm_params_t sfm_p;

/* ================================================================ the note ring (main loop -> render) */
#define RING 64u
static volatile uint32_t ring[RING];
static volatile uint32_t ring_w, ring_r;
enum { EV_ON = 1, EV_OFF, EV_ALL };

static void push(uint32_t ev)
{
    uint32_t w = ring_w;
    if (w - ring_r >= RING)
        return;                         /* full: dropped (64 notes inside 5.8 ms will not happen) */
    ring[w & (RING - 1u)] = ev;
    ring_w = w + 1u;
}
void sfm_note_on(int note, int vel) { push(EV_ON | (uint32_t)(note & 127) << 8 | (uint32_t)(vel & 127) << 16); }
void sfm_note_off(int note) { push(EV_OFF | (uint32_t)(note & 127) << 8); }
void sfm_all_off(void) { push(EV_ALL); }

/* ================================================================ the Modern oscillator (DPW) */
/* phase p in [0, 1) maps to [-1, 1]; the generators are the waveforms' second antiderivatives, and the output is
 * their numerical second difference over (p, p - dp, p - 2 dp), scaled by 1 / (4 dp^2). Away from a corner the
 * analytic value at the lagged centre p - dp is exactly that, so only samples near a corner pay for the difference. */
#define ONE_SIXTH 0.16666667f

static inline __attribute__((always_inline)) float saw_gen(float p01)
{
    float p = (p01 - 0.5f) * 2.0f;
    return (p * p * p - p) * ONE_SIXTH;
}

static inline __attribute__((always_inline)) float saw_comp(float p, float dp)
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

static inline __attribute__((always_inline)) float tri_gen(float p01)
{
    float p = (p01 - 0.5f) * 2.0f, tp = p + 0.5f, q;
    if (tp > 1.0f)
        tp -= 2.0f;
    q = tp < 0.0f ? -1.0f : 1.0f;
    return (2.0f + tp * tp * (3.0f - 2.0f * q * tp)) * ONE_SIXTH;
}

static inline __attribute__((always_inline)) float tri_comp(float p, float dp)
{
    float p1, p2;
    if (f_abs(p - 0.25f) >= 3.0f * dp && f_abs(p - 0.75f) >= 3.0f * dp) {
        float pc = p - dp, x, tp, q;
        if (pc < 0.0f)
            pc += 1.0f;
        x = (pc - 0.5f) * 2.0f;
        tp = x + 0.5f;
        if (tp > 1.0f)
            tp -= 2.0f;
        q = tp < 0.0f ? -1.0f : 1.0f;
        return 1.0f - 2.0f * q * tp;
    }
    p1 = p - dp;
    if (p1 < 0.0f)
        p1 += 1.0f;
    p2 = p - 2.0f * dp;
    if (p2 < 0.0f)
        p2 += 1.0f;
    return (tri_gen(p) + tri_gen(p2) - 2.0f * tri_gen(p1)) * (0.25f / (dp * dp));
}

/* ================================================================ voices */
enum { ST_OFF, ST_ATT, ST_DEC, ST_REL };

typedef struct {
    int st;                             /* ST_* */
    float lv;                           /* level 0..1 */
} env_t;

typedef struct {
    int note, gate;
    uint32_t age;
    float vel;                          /* 0..1 */
    /* the Modern oscillator's state (Surge: phase, sphase, sReset, sTurnFrac, sTurnVal, sprior) */
    float phase, sphase, turn_frac, turn_val, prior;
    int reset;
    /* the SVF's two integrators */
    float ic1, ic2;
    env_t aeg, feg;
    float amp;                          /* the amp at the end of the last sub-block (interpolated across the next) */
} voice_t;

static voice_t vo[SFM_VOICES];
static uint32_t age_now;

static float note_dp(float note)        /* phase per sample for a MIDI note, capped at 0.5 as Surge does */
{
    float dp = 440.0f * f_exp2((note - 69.0f) * (1.0f / 12.0f)) * (1.0f / SFM_SR);
    return dp > 0.5f ? 0.5f : dp;
}

static void env_gate(env_t *e) { e->st = ST_ATT; }
static void env_release(env_t *e)
{
    if (e->st != ST_OFF)
        e->st = ST_REL;
}

/* one sub-block of an envelope: attack linear, decay and release exponential (about -30 dB at their time) */
static float env_step(env_t *e, const volatile sfm_adsr_t *a)
{
    float secs, k;
    switch (e->st) {
    case ST_ATT:
        secs = f_exp2(a->a);
        e->lv += (float)SFM_SUB / (SFM_SR * secs);
        if (e->lv >= 1.0f) {
            e->lv = 1.0f;
            e->st = ST_DEC;
        }
        break;
    case ST_DEC:
        secs = f_exp2(a->d);
        k = 1.0f - f_exp2(-5.0f * (float)SFM_SUB / (SFM_SR * secs));
        e->lv += (a->s - e->lv) * k;
        break;
    case ST_REL:
        secs = f_exp2(a->r);
        k = 1.0f - f_exp2(-5.0f * (float)SFM_SUB / (SFM_SR * secs));
        e->lv -= e->lv * k;
        if (e->lv < 0.0001f) {
            e->lv = 0.0f;
            e->st = ST_OFF;
        }
        break;
    default:
        break;
    }
    return e->lv;
}

static void voice_free(voice_t *v)
{
    v->aeg.st = v->feg.st = ST_OFF;
    v->aeg.lv = v->feg.lv = 0.0f;
    v->gate = 0;
    v->amp = 0.0f;
}

void sfm_init(void)
{
    uint32_t i;
    for (i = 0; i < SFM_VOICES; i++)
        voice_free(&vo[i]);
    ring_w = ring_r = 0;
    sfm_p.saw = 1.0f;
    sfm_p.pulse = 0.0f;
    sfm_p.tri = 0.0f;
    sfm_p.width = 0.5f;
    sfm_p.sync = 0.0f;
    sfm_p.ftype = SFM_FT_LP;
    sfm_p.cutoff = 30.0f;
    sfm_p.reso = 0.3f;
    sfm_p.fenv = 24.0f;
    sfm_p.ktrack = 0.5f;
    sfm_p.aeg.a = -8.0f;
    sfm_p.aeg.d = -2.0f;
    sfm_p.aeg.s = 0.7f;
    sfm_p.aeg.r = -2.0f;
    sfm_p.feg.a = -8.0f;
    sfm_p.feg.d = -1.5f;
    sfm_p.feg.s = 0.2f;
    sfm_p.feg.r = -1.5f;
    sfm_p.drive = 1.0f;
    sfm_p.vel_amp = 0.5f;
    sfm_p.volume = 0.8f;
}

static void note_on(int note, int vel)
{
    uint32_t i, best = 0, best_age = 0;
    voice_t *v = 0;
    for (i = 0; i < SFM_VOICES && !v; i++)          /* the same note again: that voice */
        if (vo[i].aeg.st != ST_OFF && vo[i].note == note)
            v = &vo[i];
    for (i = 0; i < SFM_VOICES && !v; i++)          /* a free voice */
        if (vo[i].aeg.st == ST_OFF) {
            v = &vo[i];
            v->phase = v->sphase = 0.0f;            /* Surge's retrigger on: start at phase 0 */
            v->turn_frac = v->turn_val = v->prior = 0.0f;
            v->reset = 0;
            v->ic1 = v->ic2 = 0.0f;
        }
    if (!v) {                                       /* else the oldest, released ones first */
        for (i = 0; i < SFM_VOICES; i++) {
            uint32_t a = age_now - vo[i].age + (vo[i].gate ? 0u : 0x40000000u);
            if (a >= best_age) {
                best_age = a;
                best = i;
            }
        }
        v = &vo[best];
    }
    v->note = note;
    v->gate = 1;
    v->vel = (float)vel * (1.0f / 127.0f);
    v->age = age_now++;
    env_gate(&v->aeg);
    env_gate(&v->feg);
}

static void note_off(int note)
{
    uint32_t i;
    for (i = 0; i < SFM_VOICES; i++)
        if (vo[i].gate && vo[i].note == note) {
            vo[i].gate = 0;
            env_release(&vo[i].aeg);
            env_release(&vo[i].feg);
        }
}

static void events(void)
{
    while (ring_r != ring_w) {
        uint32_t ev = ring[ring_r & (RING - 1u)];
        ring_r = ring_r + 1u;
        switch (ev & 0xFFu) {
        case EV_ON:
            note_on((int)(ev >> 8 & 127u), (int)(ev >> 16 & 127u));
            break;
        case EV_OFF:
            note_off((int)(ev >> 8 & 127u));
            break;
        case EV_ALL: {
            uint32_t i;
            for (i = 0; i < SFM_VOICES; i++)
                voice_free(&vo[i]);
            break;
        }
        }
    }
}

int sfm_active(void)
{
    int i, n = 0;
    for (i = 0; i < (int)SFM_VOICES; i++)
        n += vo[i].aeg.st != ST_OFF;
    return n;
}

/* one voice's sub-block of SFM_SUB samples, added to out */
static void voice_run(voice_t *v, float *out)
{
    const float note = (float)v->note;
    float dp = note_dp(note);
    float sync = sfm_p.sync;
    float dsp = sync > 0.0001f ? note_dp(note + sync) : dp;
    int synced = sync > 0.0001f;
    float sawm = 0.5f * sfm_p.saw, sqrm = 0.5f * sfm_p.pulse, trim = 0.5f * sfm_p.tri;
    float pw_half = 1.0f - f_clamp(sfm_p.width, 0.01f, 0.99f);     /* Surge: pwidth = 2 (1 - width), halved */
    float a0 = v->amp, a1, fe, cut, f, g, k, a_1, a_2, a_3, ic1 = v->ic1, ic2 = v->ic2, da;
    int type = sfm_p.ftype;
    uint32_t i;

    /* the envelopes and the filter's coefficients, once a sub-block as Surge does */
    a1 = env_step(&v->aeg, &sfm_p.aeg);
    a1 = a1 * a1 * a1;                  /* Surge's amp curve: the level cubed */
    a1 *= 1.0f - sfm_p.vel_amp + sfm_p.vel_amp * v->vel;
    fe = env_step(&v->feg, &sfm_p.feg);
    cut = sfm_p.cutoff + sfm_p.ktrack * (note - 69.0f) + sfm_p.fenv * fe;
    f = 440.0f * f_exp2(f_clamp(cut, -72.0f, 72.0f) * (1.0f / 12.0f)) * (1.0f / SFM_SR);
    f = f_clamp(f, 0.0002f, 0.45f);
    g = f_tan_pi(f);
    k = 2.0f - 1.96f * f_clamp(sfm_p.reso, 0.0f, 1.0f);
    a_1 = 1.0f / (1.0f + g * (g + k));
    a_2 = g * a_1;
    a_3 = g * a_2;
    da = (a1 - a0) * (1.0f / (float)SFM_SUB);

    for (i = 0; i < SFM_SUB; i++) {
        float p = v->sphase, res, v0, v1, v2, y;
        if (synced) {
            /* under sync every sample takes the full numerical difference (Surge's syncActive branch) */
            float denom = 0.25f / (dsp * dsp), sb[3], ob[3], tb[3];
            float ph[3];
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
            {
                float saw = sb[0] + sb[2] - 2.0f * sb[1];
                float sawoff = ob[0] + ob[2] - 2.0f * ob[1];
                float tri = tb[0] + tb[2] - 2.0f * tb[1];
                res = (sawm * saw + trim * tri + sqrm * (sawoff - saw)) * denom;
            }
        } else {
            float sawv = saw_comp(p, dsp), poff = p + pw_half;
            if (poff >= 1.0f)
                poff -= 1.0f;
            res = sawm * sawv + sqrm * (saw_comp(poff, dsp) - sawv);
            if (trim != 0.0f)
                res += trim * tri_comp(p, dsp);
        }
        res = res * (1.0f - v->turn_frac) + v->turn_frac * v->turn_val;

        /* the phases (Surge: the master clock phase, the heard one sphase, and the reset every other turn) */
        v->phase += dp;
        v->sphase += dsp;
        v->turn_frac = 0.0f;
        if (v->phase > 1.0f) {
            v->phase -= 1.0f;
            if (v->reset) {
                float sp = v->phase * dsp / dp;
                v->sphase = sp - f_floor(sp);
                if (synced)
                    v->turn_frac = 0.5f;
                v->turn_val = res + (v->prior - res) * dsp;
            }
            v->reset = !v->reset;
        }
        v->prior = res;
        if (v->sphase > 1.0f)
            v->sphase -= 1.0f;

        /* the SVF (Cytomic): v1 band, v2 low */
        v0 = res;
        {
            float v3 = v0 - ic2;
            v1 = a_1 * ic1 + a_2 * v3;
            v2 = ic2 + a_2 * ic1 + a_3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
        }
        switch (type) {
        case SFM_FT_BP:
            y = v1;
            break;
        case SFM_FT_HP:
            y = v0 - k * v1 - v2;
            break;
        case SFM_FT_NOTCH:
            y = v0 - k * v1;
            break;
        default:
            y = v2;
            break;
        }
        a0 += da;
        out[i] += y * a0;
    }
    v->ic1 = ic1;
    v->ic2 = ic2;
    v->amp = a1;
    if (v->aeg.st == ST_OFF)
        voice_free(v);
}

void sfm_render(int32_t *lr, uint32_t n, float gain)
{
    float buf[SFM_SUB];
    uint32_t at = 0, i, j;
    float vol = sfm_p.volume * 0.7f, drive = sfm_p.drive;
    float makeup = 1.0f / drive;        /* the drive saturates, it does not get much louder */
    events();
    while (at < n) {
        uint32_t m = n - at < SFM_SUB ? n - at : SFM_SUB;
        for (i = 0; i < SFM_SUB; i++)
            buf[i] = 0.0f;
        for (j = 0; j < SFM_VOICES; j++)
            if (vo[j].aeg.st != ST_OFF)
                voice_run(&vo[j], buf);
        for (i = 0; i < m; i++) {
            float y = f_soft(buf[i] * vol * drive) * (drive > 1.0f ? 0.5f + 0.5f * makeup : 1.0f);
            int32_t s = (int32_t)(y * gain);
            lr[2u * (at + i)] = s;
            lr[2u * (at + i) + 1u] = s;
        }
        at += m;
    }
}
