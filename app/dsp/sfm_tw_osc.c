/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Plaits' oscillators (plaits/dsp/oscillator/), in C for SurgeFM's Twist oscillator.
 *
 * Plaits and stmlib: Copyright 2016-2021 Emilie Gillet (emilie.o.gillet@gmail.com), MIT licence:
 * Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
 * documentation files (the "Software"), to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and
 * to permit persons to whom the Software is furnished to do so, subject to the following conditions: The above
 * copyright notice and this permission notice shall be included in all copies or substantial portions of the
 * Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT
 * LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT
 * SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
 * OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE. */
#include "sfm_twist.h"

uint32_t tw_rng = 0x21u;

/* ---------------------------------------------------------------- oscillator.h: Oscillator */
void tw_osc_init(tw_osc_t *o)
{
    o->phase = 0.5f, o->next = 0.0f, o->lp = 1.0f, o->hp = 0.0f, o->high = 1, o->freq = 0.001f, o->pw = 0.5f;
}

void tw_osc_render(tw_osc_t *o, int shape, float frequency, float pw, const float *efm, float *out, size_t n)
{
    tw_pi_t fm, pwm;
    float next = o->next;
    if (!efm) {
        TW_CLAMP(frequency, TW_MINF, TW_MAXF);
        TW_CLAMP(pw, f_abs(frequency) * 2.0f, 1.0f - 2.0f * f_abs(frequency));
    }
    pi_init(&fm, &o->freq, frequency, n);
    pi_init(&pwm, &o->pw, pw, n);
    while (n--) {
        float th = next, f = pi_next(&fm), w;
        next = 0.0f;
        if (efm) {
            f *= (1.0f + *efm++);
            TW_CLAMP(f, -TW_MAXF, TW_MAXF);   /* (through zero, with external FM) */
        }
        w = (shape == OSH_SQUARE_TRI || shape == OSH_TRIANGLE) ? 0.5f : pi_next(&pwm);
        if (efm)
            TW_CLAMP(w, f_abs(f) * 2.0f, 1.0f - 2.0f * f_abs(f));
        o->phase += f;
        if (shape <= OSH_SAW) {
            if (o->phase >= 1.0f) {
                float t;
                o->phase -= 1.0f;
                t = o->phase / f;
                th -= tw_this_blep(t), next -= tw_next_blep(t);
            } else if (efm && o->phase < 0.0f) {
                float t = o->phase / f;
                o->phase += 1.0f;
                th += tw_this_blep(t), next += tw_next_blep(t);
            }
            next += o->phase;
            if (shape == OSH_SAW)
                *out++ = 2.0f * th - 1.0f;
            else {
                o->lp += 0.25f * ((o->hp - th) - o->lp);
                *out++ = 4.0f * o->lp;
                o->hp = th;
            }
        } else if (shape <= OSH_SLOPE) {
            float up = 2.0f, down = 2.0f;
            if (shape == OSH_SLOPE)
                up = 1.0f / w, down = 1.0f / (1.0f - w);
            if (o->high ^ (o->phase < w)) {
                float t = (o->phase - w) / f, d = (up + down) * f;
                if (efm && f < 0.0f)
                    d = -d;
                th -= tw_this_iblep(t) * d, next -= tw_next_iblep(t) * d;
                o->high = o->phase < w;
            }
            if (o->phase >= 1.0f) {
                float t, d;
                o->phase -= 1.0f;
                t = o->phase / f, d = (up + down) * f;
                th += tw_this_iblep(t) * d, next += tw_next_iblep(t) * d;
                o->high = 1;
            } else if (efm && o->phase < 0.0f) {
                float t = o->phase / f, d;
                o->phase += 1.0f;
                d = (up + down) * f;
                th -= tw_this_iblep(t) * d, next -= tw_next_iblep(t) * d;
                o->high = 0;
            }
            next += o->high ? o->phase * up : 1.0f - (o->phase - w) * down;
            *out++ = 2.0f * th - 1.0f;
        } else {
            if (o->high ^ (o->phase >= w)) {
                float t = (o->phase - w) / f, d = 1.0f;
                if (efm && f < 0.0f)
                    d = -d;
                th += tw_this_blep(t) * d, next += tw_next_blep(t) * d;
                o->high = o->phase >= w;
            }
            if (o->phase >= 1.0f) {
                float t;
                o->phase -= 1.0f;
                t = o->phase / f;
                th -= tw_this_blep(t), next -= tw_next_blep(t);
                o->high = 0;
            } else if (efm && o->phase < 0.0f) {
                float t = o->phase / f;
                o->phase += 1.0f;
                th += tw_this_blep(t), next += tw_next_blep(t);
                o->high = 1;
            }
            next += o->phase < w ? 0.0f : 1.0f;
            if (shape == OSH_SQUARE_TRI) {
                const float k = f * 0.0625f;
                th = 128.0f * (th - 0.5f);
                o->lp += k * (th - o->lp);
                *out++ = o->lp;
            } else if (shape == OSH_SQUARE_DARK) {
                const float k = f * 2.0f;
                th = 4.0f * (th - 0.5f);
                o->lp += k * (th - o->lp);
                *out++ = o->lp;
            } else if (shape == OSH_SQUARE_BRIGHT) {
                const float k = f * 2.0f;
                th = 2.0f * th - 1.0f;
                o->lp += k * (th - o->lp);
                *out++ = (th - o->lp) * 0.5f;
            } else
                *out++ = 2.0f * th - 1.0f;
        }
    }
    o->next = next;
    pi_end(&fm), pi_end(&pwm);
}

/* ---------------------------------------------------------------- variable_shape_oscillator.h */
void tw_vshape_init(tw_vshape_t *o)
{
    o->mphase = o->sphase = o->next = 0.0f, o->prev_pw = 0.5f, o->high = 0;
    o->mfreq = 0.0f, o->sfreq = 0.01f, o->pw = 0.5f, o->ws = 0.0f;
}

static float vs_naive(float phase, float pw, float up, float down, float tri, float sq)
{
    float saw = phase, square = phase < pw ? 0.0f : 1.0f, triangle = phase < pw ? phase * up : 1.0f - (phase - pw) * down;
    saw += (square - saw) * sq;
    saw += (triangle - saw) * tri;
    return saw;
}

void tw_vshape_render(tw_vshape_t *o, int sync, float mfreq, float freq, float pw, float ws, float *out, size_t n)
{
    tw_pi_t mfm, fm, pwm, wsm;
    float next = o->next;
    if (mfreq >= TW_MAXF)
        mfreq = TW_MAXF;
    if (freq >= TW_MAXF)
        freq = TW_MAXF;
    if (freq >= 0.25f)
        pw = 0.5f;
    else
        TW_CLAMP(pw, freq * 2.0f, 1.0f - 2.0f * freq);
    pi_init(&mfm, &o->mfreq, mfreq, n);
    pi_init(&fm, &o->sfreq, freq, n);
    pi_init(&pwm, &o->pw, pw, n);
    pi_init(&wsm, &o->ws, ws, n);
    while (n--) {
        int reset = 0, trans = 0;
        float rt = 0.0f, th = next, mf, sf, w, shape, sq, tri, up, down;
        next = 0.0f;
        mf = pi_next(&mfm), sf = pi_next(&fm), w = pi_next(&pwm), shape = pi_next(&wsm);
        sq = f_max(shape - 0.5f, 0.0f) * 2.0f;
        tri = f_max(1.0f - shape * 2.0f, 0.0f);
        up = 1.0f / w, down = 1.0f / (1.0f - w);
        if (sync) {
            o->mphase += mf;
            if (o->mphase >= 1.0f) {
                float at, v;
                o->mphase -= 1.0f;
                rt = o->mphase / mf;
                at = o->sphase + (1.0f - rt) * sf;
                reset = 1;
                if (at >= 1.0f)
                    at -= 1.0f, trans = 1;
                if (!o->high && at >= w)
                    trans = 1;
                v = vs_naive(at, w, up, down, tri, sq);
                th -= v * tw_this_blep(rt), next -= v * tw_next_blep(rt);
            }
        }
        o->sphase += sf;
        while (trans || !reset) {
            if (!o->high) {
                float t, step;
                if (o->sphase < w)
                    break;
                t = (o->sphase - w) / (o->prev_pw - w + sf);
                step = (up + down) * sf * tri;
                th += sq * tw_this_blep(t), next += sq * tw_next_blep(t);
                th -= step * tw_this_iblep(t), next -= step * tw_next_iblep(t);
                o->high = 1;
            }
            if (o->high) {
                float t, step;
                if (o->sphase < 1.0f)
                    break;
                o->sphase -= 1.0f;
                t = o->sphase / sf;
                step = (up + down) * sf * tri;
                th -= (1.0f - tri) * tw_this_blep(t), next -= (1.0f - tri) * tw_next_blep(t);
                th += step * tw_this_iblep(t), next += step * tw_next_iblep(t);
                o->high = 0;
            }
        }
        if (sync && reset)
            o->sphase = rt * sf, o->high = 0;
        next += vs_naive(o->sphase, w, up, down, tri, sq);
        o->prev_pw = w;
        *out++ = 2.0f * th - 1.0f;
    }
    o->next = next;
    pi_end(&mfm), pi_end(&fm), pi_end(&pwm), pi_end(&wsm);
}

/* ---------------------------------------------------------------- variable_saw_oscillator.h */
#define VSAW_NOTCH 0.2f
void tw_vsaw_init(tw_vsaw_t *o)
{
    o->phase = o->next = 0.0f, o->prev_pw = 0.5f, o->high = 0, o->freq = 0.01f, o->pw = 0.5f, o->ws = 0.0f;
}

void tw_vsaw_render(tw_vsaw_t *o, float freq, float pw, float ws, float *out, size_t n)
{
    tw_pi_t fm, pwm, wsm;
    float next = o->next;
    if (freq >= TW_MAXF)
        freq = TW_MAXF;
    if (freq >= 0.25f)
        pw = 0.5f;
    else
        TW_CLAMP(pw, freq * 2.0f, 1.0f - 2.0f * freq);
    pi_init(&fm, &o->freq, freq, n);
    pi_init(&pwm, &o->pw, pw, n);
    pi_init(&wsm, &o->ws, ws, n);
    while (n--) {
        float th = next, f = pi_next(&fm), w = pi_next(&pwm), shape = pi_next(&wsm);
        float tri = shape, notch_a = 1.0f - shape, up = 1.0f / w, down = 1.0f / (1.0f - w), ns, triangle;
        next = 0.0f;
        o->phase += f;
        if (!o->high && o->phase >= w) {
            const float step = (up + down) * f * tri, notch = (VSAW_NOTCH + 1.0f - w) * notch_a;
            const float t = (o->phase - w) / (o->prev_pw - w + f);
            th += notch * tw_this_blep(t), next += notch * tw_next_blep(t);
            th -= step * tw_this_iblep(t), next -= step * tw_next_iblep(t);
            o->high = 1;
        } else if (o->phase >= 1.0f) {
            float step, notch, t;
            o->phase -= 1.0f;
            step = (up + down) * f * tri, notch = (VSAW_NOTCH + 1.0f) * notch_a;
            t = o->phase / f;
            th -= notch * tw_this_blep(t), next -= notch * tw_next_blep(t);
            th += step * tw_this_iblep(t), next += step * tw_next_iblep(t);
            o->high = 0;
        }
        ns = o->phase < w ? o->phase : 1.0f + VSAW_NOTCH;
        triangle = o->phase < w ? o->phase * up : 1.0f - (o->phase - w) * down;
        next += ns * notch_a + triangle * tri;
        o->prev_pw = w;
        *out++ = (2.0f * th - 1.0f) / (1.0f + VSAW_NOTCH);
    }
    o->next = next;
    pi_end(&fm), pi_end(&pwm), pi_end(&wsm);
}

/* ---------------------------------------------------------------- sine_oscillator.h */
void tw_sine_render(tw_sine_t *o, float f, float amp, int add, float *out, size_t n)
{
    tw_pi_t fm, am;
    if (f >= 0.5f)
        f = 0.5f;
    pi_init(&fm, &o->freq, f, n);
    pi_init(&am, &o->amp, amp, n);
    while (n--) {
        float s;
        o->phase += pi_next(&fm);
        if (o->phase >= 1.0f)
            o->phase -= 1.0f;
        s = tw_interp(tw_lut_sine, o->phase, 1024.0f);
        if (add)
            *out++ += pi_next(&am) * s;
        else
            *out++ = s;
    }
    pi_end(&fm), pi_end(&am);
}

static float fast2sin(float f)
{
    const float fp = f * TW_PI;
    return fp * (2.0f - (2.0f * 0.96f / 6.0f) * fp * fp);
}

void tw_fsine_render(tw_fsine_t *o, float f, float amp, int add, float *out, size_t n)
{
    tw_pi_t eps, am;
    float x, y, norm;
    if (f >= 0.25f)
        f = 0.25f, amp = 0.0f;
    else
        amp *= 1.0f - f * 4.0f;
    pi_init(&eps, &o->eps, fast2sin(f), n);
    pi_init(&am, &o->amp, amp, n);
    x = o->x, y = o->y;
    norm = x * x + y * y;
    if (norm <= 0.5f || norm >= 2.0f) {
        const float scale = tw_rsqrt_carmack(norm);
        x *= scale, y *= scale;
    }
    while (n--) {
        const float e = pi_next(&eps);
        x += e * y;
        y -= e * x;
        if (add)
            *out++ += pi_next(&am) * x;
        else
            *out++ = x;
    }
    o->x = x, o->y = y;
    pi_end(&eps), pi_end(&am);
}

/* ---------------------------------------------------------------- string_synth_oscillator.h */
void tw_strsyn_init(tw_strsyn_t *o)
{
    o->phase = o->next = 0.0f, o->segment = 0, o->freq = 0.001f, o->g8 = o->g4 = o->g2 = o->g1 = 0.0f;
}

void tw_strsyn_render(tw_strsyn_t *o, float freq, const float *ureg, float gain, float *out, size_t n)
{
    tw_pi_t fm, m8, m4, m2, m1;
    float reg[7], phase, next;
    size_t shift = 0, i;
    int segment;
    freq *= 8.0f;
    while (freq > 0.5f)
        shift += 2, freq *= 0.5f;
    if (shift >= 8)
        return;
    for (i = 0; i < 7; i++)
        reg[i] = i < shift ? 0.0f : ureg[i - shift];
    pi_init(&fm, &o->freq, freq, n);
    pi_init(&m8, &o->g8, (reg[0] + 2.0f * reg[1]) * gain, n);
    pi_init(&m4, &o->g4, (reg[2] - reg[1] + 2.0f * reg[3]) * gain, n);
    pi_init(&m2, &o->g2, (reg[4] - reg[3] + 2.0f * reg[5]) * gain, n);
    pi_init(&m1, &o->g1, (reg[6] - reg[5]) * gain, n);
    phase = o->phase, next = o->next, segment = o->segment;
    while (n--) {
        float th = next, f = pi_next(&fm), g8 = pi_next(&m8), g4 = pi_next(&m4), g2 = pi_next(&m2), g1 = pi_next(&m1);
        int ns;
        next = 0.0f;
        phase += f;
        ns = (int)phase;
        if (ns != segment) {
            float d = 0.0f;
            if (ns == 8)
                phase -= 8.0f, ns -= 8, d -= g8;
            if ((ns & 3) == 0)
                d -= g4;
            if ((ns & 1) == 0)
                d -= g2;
            d -= g1;
            if (d != 0.0f) {
                float t = (phase - (float)ns) / f;
                th += tw_this_blep(t) * d, next += tw_next_blep(t) * d;
            }
        }
        segment = ns;
        next += (phase - 4.0f) * g8 * 0.125f;
        next += (phase - (float)(segment & 4) - 2.0f) * g4 * 0.25f;
        next += (phase - (float)(segment & 6) - 1.0f) * g2 * 0.5f;
        next += (phase - (float)(segment & 7) - 0.5f) * g1;
        *out++ += 2.0f * th;
    }
    o->next = next, o->phase = phase, o->segment = segment;
    pi_end(&fm), pi_end(&m8), pi_end(&m4), pi_end(&m2), pi_end(&m1);
}

/* ---------------------------------------------------------------- formant_oscillator.h */
void tw_formant_init(tw_formant_t *o) { o->cph = o->fph = o->next = o->cf = 0.0f, o->ff = 0.01f, o->ps = 0.0f; }

void tw_formant_render(tw_formant_t *o, float cf, float ff, float ps, float *out, size_t n)
{
    tw_pi_t cfm, ffm, pm;
    float next = o->next;
    if (cf >= TW_MAXF)
        cf = TW_MAXF;
    if (ff >= TW_MAXF)
        ff = TW_MAXF;
    pi_init(&cfm, &o->cf, cf, n);
    pi_init(&ffm, &o->ff, ff, n);
    pi_init(&pm, &o->ps, ps, n);
    while (n--) {
        float th = next, c = pi_next(&cfm), f = pi_next(&ffm);
        next = 0.0f;
        o->cph += c;
        if (o->cph >= 1.0f) {
            float rt, at, before, after, d;
            o->cph -= 1.0f;
            rt = o->cph / c;
            at = o->fph + (1.0f - rt) * f;
            before = tw_sine(at + pi_sub(&pm, 1.0f - rt));
            after = tw_sine(0.0f + pi_sub(&pm, 1.0f));
            d = after - before;
            th += d * tw_this_blep(rt), next += d * tw_next_blep(rt);
            o->fph = rt * f;
        } else {
            o->fph += f;
            if (o->fph >= 1.0f)
                o->fph -= 1.0f;
        }
        next += tw_sine(o->fph + pi_next(&pm));
        *out++ = th;
    }
    o->next = next;
    pi_end(&cfm), pi_end(&ffm), pi_end(&pm);
}

/* ---------------------------------------------------------------- vosim_oscillator.h */
void tw_vosim_init(tw_vosim_t *o) { o->cph = o->f1ph = o->f2ph = o->cf = o->f1 = o->f2 = o->shape = 0.0f; }

void tw_vosim_render(tw_vosim_t *o, float cf, float f1, float f2, float shape, float *out, size_t n)
{
    tw_pi_t m0, m1, m2, ms;
    if (cf >= TW_MAXF)
        cf = TW_MAXF;
    if (f1 >= TW_MAXF)
        f1 = TW_MAXF;
    if (f2 >= TW_MAXF)
        f2 = TW_MAXF;
    pi_init(&m0, &o->cf, cf, n);
    pi_init(&m1, &o->f1, f1, n);
    pi_init(&m2, &o->f2, f2, n);
    pi_init(&ms, &o->shape, shape, n);
    while (n--) {
        const float a = pi_next(&m0), b = pi_next(&m1), c = pi_next(&m2);
        float carrier, rp, ra, x0, x1;
        o->cph += cf;                    /* (Plaits steps by the block's target, not the interpolated value) */
        if (o->cph >= 1.0f) {
            float rt;
            o->cph -= 1.0f;
            rt = o->cph / a;
            o->f1ph = rt * b, o->f2ph = rt * c;
        } else {
            o->f1ph += b;
            if (o->f1ph >= 1.0f)
                o->f1ph -= 1.0f;
            o->f2ph += c;
            if (o->f2ph >= 1.0f)
                o->f2ph -= 1.0f;
        }
        carrier = tw_sine(o->cph * 0.5f + 0.25f) + 1.0f;
        rp = 0.75f - 0.25f * pi_next(&ms);
        ra = tw_sine(rp);
        x0 = tw_sine(o->f1ph + rp) - ra;
        x1 = tw_sine(o->f2ph + rp) - ra;
        *out++ = carrier * (x0 + x1) * 0.25f + ra;
    }
    pi_end(&m0), pi_end(&m1), pi_end(&m2), pi_end(&ms);
}

/* ---------------------------------------------------------------- z_oscillator.h */
void tw_z_init(tw_z_t *o) { o->cph = o->dph = o->fph = o->next = o->cf = o->ff = o->shape = o->mode = 0.0f; }

static float zfn(float c, float d, float f, float shape, float mode)
{
    float ramp = 0.5f * (1.0f + tw_sine(0.5f * d + 0.25f)), offset, ps, disc, contour;
    if (mode < 0.333f)
        offset = 1.0f, ps = 0.25f + mode * 1.50f;
    else if (mode < 0.666f)
        ps = 0.7495f - (mode - 0.33f) * 0.75f, offset = -tw_sine(ps);
    else
        ps = 0.7495f - (mode - 0.33f) * 0.75f, offset = 0.001f;
    disc = tw_sine(f + ps);
    if (shape < 0.5f) {
        shape *= 2.0f;
        if (c >= 0.5f)
            ramp *= shape;
        contour = 1.0f + (tw_sine(c + 0.25f) - 1.0f) * shape;
    } else
        contour = tw_sine(c + shape * 0.5f);
    return (ramp * (offset + disc) - offset) * contour;
}

void tw_z_render(tw_z_t *o, float cf, float ff, float shape, float mode, float *out, size_t n)
{
    tw_pi_t cfm, ffm, sm, mm;
    float next = o->next;
    if (cf >= TW_MAXF * 0.5f)
        cf = TW_MAXF * 0.5f;
    if (ff >= TW_MAXF)
        ff = TW_MAXF;
    pi_init(&cfm, &o->cf, cf, n);
    pi_init(&ffm, &o->ff, ff, n);
    pi_init(&sm, &o->shape, shape, n);
    pi_init(&mm, &o->mode, mode, n);
    while (n--) {
        float th = next, f0 = pi_next(&cfm), f1 = pi_next(&ffm), a, b;
        next = 0.0f;
        o->dph += 2.0f * f0;
        o->cph += f0;
        if (o->dph >= 1.0f) {
            float rt, before, after, d;
            o->dph -= 1.0f;
            rt = o->dph / (2.0f * f0);
            before = zfn(o->cph >= 1.0f ? 1.0f : 0.5f, 1.0f, o->fph + (1.0f - rt) * f1, pi_sub(&sm, 1.0f - rt),
                         pi_sub(&mm, 1.0f - rt));
            after = zfn(o->cph >= 1.0f ? 0.0f : 0.5f, 0.0f, 0.0f, pi_sub(&sm, 1.0f), pi_sub(&mm, 1.0f));
            d = after - before;
            th += d * tw_this_blep(rt), next += d * tw_next_blep(rt);
            o->fph = rt * f1;
            if (o->cph > 1.0f)
                o->cph = o->dph * 0.5f;
        } else {
            o->fph += f1;
            if (o->fph >= 1.0f)
                o->fph -= 1.0f;
        }
        if (o->cph >= 1.0f)
            o->cph -= 1.0f;
        a = pi_next(&sm), b = pi_next(&mm);
        next += zfn(o->cph, o->dph, o->fph, a, b);
        *out++ = th;
    }
    o->next = next;
    pi_end(&cfm), pi_end(&ffm), pi_end(&sm), pi_end(&mm);
}

/* ---------------------------------------------------------------- grainlet_oscillator.h */
void tw_grainlet_init(tw_grainlet_t *o) { o->cph = o->fph = o->next = o->cf = o->ff = o->shape = o->bleed = 0.0f; }

static float gl_carrier(float phase, float shape)
{
    int32_t si;
    float sf, t;
    shape *= 3.0f;
    si = (int32_t)shape, sf = shape - (float)si;
    t = 1.0f - sf;
    if (si == 0) {
        phase = phase * (1.0f + t * t * t * 15.0f);
        if (phase >= 1.0f)
            phase = 1.0f;
        phase += 0.75f;
    } else if (si == 1) {
        float bp = 0.001f + 0.499f * t * t * t;
        if (phase < bp)
            phase *= (0.5f / bp);
        else
            phase = 0.5f + (phase - bp) * 0.5f / (1.0f - bp);
        phase += 0.75f;
    } else {
        t = 1.0f - t;
        phase = 0.25f + phase * (0.5f + t * t * t * 14.5f);
        if (phase >= 0.75f)
            phase = 0.75f;
    }
    return (tw_sine(phase) + 1.0f) * 0.25f;
}

static float grainlet(float cp, float fp, float shape, float bleed)
{
    return gl_carrier(cp, shape) * (tw_sine(fp) + bleed) / (1.0f + bleed);
}

void tw_grainlet_render(tw_grainlet_t *o, float cf, float ff, float shape, float bleed, float *out, size_t n)
{
    tw_pi_t cfm, ffm, sm, bm;
    float next = o->next;
    if (cf >= TW_MAXF * 0.5f)
        cf = TW_MAXF * 0.5f;
    if (ff >= TW_MAXF)
        ff = TW_MAXF;
    pi_init(&cfm, &o->cf, cf, n);
    pi_init(&ffm, &o->ff, ff, n);
    pi_init(&sm, &o->shape, shape, n);
    pi_init(&bm, &o->bleed, bleed, n);
    while (n--) {
        float th = next, f0 = pi_next(&cfm), f1 = pi_next(&ffm), a, b;
        next = 0.0f;
        o->cph += f0;
        if (o->cph >= 1.0f) {
            float rt, before, after, d;
            o->cph -= 1.0f;
            rt = o->cph / f0;
            before = grainlet(1.0f, o->fph + (1.0f - rt) * f1, pi_sub(&sm, 1.0f - rt), pi_sub(&bm, 1.0f - rt));
            after = grainlet(0.0f, 0.0f, pi_sub(&sm, 1.0f), pi_sub(&bm, 1.0f));
            d = after - before;
            th += d * tw_this_blep(rt), next += d * tw_next_blep(rt);
            o->fph = rt * f1;
        } else {
            o->fph += f1;
            if (o->fph >= 1.0f)
                o->fph -= 1.0f;
        }
        a = pi_next(&sm), b = pi_next(&bm);
        next += grainlet(o->cph, o->fph, a, b);
        *out++ = th;
    }
    o->next = next;
    pi_end(&cfm), pi_end(&ffm), pi_end(&sm), pi_end(&bm);
}

/* ---------------------------------------------------------------- harmonic_oscillator.h (12 harmonics from first) */
void tw_harm_init(tw_harm_t *o)
{
    int i;
    o->phase = o->freq = 0.0f;
    for (i = 0; i < TW_HARM_N; i++)
        o->amp[i] = 0.0f;
}

void tw_harm_render(tw_harm_t *o, int first, float frequency, const float *amps, float *out, size_t n)
{
    tw_pi_t am[TW_HARM_N], fm;
    int i;
    if (frequency >= 0.5f)
        frequency = 0.5f;
    pi_init(&fm, &o->freq, frequency, n);
    for (i = 0; i < TW_HARM_N; i++) {
        float f = frequency * (float)(first + i);
        if (f >= 0.5f)
            f = 0.5f;
        pi_init(&am[i], &o->amp[i], amps[i] * (1.0f - f * 2.0f), n);
    }
    while (n--) {
        float two_x, prev, cur, sum = 0.0f;
        o->phase += pi_next(&fm);
        if (o->phase >= 1.0f)
            o->phase -= 1.0f;
        two_x = 2.0f * tw_interp(tw_lut_sine, o->phase, 1024.0f);
        if (first == 1)
            prev = 1.0f, cur = two_x * 0.5f;
        else {
            const float k = (float)first;
            prev = tw_interp_wrap(tw_lut_sine, o->phase * (k - 1.0f) + 0.25f, 1024.0f);
            cur = tw_interp_wrap(tw_lut_sine, o->phase * k, 1024.0f);
        }
        for (i = 0; i < TW_HARM_N; i++) {
            float t;
            sum += pi_next(&am[i]) * cur;
            t = cur, cur = two_x * cur - prev, prev = t;
        }
        if (first == 1)
            *out++ = sum;
        else
            *out++ += sum;
    }
    pi_end(&fm);
    for (i = 0; i < TW_HARM_N; i++)
        pi_end(&am[i]);
}

/* ---------------------------------------------------------------- wavetable_oscillator.h (256 samples, approximate scale) */
void tw_wto_init(tw_wto_t *o) { o->phase = o->freq = o->amp = o->wave = o->lp = o->dlp = o->dprev = 0.0f; }

void tw_wto_render(tw_wto_t *o, int nwaves, float frequency, float amplitude, float waveform, const int16_t *const *table,
                   float *out, size_t n)
{
    tw_pi_t fm, am, wm;
    float lp, phase;
    if (frequency >= TW_MAXF)
        frequency = TW_MAXF;
    amplitude *= 1.0f - 2.0f * frequency;
    amplitude *= 1.0f / (frequency * 131072.0f) * (0.95f - frequency);
    pi_init(&fm, &o->freq, frequency, n);
    pi_init(&am, &o->amp, amplitude, n);
    pi_init(&wm, &o->wave, waveform * ((float)nwaves - 1.0001f), n);
    lp = o->lp, phase = o->phase;
    while (n--) {
        const float f0 = pi_next(&fm), cutoff = f_min(256.0f * f0, 1.0f);
        float w, wf, p, pf, x0, x1, s;
        int32_t wi, pn;
        phase += f0;
        if (phase >= 1.0f)
            phase -= 1.0f;
        w = pi_next(&wm);
        wi = (int32_t)w, wf = w - (float)wi;
        p = phase * 256.0f;
        pn = (int32_t)p, pf = p - (float)pn;
        x0 = (float)table[wi][pn] + ((float)table[wi][pn + 1] - (float)table[wi][pn]) * pf;
        x1 = (float)table[wi + 1][pn] + ((float)table[wi + 1][pn + 1] - (float)table[wi + 1][pn]) * pf;
        s = x0 + (x1 - x0) * wf;
        o->dlp += cutoff * ((s - o->dprev) - o->dlp);   /* the Differentiator */
        o->dprev = s;
        lp += (cutoff * 0.5f) * (o->dlp - lp);
        *out++ += pi_next(&am) * lp;
    }
    o->lp = lp, o->phase = phase;
    pi_end(&fm), pi_end(&am), pi_end(&wm);
}
