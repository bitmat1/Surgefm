/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Plaits' engines (plaits/dsp/engine/), in C for SurgeFM's Twist oscillator. Plaits: Copyright 2016-2021 Emilie
 * Gillet, MIT licence (its notice: sfm_tw_osc.c). */
#include "sfm_twist.h"

/* ---------------------------------------------------------------- 0: virtual_analog_engine.cc (VA_VARIANT 2) */
static const float va_intervals[5] = {0.f, 7.f, 12.f, 19.f, 24.f};

static float va_detune(float d)
{
    float sign, f;
    int32_t n;
    d = 2.f * d - 1.f;
    TW_CLAMP(d, -1.f, 1.f);
    sign = d < 0.f ? -1.f : 1.f;
    d = d * sign * 4.f;
    n = (int32_t)d, f = d - (float)n;
    return (va_intervals[n] + (va_intervals[n + 1] - va_intervals[n]) * f) * sign;
}

void tw_va_init(tw_va_t *e)
{
    tw_vshape_init(&e->primary), tw_vshape_init(&e->auxiliary), tw_vshape_init(&e->sync), tw_vsaw_init(&e->saw);
    e->aux_amount = e->xmod_amount = 0.0f;
}

void tw_va_render(tw_va_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float sync_amount = p->timbre * p->timbre, det = va_detune(p->harmonics);
    const float pf = tw_note_freq(p->note), af = tw_note_freq(p->note + det);
    const float psf = tw_note_freq(p->note + sync_amount * 48.0f), asf = tw_note_freq(p->note + det + sync_amount * 48.0f);
    float shape = p->morph * 1.5f, pw = 0.5f + (p->morph - 0.66f) * 1.46f, sq_pw, sq_ratio, sq_gain, saw_pw, saw_shape,
          saw_gain, norm;
    tw_pi_t sqm, swm;
    size_t i;
    TW_CLAMP(shape, 0.0f, 1.0f);
    TW_CLAMP(pw, 0.5f, 0.995f);
    tw_vshape_render(&e->primary, 1, pf, psf, pw, shape, out, n);
    tw_vshape_render(&e->auxiliary, 1, af, asf, pw, shape, aux, n);
    for (i = 0; i < n; i++)
        aux[i] = (aux[i] - out[i]) * 0.5f;
    sq_pw = 1.3f * p->timbre - 0.15f;
    TW_CLAMP(sq_pw, 0.005f, 0.5f);
    sq_ratio = p->timbre < 0.5f ? 0.0f : (p->timbre - 0.5f) * (p->timbre - 0.5f) * 4.0f * 48.0f;
    sq_gain = f_min(p->timbre * 8.0f, 1.0f);
    saw_pw = p->morph < 0.5f ? p->morph + 0.5f : 1.0f - (p->morph - 0.5f) * 2.0f;
    saw_pw *= 1.1f;
    TW_CLAMP(saw_pw, 0.005f, 1.0f);
    saw_shape = 10.0f - 21.0f * p->morph;
    TW_CLAMP(saw_shape, 0.0f, 1.0f);
    saw_gain = 8.0f * (1.0f - p->morph);
    TW_CLAMP(saw_gain, 0.02f, 1.0f);
    tw_vshape_render(&e->sync, 1, pf, tw_note_freq(p->note + sq_ratio), sq_pw, 1.0f, e->temp, n);
    tw_vsaw_render(&e->saw, af, saw_pw, saw_shape, out, n);
    norm = 1.0f / f_max(sq_gain, saw_gain);
    pi_init(&sqm, &e->aux_amount, sq_gain * 0.3f * norm, n);
    pi_init(&swm, &e->xmod_amount, saw_gain * 0.5f * norm, n);
    for (i = 0; i < n; i++) {
        float a = pi_next(&swm);
        out[i] = out[i] * a + pi_next(&sqm) * e->temp[i];
    }
    pi_end(&sqm), pi_end(&swm);
}

/* ---------------------------------------------------------------- 1: waveshaping_engine.cc */
void tw_ws_init(tw_ws_t *e)
{
    tw_osc_init(&e->slope), tw_osc_init(&e->triangle);
    e->prev_shape = e->prev_wf_gain = e->prev_ot_gain = 0.0f;
}

static float ws_tame(float f0, float harmonics, float order)
{
    float max_f = 0.5f / order, a;
    f0 *= harmonics;
    a = 1.0f - (f0 - max_f) / (0.5f - max_f);
    TW_CLAMP(a, 0.0f, 1.0f);
    return a * a * a;
}

static const int16_t *const ws_tables[6] = {tw_lut_ws_inverse_tan, tw_lut_ws_inverse_sin, tw_lut_ws_linear,
                                            tw_lut_ws_bump, tw_lut_ws_double_bump, tw_lut_ws_double_bump};

void tw_ws_render(tw_ws_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note), pw = p->morph * 0.45f + 0.5f;
    float slope, shape_amount, sa_att, wf_att, ot;
    tw_pi_t sm, wm, om;
    size_t i;
    tw_osc_render(&e->slope, OSH_SLOPE, f0, pw, 0, out, n);
    tw_osc_render(&e->triangle, OSH_SLOPE, f0, 0.5f, 0, aux, n);
    slope = 3.0f + f_abs(p->morph - 0.5f) * 5.0f;
    shape_amount = f_abs(p->harmonics - 0.5f) * 2.0f;
    sa_att = ws_tame(f0, slope, 16.0f);
    wf_att = ws_tame(f0, slope * (3.0f + shape_amount * sa_att * 5.0f), 12.0f);
    pi_init(&sm, &e->prev_shape, 0.5f + (p->harmonics - 0.5f) * sa_att, n);
    pi_init(&wm, &e->prev_wf_gain, 0.03f + 0.46f * p->timbre * wf_att, n);
    ot = p->timbre * (2.0f - p->timbre);
    pi_init(&om, &e->prev_ot_gain, ot * (2.0f - ot), n);
    for (i = 0; i < n; i++) {
        float shape = pi_next(&sm) * 3.9999f, sf, wi, wf, x0, x1, x, y0, y1, y, mix, index, fold, fold2, sine;
        int32_t si = (int32_t)shape, wn;
        const int16_t *s1, *s2;
        sf = shape - (float)si;
        s1 = ws_tables[si], s2 = ws_tables[si + 1];
        wi = 127.0f * out[i] + 128.0f;
        wn = (int32_t)wi, wf = wi - (float)wn;
        wn &= 255;
        x0 = (float)s1[wn] / 32768.0f, x1 = (float)s1[wn + 1] / 32768.0f;
        x = x0 + (x1 - x0) * wf;
        y0 = (float)s2[wn] / 32768.0f, y1 = (float)s2[wn + 1] / 32768.0f;
        y = y0 + (y1 - y0) * wf;
        mix = x + (y - x) * sf;
        index = mix * pi_next(&wm) + 0.5f;
        fold = tw_interp_hermite(tw_lut_fold + 1, index, 512.0f);
        fold2 = -tw_interp_hermite(tw_lut_fold_2 + 1, index, 512.0f);
        sine = tw_interp_wrap(tw_lut_sine, aux[i] * 0.25f + 0.5f, 1024.0f);
        out[i] = fold;
        aux[i] = sine + (fold2 - sine) * pi_next(&om);
    }
    pi_end(&sm), pi_end(&wm), pi_end(&om);
}

/* ---------------------------------------------------------------- 2: fm_engine.cc */
void tw_fm_init(tw_fm_t *e)
{
    e->cph = e->mph = e->sph = 0;
    e->prev_cf = e->prev_mf = TW_A0;
    e->prev_amount = e->prev_fb = e->prev_sample = e->sub_fir = e->car_fir = 0.0f;
}

static float fm_sine_pm(uint32_t phase, float fm)
{
    uint32_t i;
    float f;
    phase += ((uint32_t)((fm + 4.0f) * 536870912.0f)) << 3;
    i = phase >> 22;
    f = (float)(phase << 10) / 4294967296.0f;
    return tw_lut_sine[i] + (tw_lut_sine[i + 1] - tw_lut_sine[i]) * f;
}

static const float fm_fir[4] = {0.02442415f, 0.09297315f, 0.16712938f, 0.21547332f};

void tw_fm_render(tw_fm_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float note = p->note - 24.0f, ratio = tw_interp(tw_lut_fm_frequency_quantizer, p->harmonics, 128.0f);
    float mnote = note + ratio, tmf = tw_note_freq(mnote), hf = 1.0f - (mnote - 72.0f) * 0.025f;
    float ch = e->car_fir, ct = 0.0f, sh = e->sub_fir, st = 0.0f;
    tw_pi_t cf, mf, am, fb;
    TW_CLAMP(tmf, 0.0f, 0.5f);
    TW_CLAMP(hf, 0.0f, 1.0f);
    hf *= hf;
    pi_init(&cf, &e->prev_cf, tw_note_freq(note), n);
    pi_init(&mf, &e->prev_mf, tmf, n);
    pi_init(&am, &e->prev_amount, 2.0f * p->timbre * p->timbre * hf, n);
    pi_init(&fb, &e->prev_fb, 2.0f * p->morph - 1.0f, n);
    while (n--) {
        const float amount = pi_next(&am), feedback = pi_next(&fb);
        float pfb = feedback < 0.0f ? 0.5f * feedback * feedback : 0.0f, m_f;
        const uint32_t ci = (uint32_t)(4294967296.0f * pi_next(&cf));
        size_t j;
        m_f = pi_next(&mf);
        for (j = 0; j < 4; j++) {
            float mfb, mod, car, sub;
            e->mph += (uint32_t)(4294967296.0f * m_f * (1.0f + e->prev_sample * pfb));
            e->cph += ci;
            e->sph += ci >> 1;
            mfb = feedback > 0.0f ? 0.25f * feedback * feedback : 0.0f;
            mod = fm_sine_pm(e->mph, mfb * e->prev_sample);
            car = fm_sine_pm(e->cph, amount * mod);
            sub = fm_sine_pm(e->sph, amount * car * 0.25f);
            e->prev_sample += 0.05f * (car - e->prev_sample);
            ch += car * fm_fir[3 - (j & 3)], ct += car * fm_fir[j & 3];
            sh += sub * fm_fir[3 - (j & 3)], st += sub * fm_fir[j & 3];
        }
        *out++ = ch, ch = ct, ct = 0.0f;
        *aux++ = sh, sh = st, st = 0.0f;
    }
    e->car_fir = ch, e->sub_fir = sh;
    pi_end(&cf), pi_end(&mf), pi_end(&am), pi_end(&fb);
}

/* ---------------------------------------------------------------- 3: grain_engine.cc */
void tw_grain_init(tw_grain_t *e)
{
    tw_grainlet_init(&e->g[0]), tw_grainlet_init(&e->g[1]), tw_z_init(&e->z);
    op_init(&e->dc[0]), op_init(&e->dc[1]);
}

void tw_grain_render(tw_grain_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note), f1 = tw_note_freq(24.0f + 84.0f * p->timbre);
    const float ratio = tw_semi(-24.0f + 48.0f * p->harmonics);
    const float bleed = p->harmonics < 0.5f ? 1.0f - 2.0f * p->harmonics : 0.0f, bleed_f = bleed * (2.0f - bleed);
    const float shape = 0.33f + (p->morph - 0.33f) * f_max(1.0f - f0 * 24.0f, 0.0f);
    size_t i;
    tw_grainlet_render(&e->g[0], f0, f1, shape, bleed_f, out, n);
    tw_grainlet_render(&e->g[1], f0, f1 * ratio, shape, bleed_f, aux, n);
    op_set_g(&e->dc[0], tw_tan_dirty(0.3f * f0));
    for (i = 0; i < n; i++)
        out[i] = op_hp(&e->dc[0], out[i] + aux[i]);
    tw_z_render(&e->z, f0, tw_note_freq(p->note + 96.0f * p->timbre), p->morph, p->harmonics, aux, n);
    op_set_g(&e->dc[1], tw_tan_dirty(0.3f * f0));
    for (i = 0; i < n; i++)
        aux[i] = op_hp(&e->dc[1], aux[i]);
}

/* ---------------------------------------------------------------- 4: additive_engine.cc */
void tw_add_init(tw_add_t *e)
{
    int i;
    for (i = 0; i < 36; i++)
        e->amps[i] = 0.0f;
    for (i = 0; i < 3; i++)
        tw_harm_init(&e->h[i]);
}

static void add_amps(float centroid, float slope, float bumps, float *amps, const uint8_t *idx, size_t nh)
{
    const float n = (float)nh - 1.0f, margin = (1.0f / slope - 1.0f) / (1.0f + bumps);
    const float center = centroid * (n + margin) - 0.5f * margin;
    float sum = 0.001f;
    size_t i;
    for (i = 0; i < nh; i++) {
        float order = f_abs((float)i - center) * slope, gain = 1.0f - order;
        int j = idx[i];
        gain += f_abs(gain);
        gain *= gain;
        gain *= 1.0f + tw_interp_wrap(tw_lut_sine, 0.25f + order * bumps, 1024.0f);
        gain *= gain;
        gain *= gain;
        amps[j] += 0.001f * (gain - amps[j]);
        sum += amps[j];
    }
    sum = 1.0f / sum;
    for (i = 0; i < nh; i++)
        amps[idx[i]] *= sum;
}

static const uint8_t add_integer[24] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23};
static const uint8_t add_organ[8] = {0, 1, 2, 3, 5, 7, 9, 11};

void tw_add_render(tw_add_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note), raw_slope = (1.0f - 0.6f * p->harmonics) * p->morph;
    const float slope = 0.01f + 1.99f * raw_slope * raw_slope * raw_slope, bumps = 16.0f * p->harmonics * p->harmonics;
    add_amps(p->timbre, slope, bumps, &e->amps[0], add_integer, 24);
    tw_harm_render(&e->h[0], 1, f0, &e->amps[0], out, n);
    tw_harm_render(&e->h[1], 13, f0, &e->amps[12], out, n);
    add_amps(p->timbre, slope, bumps, &e->amps[24], add_organ, 8);
    tw_harm_render(&e->h[2], 1, f0, &e->amps[24], aux, n);
}

/* ---------------------------------------------------------------- 5: wavetable_engine.cc (all 192 waves: TW_WAVES) */
void tw_wt_init(tw_wt_t *e)
{
    e->phase = e->xl = e->yl = e->zl = e->xp = e->yp = e->zp = e->px = e->py = e->pz = 0.0f;
    e->pf0 = TW_A0, e->dlp = e->dprev = 0.0f;
}

#ifdef TW_WAVES
static float wt_clamp(float x, float amount)
{
    x = (x - 0.5f) * amount;
    TW_CLAMP(x, -0.5f, 0.5f);
    return x + 0.5f;
}

static float wt_read(int x, int y, int z, int r, int32_t pi, float pf)
{
    const int16_t *t = tw_waves + ((x + y * 8 + z * 64) * r) % 192 * 260 + pi;
    const float xm1 = t[0], x0 = t[1], x1 = t[2], x2 = t[3], c = (x1 - xm1) * 0.5f, v = x0 - x1, w = c + v;
    const float a = w + v + (x2 - x0) * 0.5f, b = w + a;
    return (((a * pf) - b) * pf + c) * pf + x0;
}

void tw_wt_render(tw_wt_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note);
    float x, y, z, q, lpc, xf, yf, zf;
    int32_t xi, yi, zi;
    tw_pi_t xm, ym, zm, fm;
    e->xp += 0.2f * (p->timbre * 6.9999f - e->xp);
    e->yp += 0.2f * (p->morph * 6.9999f - e->yp);
    e->zp += 0.05f * (p->harmonics * 6.9999f - e->zp);
    x = e->xp, y = e->yp, z = e->zp;
    q = f_min(f_max(z - 3.0f, 0.0f), 1.0f);
    lpc = f_min(f_max(2.0f * f0 * (4.0f - 3.0f * q), 0.01f), 0.1f);
    xi = (int32_t)x, xf = x - (float)xi;
    yi = (int32_t)y, yf = y - (float)yi;
    zi = (int32_t)z, zf = z - (float)zi;
    xf += q * (wt_clamp(xf, 16.0f) - xf);
    yf += q * (wt_clamp(yf, 16.0f) - yf);
    zf += q * (wt_clamp(zf, 16.0f) - zf);
    pi_init(&xm, &e->px, (float)xi + xf, n);
    pi_init(&ym, &e->py, (float)yi + yf, n);
    pi_init(&zm, &e->pz, (float)zi + zf, n);
    pi_init(&fm, &e->pf0, f0, n);
    while (n--) {
        const float f = pi_next(&fm), gain = (1.0f / (f * 131072.0f)) * (0.95f - f), cutoff = f_min(256.0f * f, 1.0f);
        float ph, pf, a, b, c, d, e0, e1, mix;
        int32_t pn, x0, x1, y0, y1, z0, z1, r0, r1;
        e->xl += lpc * (pi_next(&xm) - e->xl);
        e->yl += lpc * (pi_next(&ym) - e->yl);
        e->zl += lpc * (pi_next(&zm) - e->zl);
        x = e->xl, y = e->yl, z = e->zl;
        xi = (int32_t)x, xf = x - (float)xi;
        yi = (int32_t)y, yf = y - (float)yi;
        zi = (int32_t)z, zf = z - (float)zi;
        e->phase += f;
        if (e->phase >= 1.0f)
            e->phase -= 1.0f;
        ph = e->phase * 256.0f;
        pn = (int32_t)ph, pf = ph - (float)pn;
        x0 = xi, x1 = xi + 1, y0 = yi, y1 = yi + 1, z0 = zi, z1 = zi + 1;
        if (z0 >= 4)
            z0 = 7 - z0;
        if (z1 >= 4)
            z1 = 7 - z1;
        r0 = z0 == 3 ? 101 : 1, r1 = z1 == 3 ? 101 : 1;
        a = wt_read(x0, y0, z0, r0, pn, pf), b = wt_read(x1, y0, z0, r0, pn, pf);
        c = wt_read(x0, y1, z0, r0, pn, pf), d = wt_read(x1, y1, z0, r0, pn, pf);
        a = a + (b - a) * xf, c = c + (d - c) * xf;
        e0 = a + (c - a) * yf;
        a = wt_read(x0, y0, z1, r1, pn, pf), b = wt_read(x1, y0, z1, r1, pn, pf);
        c = wt_read(x0, y1, z1, r1, pn, pf), d = wt_read(x1, y1, z1, r1, pn, pf);
        a = a + (b - a) * xf, c = c + (d - c) * xf;
        e1 = a + (c - a) * yf;
        mix = e0 + (e1 - e0) * zf;
        e->dlp += cutoff * ((mix - e->dprev) - e->dlp);
        e->dprev = mix;
        mix = e->dlp * gain;
        *out++ = mix;
        *aux++ = (float)(int)(mix * 32.0f) / 32.0f;
    }
    pi_end(&xm), pi_end(&ym), pi_end(&zm), pi_end(&fm);
}
#endif

/* ---------------------------------------------------------------- 6: chord_engine.cc (Surge's: the chord straight from
 * harmonics, no hysteresis) */
static const float ch_chords[11][4] = {
    {0.00f, 0.01f, 11.99f, 12.00f}, {0.00f, 7.01f, 7.00f, 12.00f}, {0.00f, 5.00f, 7.00f, 12.00f},
    {0.00f, 3.00f, 7.00f, 12.00f},  {0.00f, 3.00f, 7.00f, 10.00f}, {0.00f, 3.00f, 10.00f, 14.00f},
    {0.00f, 3.00f, 10.00f, 17.00f}, {0.00f, 2.00f, 9.00f, 16.00f}, {0.00f, 4.00f, 11.00f, 14.00f},
    {0.00f, 4.00f, 7.00f, 11.00f},  {0.00f, 4.00f, 7.00f, 12.00f}};
static const float ch_fade[5] = {0.55f, 0.47f, 0.49f, 0.51f, 0.53f};
static const float ch_reg[8][6] = {
    {0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f},     {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {0.5f, 0.0f, 0.5f, 0.0f, 0.0f, 0.0f},     {0.33f, 0.0f, 0.33f, 0.0f, 0.33f, 0.0f},
    {0.33f, 0.0f, 0.0f, 0.33f, 0.0f, 0.33f},  {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f},
    {0.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.5f},     {0.0f, 0.1f, 0.1f, 0.0f, 0.2f, 0.6f}};

void tw_chord_init(tw_chord_t *e)
{
    int i;
    for (i = 0; i < 5; i++)
        tw_strsyn_init(&e->dd[i]), tw_wto_init(&e->wt[i]);
    e->morph_lp = e->timbre_lp = 0.0f;
}

void tw_chord_reset(tw_chord_t *e)
{
    int i, j;
    for (i = 0; i < 11; i++)
        for (j = 0; j < 4; j++)
            e->ratios[i * 4 + j] = tw_semi(ch_chords[i][j]);
}

static int ch_inversion(const tw_chord_t *e, int chord, float inversion, float *ratios, float *amps)
{
    const float *base = &e->ratios[chord * 4];
    int32_t ii;
    float f;
    int rot, rn, mask = 0, i;
    inversion = inversion * (float)(4 * 5);
    ii = (int32_t)inversion, f = inversion - (float)ii;
    rot = ii / 4, rn = ii % 4;
    for (i = 0; i < 4; i++) {
        float tr = 0.25f * (float)(1 << ((4 - 1 + ii - i) / 4));
        int tv = (i - rot + 5) % 5, pv = (tv - 1 + 5) % 5;
        if (i == rn) {
            ratios[tv] = base[i] * tr;
            ratios[pv] = ratios[tv] * 2.0f;
            amps[pv] = 0.25f * f;
            amps[tv] = 0.25f * (1.0f - f);
        } else if (i < rn)
            ratios[pv] = base[i] * tr, amps[pv] = 0.25f;
        else
            ratios[tv] = base[i] * tr, amps[tv] = 0.25f;
        if (i == 0) {
            if (i >= rn)
                mask |= 1 << tv;
            if (i <= rn)
                mask |= 1 << pv;
        }
    }
    return mask;
}

void tw_chord_render(tw_chord_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    static const int16_t *const waves[15] = {
        tw_chord_waves + 0 * 260,  tw_chord_waves + 1 * 260,  tw_chord_waves + 2 * 260,  tw_chord_waves + 3 * 260,
        tw_chord_waves + 4 * 260,  tw_chord_waves + 5 * 260,  tw_chord_waves + 6 * 260,  tw_chord_waves + 7 * 260,
        tw_chord_waves + 8 * 260,  tw_chord_waves + 9 * 260,  tw_chord_waves + 10 * 260, tw_chord_waves + 11 * 260,
        tw_chord_waves + 12 * 260, tw_chord_waves + 13 * 260, tw_chord_waves + 14 * 260};
    float harm[8], amps[5], ratios[5], reg, rf, f0, waveform;
    int chord, mask, i, note;
    int32_t ri;
    size_t k;
    e->morph_lp += 0.1f * (p->morph - e->morph_lp);
    e->timbre_lp += 0.1f * (p->timbre - e->timbre_lp);
    chord = (int)f_floor(f_min(10.0f, f_max(0.f, p->harmonics * 11.0f)));
    reg = f_max(1.0f - e->morph_lp * 2.15f, 0.0f) * (8.0f - 1.001f);
    ri = (int32_t)reg, rf = reg - (float)ri;
    for (i = 0; i < 6; i++)
        harm[i] = ch_reg[ri][i] + (ch_reg[ri + 1][i] - ch_reg[ri][i]) * rf;
    harm[6] = 0.0f;
    mask = ch_inversion(e, chord, e->timbre_lp, ratios, amps);
    for (k = 0; k < n; k++)
        out[k] = aux[k] = 0.0f;
    f0 = tw_note_freq(p->note) * 0.998f;
    waveform = f_max((e->morph_lp - 0.535f) * 2.15f, 0.0f);
    for (note = 0; note < 5; note++) {
        float wa = 50.0f * (e->morph_lp - ch_fade[note]), da, nf, dg;
        float *dst = (1 << note) & mask ? aux : out;
        TW_CLAMP(wa, 0.0f, 1.0f);
        da = 1.0f - wa;
        nf = f0 * ratios[note];
        dg = 4.0f - nf * 32.0f;
        TW_CLAMP(dg, 0.0f, 1.0f);
        da *= dg;
        if (wa != 0.0f)
            tw_wto_render(&e->wt[note], 15, nf * 1.004f, amps[note] * wa, waveform, waves, dst, n);
        if (da != 0.0f)
            tw_strsyn_render(&e->dd[note], nf, harm, amps[note] * da, dst, n);
    }
    for (k = 0; k < n; k++)
        out[k] += aux[k], aux[k] *= 3.0f;
}

/* ---------------------------------------------------------------- 8: swarm_engine.cc */
void tw_swarm_init(tw_swarm_t *e)
{
    int i;
    for (i = 0; i < 8; i++) {
        tw_swarm_voice_t *v = &e->v[i];
        v->rank = ((float)i - 3.0f) / 3.0f;
        v->from = 0.0f, v->interval = 1.0f, v->phase = 1.0f, v->fm = 0.0f, v->amp = 0.5f, v->prev_ratio = 0.0f;
        v->coef = 0.0f;
        v->sphase = v->snext = 0.0f, v->sfreq = 0.01f, v->sgain = 0.0f;
        tw_fsine_init(&v->sine);
    }
}

static void swarm_voice(tw_swarm_voice_t *v, float f0, float density, int burst, int start, float spread, float ratio,
                        float *saw, float *sine, size_t n)
{
    int randomize = 0;
    float target = 1.0f, amp, expo, lin, next, phase;
    tw_pi_t fm, gm;
    if (start)                                            /* GrainEnvelope::Step */
        v->phase = 0.5f, v->fm = 16.0f, randomize = 1;
    else {
        v->phase += density * v->fm;
        if (v->phase >= 1.0f)
            v->phase -= (float)(int)v->phase, randomize = 1;
    }
    if (randomize) {
        v->from += v->interval;
        v->interval = tw_rand() - v->from;
        if (burst)
            v->fm *= 0.8f + 0.2f * tw_rand();
        else
            v->fm = 0.5f + 1.5f * tw_rand();
    }
    if (ratio >= 1.0f) {                                  /* amplitude */
        float ph = (v->phase - 0.5f) * ratio;
        TW_CLAMP(ph, -1.0f, 1.0f);
        target = 0.5f * (tw_interp_wrap(tw_lut_sine, 0.5f * ph + 1.25f, 1024.0f) + 1.0f);
    }
    if ((ratio >= 1.0f) ^ (v->prev_ratio >= 1.0f))
        v->coef = 0.5f;
    v->coef *= 0.95f;
    v->prev_ratio = ratio;
    v->amp += (0.5f - v->coef) * (target - v->amp);
    amp = v->amp * (1.0f / 8.0f);
    expo = ratio < 1.0f ? 2.0f * (v->from + v->interval * v->phase) - 1.0f : v->from;
    f0 *= tw_semi(48.0f * expo * spread * v->rank);
    lin = v->rank * (v->rank + 0.01f) * spread * 0.25f;
    f0 *= 1.0f + lin;
    {                                                     /* AdditiveSawOscillator */
        float f = f0 >= TW_MAXF ? TW_MAXF : f0;
        size_t k = n;
        float *o = saw;
        pi_init(&fm, &v->sfreq, f, n);
        pi_init(&gm, &v->sgain, amp, n);
        next = v->snext, phase = v->sphase;
        while (k--) {
            float th = next, fr = pi_next(&fm);
            next = 0.0f;
            phase += fr;
            if (phase >= 1.0f) {
                float t;
                phase -= 1.0f;
                t = phase / fr;
                th -= tw_this_blep(t), next -= tw_next_blep(t);
            }
            next += phase;
            *o++ += (2.0f * th - 1.0f) * pi_next(&gm);
        }
        v->sphase = phase, v->snext = next;
        pi_end(&fm), pi_end(&gm);
    }
    tw_fsine_render(&v->sine, f0, amp, 1, sine, n);
}

void tw_swarm_render(tw_swarm_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note), density = tw_note_freq(p->timbre * 120.0f) * 0.025f * (float)n;
    const float spread = p->harmonics * p->harmonics * p->harmonics;
    float ratio = 0.25f * tw_semi((1.0f - p->morph) * 84.0f);
    const int burst = !(p->trigger & TW_TRIG_UNPATCHED), start = (p->trigger & TW_TRIG_RISING) != 0;
    size_t k;
    int i;
    for (k = 0; k < n; k++)
        out[k] = aux[k] = 0.0f;
    for (i = 0; i < 8; i++) {
        swarm_voice(&e->v[i], f0, density, burst, start, spread, ratio, out, aux, n);
        ratio *= 0.97f;
    }
}

/* ---------------------------------------------------------------- 9: noise_engine.cc */
static void cn_init(tw_cnoise_t *c) { c->phase = c->sample = c->next = 0.0f, c->freq = 0.001f; }

static void cn_render(tw_cnoise_t *c, int sync, float frequency, float *out, size_t n)
{
    float next = c->next, sample = c->sample;
    tw_pi_t fm;
    TW_CLAMP(frequency, 0.0f, 1.0f);
    pi_init(&fm, &c->freq, frequency, n);
    if (sync)
        c->phase = 1.0f;
    while (n--) {
        float th = next, f = pi_next(&fm), raw = tw_rand() * 2.0f - 1.0f, ra = 4.0f * (f - 0.25f);
        next = 0.0f;
        TW_CLAMP(ra, 0.0f, 1.0f);
        c->phase += f;
        if (c->phase >= 1.0f) {
            float t, d;
            c->phase -= 1.0f;
            t = c->phase / f;
            d = raw - sample;
            th += d * tw_this_blep(t), next += d * tw_next_blep(t);
            sample = raw;
        }
        next += sample;
        *out++ = th + ra * (raw - th);
    }
    c->next = next, c->sample = sample;
    pi_end(&fm);
}

void tw_noise_init(tw_noise_t *e)
{
    cn_init(&e->cn[0]), cn_init(&e->cn[1]);
    svf_init(&e->lphp), svf_init(&e->bp[0]), svf_init(&e->bp[1]);
    e->pf0 = e->pf1 = e->pq = e->pmode = 0.0f;
}

void tw_noise_render(tw_noise_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note), f1 = tw_note_freq(p->note + p->harmonics * 48.0f - 24.0f);
    const float lowest = p->trigger & TW_TRIG_UNPATCHED ? 0.0f : -24.0f;
    const float clock_f = tw_note_freq(p->timbre * (128.0f - lowest) + lowest);
    const float q = 0.5f * tw_semi(p->morph * 120.0f);
    const int sync = (p->trigger & TW_TRIG_RISING) != 0;
    const float *in2 = e->temp;
    float *in1 = aux;
    tw_pi_t m0, m1, mq, mm;
    cn_render(&e->cn[0], sync, clock_f, aux, n);
    cn_render(&e->cn[1], sync, clock_f * f1 / f0, e->temp, n);
    pi_init(&m0, &e->pf0, f0, n);
    pi_init(&m1, &e->pf1, f1, n);
    pi_init(&mq, &e->pq, q, n);
    pi_init(&mm, &e->pmode, p->harmonics, n);
    while (n--) {
        const float a = pi_next(&m0), b = pi_next(&m1), qq = pi_next(&mq);
        const float gain = 1.0f / tw_sqrt((0.5f + qq) * 40.0f * a);
        float x1, x2, mode, lp, bp, hp;
        svf_g_q(&e->lphp, tw_tan_accurate(a), qq);
        svf_g_q(&e->bp[0], tw_tan_accurate(a), qq);
        svf_g_q(&e->bp[1], tw_tan_accurate(b), qq);
        x1 = *in1 * gain, x2 = *in2++ * gain;
        mode = pi_next(&mm);
        hp = svf_tick(&e->lphp, x1, &lp, &bp);
        *out++ = f_min(-mode * 2.0f + 1.0f, 0.0f) * hp + (1.0f - 2.0f * f_abs(mode - 0.5f)) * bp +
                 f_max(1.0f - mode * 2.0f, 0.0f) * lp;
        *in1++ = svf_proc(&e->bp[0], x1, TW_BP) + svf_proc(&e->bp[1], x2, TW_BP);
    }
    pi_end(&m0), pi_end(&m1), pi_end(&mq), pi_end(&mm);
}

/* ---------------------------------------------------------------- 10: particle_engine.cc (its diffuser: fx/diffuser.h,
 * fx_engine.h: 12-bit lines in 8,192 samples) */
#define DF_MASK 8191
enum { DF_AP1 = 0, DF_AP2 = 127, DF_AP3 = 308, DF_AP4 = 578, DF_DAPA = 1023, DF_DAPB = 2677, DF_DEL = 4688 };

void tw_particle_reset(tw_particle_t *e)
{
    int i;
    for (i = 0; i < 8192; i++)
        e->dbuf[i] = 0;
    e->dwp = 0;
}

void tw_particle_init(tw_particle_t *e)
{
    int i;
    for (i = 0; i < 6; i++)
        e->pre_gain[i] = 0.0f, svf_init(&e->pf[i]);
    cos_init_approx(&e->dlfo, 0.3f / 48000.0f * 32.0f);
    e->dlp = 0.0f;
    svf_init(&e->post);
    tw_particle_reset(e);
}

F_AI float df_get(const tw_particle_t *e, int32_t i) { return (float)(int16_t)e->dbuf[i & DF_MASK] / 4096.0f; }
F_AI void df_put(tw_particle_t *e, int32_t i, float v) { e->dbuf[i & DF_MASK] = (uint16_t)tw_clip16((int32_t)(v * 4096.0f)); }

static void diffuse(tw_particle_t *e, float amount, float rt, float *io, size_t n)
{
    const float kap = 0.625f, klp = 0.75f;
    float lp = e->dlp;
    while (n--) {
        float acc, prev, lfo, off, fr, a, b, wet;
        int32_t w, oi;
        if (--e->dwp < 0)
            e->dwp += 8192;
        w = e->dwp;
        lfo = (w & 31) == 0 ? cos_next(&e->dlfo) : cos_value(&e->dlfo);
#define RD_TAIL(base, len, k) prev = df_get(e, w + (base) + (len) - 1), acc += prev * (k)
#define WR_AP(base, k) df_put(e, w + (base), acc), acc *= (k), acc += prev
        acc = *io;
        RD_TAIL(DF_AP1, 126, kap);
        WR_AP(DF_AP1, -kap);
        RD_TAIL(DF_AP2, 180, kap);
        WR_AP(DF_AP2, -kap);
        RD_TAIL(DF_AP3, 269, kap);
        WR_AP(DF_AP3, -kap);
        off = 400.0f + 43.0f * lfo;
        oi = (int32_t)off, fr = off - (float)oi;
        a = df_get(e, w + oi + DF_AP4), b = df_get(e, w + oi + DF_AP4 + 1);
        prev = a + (b - a) * fr, acc += prev * kap;
        WR_AP(DF_AP4, -kap);
        off = 3070.0f + 340.0f * lfo;
        oi = (int32_t)off, fr = off - (float)oi;
        a = df_get(e, w + oi + DF_DEL), b = df_get(e, w + oi + DF_DEL + 1);
        prev = a + (b - a) * fr, acc += prev * rt;
        lp += klp * (acc - lp), acc = lp;
        RD_TAIL(DF_DAPA, 1653, -kap);
        WR_AP(DF_DAPA, kap);
        RD_TAIL(DF_DAPB, 2010, kap);
        WR_AP(DF_DAPB, -kap);
        df_put(e, w + DF_DEL, acc), acc *= 2.0f;
        wet = acc;
#undef RD_TAIL
#undef WR_AP
        *io += amount * (wet - *io);
        ++io;
    }
    e->dlp = lp;
}

void tw_particle_render(tw_particle_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note), ds = tw_note_freq(60.0f + p->timbre * p->timbre * 72.0f);
    const float density = ds * ds * (1.0f / 6.0f), gain = 1.0f / density;
    const float qs = tw_semi(p->morph >= 0.5f ? (p->morph - 0.5f) * 120.0f : 0.0f), q = 0.5f + qs * qs;
    const float spread = 48.0f * p->harmonics * p->harmonics, rds = 2.0f * f_abs(p->morph - 0.5f);
    const float diffusion = p->morph < 0.5f ? rds * rds : 0.0f;
    const int sync = (p->trigger & TW_TRIG_RISING) != 0;
    size_t k;
    int i;
    for (k = 0; k < n; k++)
        out[k] = aux[k] = 0.0f;
    for (i = 0; i < 6; i++) {                             /* Particle::Render */
        float u = tw_rand();
        int can = 1;
        if (sync)
            u = density;
        for (k = 0; k < n; k++) {
            float s = 0.0f;
            if (u <= density) {
                s = u * gain;
                if (can) {
                    const float r = 2.0f * tw_rand() - 1.0f, f = f_min(tw_semi(spread * r) * f0, 0.25f);
                    e->pre_gain[i] = 0.5f / tw_sqrt(q * f * tw_sqrt(density));
                    svf_g_q(&e->pf[i], tw_tan_dirty(f), q);
                    can = 0;
                }
            }
            aux[k] += s;
            out[k] += svf_proc(&e->pf[i], e->pre_gain[i] * s, TW_BP);
            u = tw_rand();
        }
    }
    svf_g_q(&e->post, tw_tan_dirty(f_min(f0, 0.49f)), 0.5f);
    for (k = 0; k < n; k++)
        out[k] = svf_proc(&e->post, out[k], TW_LP);
    diffuse(e, 0.8f * diffusion * diffusion, 0.5f * diffusion + 0.25f, out, n);
}

/* ---------------------------------------------------------------- physical_modelling/delay_line.h (float lines) */
F_AI void dl_write(float *line, uint32_t *wp, uint32_t size, float s)
{
    line[*wp] = s;
    *wp = (*wp - 1u + size) % size;
}
F_AI float dl_read(const float *line, uint32_t wp, uint32_t size, float delay)
{
    int32_t di = (int32_t)delay;
    float f = delay - (float)di, a = line[(wp + (uint32_t)di) % size], b = line[(wp + (uint32_t)di + 1u) % size];
    return a + (b - a) * f;
}
F_AI float dl_read_hermite(const float *line, uint32_t wp, uint32_t size, float delay)
{
    int32_t di = (int32_t)delay;
    float f = delay - (float)di, xm1, x0, x1, x2, c, v, w, a, b;
    uint32_t t = wp + (uint32_t)di + size;
    xm1 = line[(t - 1u) % size], x0 = line[t % size], x1 = line[(t + 1u) % size], x2 = line[(t + 2u) % size];
    c = (x1 - xm1) * 0.5f, v = x0 - x1, w = c + v, a = w + v + (x2 - x0) * 0.5f, b = w + a;
    return (((a * f) - b) * f + c) * f + x0;
}

/* ---------------------------------------------------------------- 11: string_engine.cc (physical_modelling/string.cc,
 * string_voice.cc) */
static void str_reset(tw_pstring_t *s)
{
    int i;
    for (i = 0; i < 1024; i++)
        s->line[i] = 0.0f;
    for (i = 0; i < 256; i++)
        s->stretch[i] = 0.0f;
    s->wp = s->swp = 0;
    svf_init(&s->damp);
    s->dc_pole = 1.0f - 20.0f / TW_SR, s->dc_x = s->dc_y = 0.0f;
    s->dnoise = s->bridge = 0.0f;
    s->out[0] = s->out[1] = 0.0f;
    s->src_phase = 0.0f;
}

static void str_process(tw_pstring_t *st, float f0, float nl, float brightness, float damping, const float *in,
                        float *out, size_t n)
{
    const int dispersion = nl > 0.0f;
    float delay = 1.0f / f0, ratio, dc, df, comp, sp, sc, nas, na, nf, bc, ag;
    tw_pi_t dm;
    if (!dispersion)
        nl = -nl;
    TW_CLAMP(delay, 4.0f, 1024.0f - 4.0f);
    ratio = delay * f0;
    if (ratio >= 0.9999f)
        st->src_phase = 1.0f, ratio = 1.0f;
    dc = f_min(12.0f + damping * damping * 60.0f + brightness * 24.0f, 84.0f);
    df = f_min(f0 * tw_semi(dc), 0.499f);
    if (damping >= 0.95f) {
        float ti = 20.0f * (damping - 0.95f);
        brightness += ti * (1.0f - brightness);
        df += ti * (0.4999f - df);
        dc += ti * (128.0f - dc);
    }
    svf_g_q(&st->damp, tw_tan_fast(df), 0.5f);
    comp = tw_interp(tw_lut_svf_shift, dc, 1.0f);
    pi_init(&dm, &st->delay, delay * comp, n);
    sp = nl * (2.0f - nl) * 0.225f;
    sc = (160.0f / TW_SR) * delay;
    TW_CLAMP(sc, 1.0f, 2.1f);
    nas = nl > 0.75f ? 4.0f * (nl - 0.75f) : 0.0f;
    na = nas * nas * 0.1f;
    nf = 0.06f + 0.94f * brightness * brightness;
    bc = nl * nl * 0.01f;
    ag = -0.618f * nl / (0.15f + f_abs(nl));
    while (n--) {
        st->src_phase += ratio;
        if (st->src_phase > 1.0f) {
            float d, s, old;
            st->src_phase -= 1.0f;
            d = pi_next(&dm);
            if (dispersion) {
                float ap, main;
                st->dnoise += nf * ((tw_rand() - 0.5f) - st->dnoise);
                d *= 1.0f + st->dnoise * na;
                ap = d * sp;
                main = d - ap * (0.408f - sp * 0.308f) * sc;
                if (ap >= 4.0f && main >= 4.0f) {
                    float rd, wr;
                    s = dl_read(st->line, st->wp, 1024, main);
                    rd = st->stretch[(st->swp + (uint32_t)ap) % 256];   /* Allpass */
                    wr = s + ag * rd;
                    dl_write(st->stretch, &st->swp, 256, wr);
                    s = -wr * ag + rd;
                } else
                    s = dl_read_hermite(st->line, st->wp, 1024, d);
            } else {
                float v, sign;
                d *= 1.0f - st->bridge * bc;
                s = dl_read_hermite(st->line, st->wp, 1024, d);
                v = f_abs(s) - 0.025f, sign = s > 0.0f ? 1.0f : -1.5f;
                st->bridge = (f_abs(v) + v) * sign;
            }
            s += *in;
            TW_CLAMP(s, -20.0f, 20.0f);
            old = st->dc_x, st->dc_x = s;
            s = st->dc_y = st->dc_y * st->dc_pole + s - old;
            s = svf_proc(&st->damp, s, TW_LP);
            dl_write(st->line, &st->wp, 1024, s);
            st->out[1] = st->out[0], st->out[0] = s;
        }
        *out++ += tw_xfade(st->out[1], st->out[0], st->src_phase);
        in++;
    }
    pi_end(&dm);
}

void tw_string_reset(tw_string_t *e)
{
    int i;
    for (i = 0; i < 16; i++)
        e->f0_line[i] = 0.0f;
    e->f0_wp = 0;
    for (i = 0; i < 3; i++)
        str_reset(&e->s[i]);
}

void tw_string_init(tw_string_t *e)
{
    int i;
    for (i = 0; i < 3; i++) {
        svf_init(&e->exc[i]);
        e->s[i].delay = 100.0f;
        e->noise_left[i] = 0;
        e->f0[i] = 0.01f;
    }
    e->active = 2;
    tw_string_reset(e);
}

void tw_string_render(tw_string_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note);
    size_t k;
    int i;
    if (p->trigger & TW_TRIG_RISING) {
        e->f0[e->active] = e->f0_line[(e->f0_wp + 14u) % 16u];
        e->active = (e->active + 1) % 3;
    }
    e->f0[e->active] = f0;
    dl_write(e->f0_line, &e->f0_wp, 16, f0);
    for (k = 0; k < n; k++)
        out[k] = aux[k] = 0.0f;
    for (i = 0; i < 3; i++) {                             /* StringVoice::Render */
        const int sustain = (p->trigger & TW_TRIG_UNPATCHED) && i == e->active;
        const int trigger = (p->trigger & TW_TRIG_RISING) && i == e->active;
        float brightness = p->timbre * p->timbre, damping = p->morph, structure = p->harmonics, accent = p->accent;
        const float density = brightness * brightness, fv = e->f0[i];
        float *t = e->temp, nl;
        brightness += 0.25f * accent * (1.0f - brightness);
        damping += 0.25f * accent * (1.0f - damping);
        if (trigger || sustain) {
            const float f = 4.0f * fv;
            const float cutoff = f_min(f * tw_semi((brightness * (2.0f - brightness) - 0.5f) * 72.0f), 0.499f);
            e->noise_left[i] = (uint32_t)(1.0f / fv);
            svf_g_q(&e->exc[i], tw_tan_dirty(cutoff), sustain ? 1.0f : 0.5f);
        }
        if (sustain) {
            const float df = 0.00005f + 0.99995f * density * density, inv = 1.0f / df;
            for (k = 0; k < n; k++) {
                float u = tw_rand();
                t[k] = (u < df ? u * inv : 0.0f) * (8.0f - df * 6.0f) * accent;
            }
        } else if (e->noise_left[i]) {
            uint32_t ns = e->noise_left[i] < n ? e->noise_left[i] : (uint32_t)n;
            e->noise_left[i] -= ns;
            for (k = 0; k < n; k++)
                t[k] = k < ns ? 2.0f * tw_rand() - 1.0f : 0.0f;
        } else
            for (k = 0; k < n; k++)
                t[k] = 0.0f;
        for (k = 0; k < n; k++)
            t[k] = svf_proc(&e->exc[i], t[k], TW_LP), aux[k] += t[k];
        nl = structure < 0.24f ? (structure - 0.24f) * 4.166f : (structure > 0.26f ? (structure - 0.26f) * 1.35135f : 0.0f);
        str_process(&e->s[i], fv, nl, brightness, damping, t, out, n);
    }
}

/* ---------------------------------------------------------------- 12: modal_engine.cc (physical_modelling/modal_voice.cc,
 * resonator.cc: 24 modes) */
static void rsvf_process(float *s1, float *s2, int nb, const float *f, const float *q, const float *gain, int lowpass,
                         int add, const float *in, float *out, size_t n)
{
    float g[4], rg[4], h[4], a[4], b[4];
    int i;
    for (i = 0; i < nb; i++) {
        float r = 1.0f / q[i];
        g[i] = tw_tan_fast(f[i]);
        h[i] = 1.0f / (1.0f + r * g[i] + g[i] * g[i]);
        rg[i] = r + g[i];
        a[i] = s1[i], b[i] = s2[i];
    }
    while (n--) {
        float x = *in++, y = 0.0f;
        for (i = 0; i < nb; i++) {
            const float hp = (x - rg[i] * a[i] - b[i]) * h[i], bp = g[i] * hp + a[i], lp = g[i] * bp + b[i];
            a[i] = g[i] * hp + bp;
            b[i] = g[i] * bp + lp;
            y += gain[i] * (lowpass ? lp : bp);
        }
        if (add)
            *out++ += y;
        else
            *out++ = y;
    }
    for (i = 0; i < nb; i++)
        s1[i] = a[i], s2[i] = b[i];
}

void tw_modal_reset(tw_modal_t *e)
{
    tw_cosine_t c;
    int i;
    e->exc_s1 = e->exc_s2 = 0.0f;
    cos_init_approx(&c, 0.015f);
    for (i = 0; i < 24; i++)
        e->amp[i] = cos_next(&c) * 0.25f, e->s1[i] = e->s2[i] = 0.0f;
}

void tw_modal_init(tw_modal_t *e)
{
    e->harm_lp = 0.0f;
    tw_modal_reset(e);
}

void tw_modal_render(tw_modal_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const int sustain = (p->trigger & TW_TRIG_UNPATCHED) != 0, trigger = (p->trigger & TW_TRIG_RISING) != 0;
    const float accent = p->accent;
    float f0 = tw_note_freq(p->note), structure, brightness = p->timbre, damping = p->morph, density, range, f, cutoff, q,
          one = 1.0f, *t = e->temp, stiff, harmonic, stretch = 1.0f, qs, qq, qloss, mf[4], mq[4], ma[4];
    size_t k;
    int i, bc = 0, batch = 0;
    for (k = 0; k < n; k++)
        out[k] = aux[k] = 0.0f;
    e->harm_lp += 0.01f * (p->harmonics - e->harm_lp);
    structure = e->harm_lp;
    density = brightness * brightness;                    /* ModalVoice::Render */
    brightness += 0.25f * accent * (1.0f - brightness);
    damping += 0.25f * accent * (1.0f - damping);
    range = sustain ? 36.0f : 60.0f;
    f = sustain ? 4.0f * f0 : 2.0f * f0;
    cutoff = f_min(f * tw_semi((brightness * (2.0f - brightness) - 0.5f) * range), 0.499f);
    q = sustain ? 0.7f : 1.5f;
    if (sustain) {
        const float df = 0.00005f + 0.99995f * density * density, inv = 1.0f / df;
        for (k = 0; k < n; k++) {
            float u = tw_rand();
            t[k] = (u < df ? u * inv : 0.0f) * (4.0f - df * 3.0f) * accent;
        }
    } else {
        for (k = 0; k < n; k++)
            t[k] = 0.0f;
        if (trigger) {
            const float att = 1.0f - damping * 0.5f, amp = (0.12f + 0.08f * accent) * att;
            t[0] = amp * tw_semi(cutoff * cutoff * 24.0f) / cutoff;
        }
    }
    rsvf_process(&e->exc_s1, &e->exc_s2, 1, &cutoff, &q, &one, 1, 0, t, t, n);
    for (k = 0; k < n; k++)
        aux[k] += t[k];
    stiff = tw_interp(tw_lut_stiffness, structure, 64.0f);   /* Resonator::Process */
    {
        float sf = 1.0f, s = stiff;
        for (i = 0; i < 2; i++) {
            sf += s;
            s *= s < 0.0f ? 0.93f : 0.98f;
        }
        f0 *= 1.0f / sf;
    }
    harmonic = f0;
    qs = tw_semi(damping * 79.7f);
    qq = 500.0f * qs * qs;
    brightness *= 1.0f - structure * 0.3f;
    brightness *= 1.0f - damping * 0.3f;
    qloss = brightness * (2.0f - brightness) * 0.85f + 0.15f;
    for (i = 0; i < 24; i++) {
        float mfreq = harmonic * stretch;
        if (mfreq >= 0.499f)
            mfreq = 0.499f;
        mf[bc] = mfreq;
        mq[bc] = 1.0f + mfreq * qq;
        ma[bc] = e->amp[i] * (1.0f - mfreq * 2.0f);
        if (++bc == 4) {
            bc = 0;
            rsvf_process(&e->s1[batch * 4], &e->s2[batch * 4], 4, mf, mq, ma, 0, 1, t, out, n);
            ++batch;
        }
        stretch += stiff;
        stiff *= stiff < 0.0f ? 0.93f : 0.98f;
        harmonic += f0;
        qq *= qloss;
    }
}

/* ---------------------------------------------------------------- 13: bass_drum_engine.cc (drums/analog_bass_drum.h,
 * synthetic_bass_drum.h, fx/overdrive.h) */
static float diode(float x)
{
    if (x >= 0.0f)
        return x;
    x *= 2.0f;
    return 0.7f * x / (1.0f + f_abs(x));
}

static void abd_init(tw_abd_t *d)
{
    d->pulse_left = d->fm_left = 0;
    d->pulse = d->pulse_height = d->pulse_lp = d->fm_lp = d->retrig = d->lp_out = d->tone_lp = d->sustain_gain = 0.0f;
    svf_init(&d->res);
    tw_sine_init(&d->osc);
}

static void abd_render(tw_abd_t *d, int sustain, int trigger, float accent, float f0, float tone, float decay,
                       float attack_fm, float self_fm, float *out, size_t n)
{
    const float pulse_decay = 9.6f, pulse_filter = 4.8f, retrig_dur = 0.05f * TW_SR;
    const float scale = 0.001f / f0, q = 1500.0f * tw_semi(decay * 80.0f);
    const float tone_f = f_min(4.0f * f0 * tw_semi(tone * 108.0f), 1.0f), leak = 0.08f * (tone + 0.25f);
    tw_pi_t sg;
    if (trigger)
        d->pulse_left = 48, d->fm_left = 288, d->pulse_height = 3.0f + 7.0f * accent, d->lp_out = 0.0f;
    pi_init(&sg, &d->sustain_gain, accent * decay, n);
    while (n--) {
        float pulse = 0.0f, fmp = 0.0f, punch, f, ro;
        if (d->pulse_left) {
            --d->pulse_left;
            pulse = d->pulse_left ? d->pulse_height : d->pulse_height - 1.0f;
            d->pulse = pulse;
        } else {
            d->pulse *= 1.0f - 1.0f / pulse_decay;
            pulse = d->pulse;
        }
        if (sustain)
            pulse = 0.0f;
        d->pulse_lp += (1.0f / pulse_filter) * (pulse - d->pulse_lp);
        pulse = diode((pulse - d->pulse_lp) + pulse * 0.044f);
        if (d->fm_left) {
            --d->fm_left;
            fmp = 1.0f;
            d->retrig = d->fm_left ? 0.0f : -0.8f;
        } else
            d->retrig *= 1.0f - 1.0f / retrig_dur;
        if (sustain)
            fmp = 0.0f;
        d->fm_lp += (1.0f / pulse_filter) * (fmp - d->fm_lp);
        punch = 0.7f + diode(10.0f * d->lp_out - 1.0f);
        f = f0 * (1.0f + d->fm_lp * 1.7f * attack_fm + punch * 0.08f * self_fm);
        TW_CLAMP(f, 0.0f, 0.4f);
        if (sustain) {                                    /* SineOscillator::Next(f, amp, &sin, &cos) */
            float a = pi_next(&sg);
            if (f >= 0.5f)
                f = 0.5f;
            d->osc.phase += f;
            if (d->osc.phase >= 1.0f)
                d->osc.phase -= 1.0f;
            ro = a * tw_interp(tw_lut_sine, d->osc.phase, 1024.0f);
            d->lp_out = a * tw_interp(tw_lut_sine + 256, d->osc.phase, 1024.0f);
        } else {
            float lp, bp;
            svf_g_q(&d->res, tw_tan_dirty(f), 1.0f + q * f);
            svf_tick(&d->res, (pulse - d->retrig * 0.2f) * scale, &lp, &bp);
            ro = bp, d->lp_out = lp;
        }
        d->tone_lp += tone_f * (pulse * leak + ro - d->tone_lp);
        *out++ = d->tone_lp;
    }
    pi_end(&sg);
}

static void sbd_init(tw_sbd_t *d)
{
    d->phase = d->pnoise = d->f0 = d->fm = d->fm_lp = d->body_lp = d->body = d->tr = d->tr_lp = 0.0f;
    d->body_pw = d->fm_pw = 0;
    d->tone_lp = d->sustain_gain = 0.0f;
    d->click_lp = d->click_hp = 0.0f;
    svf_init(&d->click_f);
    svf_g_q(&d->click_f, tw_tan_fast(5000.0f / TW_SR), 2.0f);
    d->noise_lp = d->noise_hp = 0.0f;
}

static float sbd_sine(float phase, float pn, float dirt)
{
    float tri, sine, clean;
    phase += pn * dirt;
    phase = phase - (float)(int32_t)phase;
    tri = (phase < 0.5f ? phase : 1.0f - phase) * 4.0f - 1.0f;
    sine = 2.0f * tri / (1.0f + f_abs(tri));
    clean = tw_interp_wrap(tw_lut_sine, phase + 0.75f, 1024.0f);
    return sine + (1.0f - dirt) * (clean - sine);
}

static float sbd_vca(float s, float gain)
{
    s = (s - 0.6f) * gain;
    return 3.0f * s / (2.0f + f_abs(s)) + gain * 0.3f;
}

static void sbd_render(tw_sbd_t *d, int sustain, int trigger, float accent, float f0, float tone, float decay, float dirt,
                       float fm_amount, float fm_decay_p, float *out, size_t n)
{
    float fm_decay, body_decay, tr_decay, tone_f;
    tw_pi_t f0m, sg;
    decay *= decay;
    fm_decay_p *= fm_decay_p;
    pi_init(&f0m, &d->f0, f0, n);
    dirt *= f_max(1.0f - 8.0f * f0, 0.0f);
    fm_decay = 1.0f - 1.0f / (0.008f * (1.0f + fm_decay_p * 4.0f) * TW_SR);
    body_decay = 1.0f - 1.0f / (0.02f * TW_SR) * tw_semi(-decay * 60.0f);
    tr_decay = 1.0f - 1.0f / (0.005f * TW_SR);
    tone_f = f_min(4.0f * f0 * tw_semi(tone * 108.0f), 1.0f);
    if (trigger) {
        d->fm = 1.0f;
        d->body = d->tr = 0.3f + 0.7f * accent;
        d->body_pw = (int)(TW_SR * 0.001f);
        d->fm_pw = (int)(TW_SR * 0.0013f);
    }
    pi_init(&sg, &d->sustain_gain, accent * decay, n);
    while (n--) {
        float mix = 0.0f;
        d->pnoise += 0.002f * ((tw_rand() - 0.5f) - d->pnoise);
        if (sustain) {
            float body;
            d->phase += pi_next(&f0m);
            if (d->phase >= 1.0f)
                d->phase -= 1.0f;
            body = sbd_sine(d->phase, d->pnoise, dirt);
            mix -= sbd_vca(body, pi_next(&sg));
        } else {
            float body, transient, c, err, ns;
            if (d->fm_pw) {
                --d->fm_pw;
                d->phase = 0.25f;
            } else {
                float fm;
                d->fm *= fm_decay;
                fm = 1.0f + fm_amount * 3.5f * d->fm_lp;
                d->phase += f_min(pi_next(&f0m) * fm, 0.5f);
                if (d->phase >= 1.0f)
                    d->phase -= 1.0f;
            }
            if (d->body_pw)
                --d->body_pw;
            else
                d->body *= body_decay, d->tr *= tr_decay;
            d->body_lp += 0.1f * (d->body - d->body_lp);
            d->tr_lp += 0.1f * (d->tr - d->tr_lp);
            d->fm_lp += 0.1f * (d->fm - d->fm_lp);
            body = sbd_sine(d->phase, d->pnoise, dirt);
            c = d->body_pw ? 0.0f : 1.0f;                 /* SyntheticBassDrumClick::Process */
            err = c - d->click_lp;
            d->click_lp += (err > 0 ? 0.5f : 0.1f) * err;
            d->click_hp += 0.04f * (d->click_lp - d->click_hp);
            transient = svf_proc(&d->click_f, d->click_lp - d->click_hp, TW_LP);
            ns = tw_rand();                               /* SyntheticBassDrumAttackNoise::Render */
            d->noise_lp += 0.05f * (ns - d->noise_lp);
            d->noise_hp += 0.005f * (d->noise_lp - d->noise_hp);
            transient += d->noise_lp - d->noise_hp;
            mix -= sbd_vca(body, d->body_lp);
            mix -= transient * d->tr_lp * tone;
        }
        d->tone_lp += tone_f * (mix - d->tone_lp);
        *out++ = d->tone_lp;
    }
    pi_end(&f0m), pi_end(&sg);
}

static void od_process(float *pre_s, float *post_s, float drive, float *io, size_t n)
{
    const float d2 = drive * drive, pa = drive * 0.5f, pb = d2 * d2 * drive * 24.0f, pre = pa + (pb - pa) * d2;
    const float sq = drive * (2.0f - drive), post = 1.0f / tw_softclip(0.33f + sq * (pre - 0.33f));
    tw_pi_t a, b;
    pi_init(&a, pre_s, pre, n);
    pi_init(&b, post_s, post, n);
    while (n--) {
        float x = pi_next(&a) * *io;
        *io++ = tw_softclip(x) * pi_next(&b);
    }
    pi_end(&a), pi_end(&b);
}

void tw_bd_init(tw_bd_t *e)
{
    abd_init(&e->a), sbd_init(&e->s);
    e->od_pre = e->od_post = 0.0f;
}

void tw_bd_render(tw_bd_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note), afm = f_min(p->harmonics * 4.0f, 1.0f);
    const float sfm = f_max(f_min(p->harmonics * 4.0f - 1.0f, 1.0f), 0.0f);
    const float drive = f_max(p->harmonics * 2.0f - 1.0f, 0.0f) * f_max(1.0f - 16.0f * f0, 0.0f);
    const int sustain = (p->trigger & TW_TRIG_UNPATCHED) != 0, trig = (p->trigger & TW_TRIG_RISING) != 0;
    abd_render(&e->a, sustain, trig, p->accent, f0, p->timbre, p->morph, afm, sfm, out, n);
    od_process(&e->od_pre, &e->od_post, 0.5f + 0.5f * drive, out, n);
    sbd_render(&e->s, sustain, trig, p->accent, f0, p->timbre, p->morph,
               sustain ? p->harmonics : 0.4f - 0.25f * p->morph * p->morph, f_min(p->harmonics * 2.0f, 1.0f),
               f_max(p->harmonics * 2.0f - 1.0f, 0.0f), aux, n);
}

/* ---------------------------------------------------------------- 14: snare_drum_engine.cc (drums/analog_snare_drum.h,
 * synthetic_snare_drum.h) */
static void asd_render(tw_asd_t *d, int sustain, int trigger, float accent, float f0, float tone, float decay, float snappy,
                       float *out, size_t n)
{
    static const float modes[5] = { 1.00f, 2.00f, 3.18f, 4.16f, 5.62f };
    const float dxt = decay * (1.0f + decay * (decay - 1.0f)), pulse_decay = 4.8f;
    const float q = 2000.0f * tw_semi(dxt * 84.0f);
    const float nd = 1.0f - 0.0017f * tw_semi(-decay * (50.0f + snappy * 10.0f));
    const float leak = snappy * (2.0f - snappy) * 0.1f;
    float f[5], gain[5], fn;
    tw_pi_t sg;
    int i;
    snappy = snappy * 1.1f - 0.05f;
    TW_CLAMP(snappy, 0.0f, 1.0f);
    if (trigger)
        d->pulse_left = 48, d->pulse_height = 3.0f + 7.0f * accent, d->noise_env = 2.0f;
    for (i = 0; i < 5; i++) {
        f[i] = f_min(f0 * modes[i], 0.499f);
        svf_g_q(&d->res[i], tw_tan_fast(f[i]), 1.0f + f[i] * (i == 0 ? q : q * 0.25f));
    }
    if (tone < 0.666667f) {
        tone *= 1.5f;
        gain[0] = 1.5f + (1.0f - tone) * (1.0f - tone) * 4.5f;
        gain[1] = 2.0f * tone + 0.15f;
        gain[2] = gain[3] = gain[4] = 0.0f;
    } else {
        tone = (tone - 0.666667f) * 3.0f;
        gain[0] = 1.5f - tone * 0.5f;
        gain[1] = 2.15f - tone * 0.7f;
        for (i = 2; i < 5; i++)
            gain[i] = tone, tone *= tone;
    }
    fn = f0 * 16.0f;
    TW_CLAMP(fn, 0.0f, 0.499f);
    svf_g_q(&d->noise_f, tw_tan_fast(fn), 1.0f + fn * 1.5f);
    pi_init(&sg, &d->sustain_gain, accent * decay, n);
    while (n--) {
        float pulse, sgv, shell = 0.0f, noise;
        if (d->pulse_left) {
            --d->pulse_left;
            pulse = d->pulse_left ? d->pulse_height : d->pulse_height - 1.0f;
            d->pulse = pulse;
        } else {
            d->pulse *= 1.0f - 1.0f / pulse_decay;
            pulse = d->pulse;
        }
        sgv = pi_next(&sg);
        d->pulse_lp += 0.75f * (pulse - d->pulse_lp);
        for (i = 0; i < 5; i++) {
            const float exc = i == 0 ? (pulse - d->pulse_lp) + 0.006f * pulse : 0.026f * pulse;
            shell += gain[i] * (sustain ? tw_sine_next(&d->osc[i], f[i]) * sgv * 0.25f
                                        : svf_proc(&d->res[i], exc, TW_BP) + exc * leak);
        }
        shell = tw_softclip(shell);
        noise = 2.0f * tw_rand() - 1.0f;
        if (noise < 0.0f)
            noise = 0.0f;
        d->noise_env *= nd;
        noise *= (sustain ? sgv : d->noise_env) * snappy * 2.0f;
        noise = svf_proc(&d->noise_f, noise, TW_BP);
        *out++ = noise + shell * (1.0f - snappy);
    }
    pi_end(&sg);
}

static float ssd_sine(float phase)
{
    float t = (phase < 0.5f ? phase : 1.0f - phase) * 4.0f - 1.3f;
    return 2.0f * t / (1.0f + f_abs(t));
}

static void ssd_render(tw_ssd_t *d, int sustain, int trigger, float accent, float f0, float fm_amount, float decay,
                       float snappy, float *out, size_t n)
{
    const float dxt = decay * (1.0f + decay * (decay - 1.0f));
    float drum_decay, snare_decay, fm_decay, dl, sl;
    tw_pi_t sg;
    fm_amount *= fm_amount;
    drum_decay = 1.0f - 1.0f / (0.015f * TW_SR) * tw_semi(-dxt * 72.0f - fm_amount * 12.0f + snappy * 7.0f);
    snare_decay = 1.0f - 1.0f / (0.01f * TW_SR) * tw_semi(-decay * 60.0f - snappy * 7.0f);
    fm_decay = 1.0f - 1.0f / (0.007f * TW_SR);
    snappy = snappy * 1.1f - 0.05f;
    TW_CLAMP(snappy, 0.0f, 1.0f);
    dl = tw_sqrt(1.0f - snappy), sl = tw_sqrt(snappy);
    op_set_g(&d->snare_hp, tw_tan_fast(f_min(10.0f * f0, 0.5f)));
    svf_g_q(&d->snare_lp, tw_tan_fast(f_min(35.0f * f0, 0.5f)), 0.5f + 2.0f * snappy);
    op_set_g(&d->drum_lp, tw_tan_fast(3.0f * f0));
    if (trigger) {
        d->snare_amp = d->drum_amp = 0.3f + 0.7f * accent;
        d->fm = 1.0f;
        d->phase[0] = d->phase[1] = 0.0f;
        d->hold = (int)((0.04f + decay * 0.03f) * TW_SR);
    }
    pi_init(&sg, &d->sustain_gain, accent * decay, n);
    while (n--) {
        float rn = 0.0f, rna, f, drum, snare;
        if (sustain) {
            d->snare_amp = pi_next(&sg);
            d->drum_amp = d->snare_amp;
            d->fm = 0.0f;
        } else {
            d->drum_amp *= (d->drum_amp > 0.03f || !(n & 1)) ? drum_decay : 1.0f;
            if (d->hold)
                --d->hold;
            else
                d->snare_amp *= snare_decay;
            d->fm *= fm_decay;
        }
        rna = (0.125f - f0) * 8.0f;
        TW_CLAMP(rna, 0.0f, 1.0f);
        rna *= rna;
        rna *= fm_amount;
        rn += d->phase[0] > 0.5f ? -1.0f : 1.0f;
        rn += d->phase[1] > 0.5f ? -1.0f : 1.0f;
        rn *= rna * 0.025f;
        f = f0 * (1.0f + fm_amount * (4.0f * d->fm));
        d->phase[0] += f;
        d->phase[1] += f * 1.47f;
        if (rna > 0.1f) {
            if (d->phase[0] >= 1.0f + rn)
                d->phase[0] = 1.0f - d->phase[0];
            if (d->phase[1] >= 1.0f + rn)
                d->phase[1] = 1.0f - d->phase[1];
        } else {
            if (d->phase[0] >= 1.0f)
                d->phase[0] -= 1.0f;
            if (d->phase[1] >= 1.0f)
                d->phase[1] -= 1.0f;
        }
        drum = -0.1f + ssd_sine(d->phase[0]) * 0.60f + ssd_sine(d->phase[1]) * 0.25f;
        drum *= d->drum_amp * dl;
        drum = op_lp(&d->drum_lp, drum);
        snare = svf_proc(&d->snare_lp, tw_rand(), TW_LP);
        snare = op_hp(&d->snare_hp, snare);
        snare = (snare + 0.1f) * (d->snare_amp + d->fm) * sl;
        *out++ = snare + drum;
    }
    pi_end(&sg);
}

void tw_sd_init(tw_sd_t *e)
{
    tw_asd_t *a = &e->a;
    tw_ssd_t *s = &e->s;
    int i;
    a->pulse_left = 0;
    a->pulse = a->pulse_height = a->pulse_lp = a->noise_env = a->sustain_gain = 0.0f;
    for (i = 0; i < 5; i++)
        svf_init(&a->res[i]), tw_sine_init(&a->osc[i]);
    svf_init(&a->noise_f);
    s->phase[0] = s->phase[1] = s->drum_amp = s->snare_amp = s->fm = s->sustain_gain = 0.0f;
    s->hold = 0;
    op_init(&s->drum_lp), op_init(&s->snare_hp);
    svf_init(&s->snare_lp);
}

void tw_sd_render(tw_sd_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note);
    const int sustain = (p->trigger & TW_TRIG_UNPATCHED) != 0, trig = (p->trigger & TW_TRIG_RISING) != 0;
    asd_render(&e->a, sustain, trig, p->accent, f0, p->timbre, p->morph, p->harmonics, out, n);
    ssd_render(&e->s, sustain, trig, p->accent, f0, p->timbre, p->morph, p->harmonics, aux, n);
}

/* ---------------------------------------------------------------- 15: hi_hat_engine.cc (drums/hi_hat.h) */
static void hh_render(tw_hh_t *h, int ring, int sustain, int trigger, float accent, float f0, float tone, float decay,
                      float noisiness, float *t1, float *t2, float *out, size_t n)
{
    const float env_decay = 1.0f - 0.003f * tw_semi(-decay * 84.0f), cut_decay = 1.0f - 0.0025f * tw_semi(-decay * 36.0f);
    float cutoff, nf;
    size_t i;
    tw_pi_t sg;
    if (trigger)
        h->env = (1.5f + 0.5f * (1.0f - decay)) * (0.3f + 0.7f * accent);
    if (!ring) {                                          /* SquareNoise */
        static const float ratios[6] = { 1.0f, 1.304f, 1.466f, 1.787f, 1.932f, 2.536f };
        uint32_t inc[6];
        int k;
        for (k = 0; k < 6; k++) {
            float f = 2.0f * f0 * ratios[k];
            if (f >= 0.499f)
                f = 0.499f;
            inc[k] = (uint32_t)(f * 4294967296.0f);
        }
        for (i = 0; i < n; i++) {
            uint32_t nz = 0;
            for (k = 0; k < 6; k++)
                h->sq[k] += inc[k], nz += h->sq[k] >> 31;
            out[i] = 0.33f * (float)nz - 1.0f;
        }
    } else {                                              /* RingModNoise */
        const float f = 2.0f * f0, r = f / (0.01f + f);
        static const float hz[6] = { 200.0f, 7530.0f, 510.0f, 8075.0f, 730.0f, 10500.0f };
        int k;
        for (i = 0; i < n; i++)
            out[i] = 0.0f;
        for (k = 0; k < 6; k += 2) {
            tw_osc_render(&h->osc[k], OSH_SQUARE, hz[k] / TW_SR * r, 0.5f, 0, t1, n);
            tw_osc_render(&h->osc[k + 1], OSH_SAW, hz[k + 1] / TW_SR * r, 0.5f, 0, t2, n);
            for (i = 0; i < n; i++)
                out[i] += t1[i] * t2[i];
        }
    }
    cutoff = 150.0f / TW_SR * tw_semi(tone * 72.0f);
    TW_CLAMP(cutoff, 0.0f, 16000.0f / TW_SR);
    svf_g_q(&h->color, tw_tan_accurate(cutoff), ring ? 1.0f : 3.0f + 6.0f * tone);
    for (i = 0; i < n; i++)
        out[i] = svf_proc(&h->color, out[i], TW_BP);
    noisiness *= noisiness;
    nf = f0 * (16.0f + 16.0f * (1.0f - noisiness));
    TW_CLAMP(nf, 0.0f, 0.5f);
    for (i = 0; i < n; i++) {
        h->nclock += nf;
        if (h->nclock >= 1.0f)
            h->nclock -= 1.0f, h->nsample = tw_rand() - 0.5f;
        out[i] += noisiness * (h->nsample - out[i]);
    }
    pi_init(&sg, &h->sustain_gain, accent * decay, n);
    for (i = 0; i < n; i++) {
        float g, s = out[i];
        h->env *= h->env > 0.5f ? env_decay : cut_decay;
        g = sustain ? pi_next(&sg) : h->env;
        if (!ring) {                                      /* SwingVCA */
            s *= s > 0.0f ? 10.0f : 0.1f;
            s = s / (1.0f + f_abs(s));
            out[i] = (s + 1.0f) * g;
        } else
            out[i] = s * g;
    }
    pi_end(&sg);
    svf_g_q(&h->hpf, tw_tan_accurate(cutoff), 0.5f);
    for (i = 0; i < n; i++)
        out[i] = svf_proc(&h->hpf, out[i], TW_HP);
}

void tw_hh_init(tw_hh_t *e)
{
    int i, k;
    for (i = 0; i < 2; i++) {
        tw_hh_t *h = &e[i];
        h->env = h->nclock = h->nsample = h->sustain_gain = 0.0f;
        for (k = 0; k < 6; k++)
            h->sq[k] = 0, tw_osc_init(&h->osc[k]);
        svf_init(&h->color), svf_init(&h->hpf);
    }
}

void tw_hihat_render(tw_hihat_t *e, const tw_par_t *p, float *out, float *aux, size_t n)
{
    const float f0 = tw_note_freq(p->note);
    const int sustain = (p->trigger & TW_TRIG_UNPATCHED) != 0, trig = (p->trigger & TW_TRIG_RISING) != 0;
    hh_render(&e->h[0], 0, sustain, trig, p->accent, f0, p->timbre, p->morph, p->harmonics, e->t1, e->t2, out, n);
    hh_render(&e->h[1], 1, sustain, trig, p->accent, f0, p->timbre, p->morph, p->harmonics, e->t1, e->t2, aux, n);
}
