/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Plaits' speech engine (plaits/dsp/speech/, engine/speech_engine.cc) in C. Plaits: Copyright 2016-2021 Emilie
 * Gillet, MIT licence (its notice: sfm_tw_osc.c). */
#include "sfm_tw_speech.h"

/* ---------------------------------------------------------------- naive_speech_synth.cc */
static const uint8_t naive_ph[5][5][5][2] = {
    {{{74, 255}, {83, 114}, {97, 90}, {98, 90}, {100, 25}}, {{75, 255}, {84, 128}, {100, 114}, {101, 101}, {103, 20}},
     {{76, 255}, {85, 128}, {100, 18}, {102, 16}, {104, 3}}, {{79, 255}, {85, 161}, {101, 25}, {104, 4}, {110, 0}},
     {{79, 255}, {85, 128}, {101, 6}, {106, 25}, {110, 0}}},
    {{{67, 255}, {91, 64}, {98, 90}, {101, 64}, {102, 32}}, {{67, 255}, {92, 51}, {99, 64}, {103, 51}, {105, 25}},
     {{69, 255}, {93, 51}, {100, 32}, {102, 25}, {103, 25}}, {{67, 255}, {91, 16}, {100, 8}, {103, 4}, {110, 0}},
     {{65, 255}, {95, 25}, {101, 45}, {105, 2}, {110, 0}}},
    {{{59, 255}, {92, 8}, {99, 40}, {102, 20}, {104, 10}}, {{61, 255}, {94, 45}, {101, 32}, {103, 25}, {105, 8}},
     {{60, 255}, {93, 16}, {101, 16}, {104, 4}, {105, 4}}, {{65, 255}, {92, 25}, {100, 8}, {105, 4}, {110, 0}},
     {{60, 255}, {96, 64}, {101, 12}, {106, 12}, {110, 1}}},
    {{{67, 255}, {78, 72}, {98, 22}, {99, 25}, {101, 2}}, {{67, 255}, {79, 80}, {99, 64}, {101, 64}, {102, 12}},
     {{68, 255}, {79, 80}, {100, 12}, {102, 20}, {103, 5}}, {{69, 255}, {79, 90}, {101, 40}, {104, 10}, {110, 0}},
     {{69, 255}, {79, 72}, {101, 20}, {106, 20}, {110, 0}}},
    {{{65, 255}, {74, 25}, {98, 6}, {100, 10}, {101, 4}}, {{65, 255}, {74, 25}, {100, 36}, {101, 51}, {103, 12}},
     {{66, 255}, {75, 25}, {100, 18}, {102, 8}, {104, 5}}, {{63, 255}, {77, 64}, {99, 8}, {104, 2}, {110, 0}},
     {{63, 255}, {77, 40}, {100, 4}, {106, 2}, {110, 0}}}};

static void naive_init(tw_speech_t *e)
{
    int i;
    tw_osc_init(&e->naive.pulse);
    e->naive.frequency = 0.0f, e->naive.click = 0;
    for (i = 0; i < 5; i++)
        svf_init(&e->naive.filter[i]);
    svf_init(&e->naive.color);
    svf_g_q(&e->naive.color, tw_tan_dirty(800.0f / TW_SR), 0.5f);
}

static void naive_render(tw_speech_t *e, int click, float frequency, float phoneme, float reg, float *exc, float *out,
                         size_t n)
{
    float p, r, pf, rf;
    int32_t pi, ri;
    size_t k;
    int i;
    if (click)
        e->naive.click = (uint32_t)(TW_SR * 0.05f);
    e->naive.click -= e->naive.click < n ? e->naive.click : (uint32_t)n;
    if (e->naive.click)
        frequency *= 0.5f;
    tw_osc_render(&e->naive.pulse, OSH_IMPULSE, frequency, 0.5f, 0, exc, n);
    for (k = 0; k < n; k++)
        exc[k] = svf_proc(&e->naive.color, exc[k], TW_BP) * 4.0f;
    p = phoneme * (5 - 1.001f), r = reg * (5 - 1.001f);
    pi = (int32_t)p, pf = p - (float)pi;
    ri = (int32_t)r, rf = r - (float)ri;
    for (k = 0; k < n; k++)
        out[k] = 0.0f;
    for (i = 0; i < 5; i++) {
        const uint8_t *a = naive_ph[pi][ri][i], *b = naive_ph[pi][ri + 1][i], *c = naive_ph[pi + 1][ri][i],
                      *d = naive_ph[pi + 1][ri + 1][i];
        float f0 = a[0] + (b[0] - a[0]) * rf, f1 = c[0] + (d[0] - c[0]) * rf, f = f0 + (f1 - f0) * pf;
        float a0 = a[1] + (b[1] - a[1]) * rf, a1 = c[1] + (d[1] - c[1]) * rf, amp = (a0 + (a1 - a0) * pf) / 256.0f;
        if (f >= 160.0f)
            f = 160.0f;
        f = TW_A0 * tw_semi(f - 33.0f);
        if (e->naive.click && i == 0)
            f *= 0.5f;
        svf_g_q(&e->naive.filter[i], tw_tan_dirty(f), 20.0f);
        for (k = 0; k < n; k++)
            out[k] += amp * svf_proc(&e->naive.filter[i], exc[k], TW_BP);
    }
}

/* ---------------------------------------------------------------- sam_speech_synth.cc */
static const uint8_t sam_ph[17][3][2] = {
    {{60, 15}, {90, 13}, {200, 1}},  {{40, 13}, {114, 12}, {139, 6}}, {{33, 14}, {155, 12}, {209, 7}},
    {{22, 13}, {189, 10}, {247, 8}}, {{51, 15}, {99, 12}, {195, 1}},  {{29, 13}, {65, 8}, {180, 0}},
    {{13, 12}, {103, 3}, {182, 0}},  {{20, 15}, {114, 3}, {213, 0}},  {{13, 7}, {164, 3}, {222, 14}},
    {{13, 9}, {121, 9}, {254, 0}},   {{40, 12}, {112, 10}, {114, 5}}, {{24, 13}, {54, 8}, {157, 0}},
    {{33, 14}, {155, 12}, {166, 7}}, {{36, 14}, {83, 8}, {249, 1}},   {{40, 14}, {114, 12}, {139, 6}},
    {{13, 5}, {58, 5}, {182, 5}},    {{13, 7}, {164, 10}, {222, 14}}};
static const float sam_amp[16] = {0.03125000f, 0.03756299f, 0.04515131f, 0.05427259f, 0.06523652f, 0.07841532f,
                                  0.09425646f, 0.11329776f, 0.13618570f, 0.16369736f, 0.19676682f, 0.23651683f,
                                  0.28429697f, 0.34172946f, 0.41076422f, 0.49374509f};

static void sam_init(tw_speech_t *e)
{
    e->sam.phase = e->sam.frequency = e->sam.pulse_next = e->sam.pulse_lp = 0.0f;
    e->sam.fph[0] = e->sam.fph[1] = e->sam.fph[2] = 0;
    e->sam.consonant_samples = 0, e->sam.consonant_index = 0.0f;
}

static void sam_render(tw_speech_t *e, int consonant, float frequency, float vowel, float shift, float *exc, float *out,
                       size_t n)
{
    uint32_t ff[3];
    float fa[3], phoneme, pf, next;
    int32_t pn;
    int i;
    tw_pi_t fm;
    if (frequency >= 0.0625f)
        frequency = 0.0625f;
    if (consonant) {
        int r = (int)((vowel + 3.0f * frequency + 7.0f * shift) * 8.0f);
        e->sam.consonant_samples = (uint32_t)(TW_SR * 0.05f);
        e->sam.consonant_index = (float)(r % 8);
    }
    e->sam.consonant_samples -= e->sam.consonant_samples < n ? e->sam.consonant_samples : (uint32_t)n;
    phoneme = e->sam.consonant_samples ? (e->sam.consonant_index + 9.0f) : vowel * (9 - 1.0001f);
    pn = (int32_t)phoneme, pf = phoneme - (float)pn;
    shift = 1.0f + shift * 2.5f;
    for (i = 0; i < 3; i++) {
        float f1 = sam_ph[pn][i][0], f2 = sam_ph[pn + 1][i][0], f = f1 + (f2 - f1) * pf, a1, a2;
        f *= 8.0f * shift * 4294967296.0f / TW_SR;
        ff[i] = (uint32_t)f;
        a1 = sam_amp[sam_ph[pn][i][1]], a2 = sam_amp[sam_ph[pn + 1][i][1]];
        fa[i] = a1 + (a2 - a1) * pf;
    }
    pi_init(&fm, &e->sam.frequency, frequency, n);
    next = e->sam.pulse_next;
    while (n--) {
        float th = next, f = pi_next(&fm), d, s;
        next = 0.0f;
        e->sam.phase += f;
        if (e->sam.phase >= 1.0f) {
            float t;
            e->sam.phase -= 1.0f;
            t = e->sam.phase / f;
            for (i = 0; i < 3; i++)
                e->sam.fph[i] = (uint32_t)(t * (float)ff[i]);
            th -= tw_this_blep(t), next -= tw_next_blep(t);
        } else
            for (i = 0; i < 3; i++)
                e->sam.fph[i] += ff[i];
        next += e->sam.phase;
        d = th - 0.5f - e->sam.pulse_lp;
        e->sam.pulse_lp += f_min(16.0f * f, 1.0f) * d;
        *exc++ = d;
        s = 0;
        s += tw_lut_sine[e->sam.fph[0] >> 22] * fa[0];
        s += tw_lut_sine[e->sam.fph[1] >> 22] * fa[1];
        s += tw_lut_sine[e->sam.fph[2] >> 22] * fa[2];
        *out++ = s * (1.0f - e->sam.phase);
    }
    e->sam.pulse_next = next;
    pi_end(&fm);
}

/* ---------------------------------------------------------------- lpc_speech_synth.cc */
#define LPC_PULSE_N 640

static void lpc_render(tw_speech_t *e, float prosody, float pitch_shift, float *exc, float *out, size_t n)
{
    const float base = 100.0f / 8000.0f;
    float f = (base + (e->ctl.syn.frequency - base) * prosody) * pitch_shift, next = e->ctl.syn.next;
    float *k = e->ctl.syn.k, *s = e->ctl.syn.s;
    TW_CLAMP(f, 0.0f, 0.5f);
    while (n--) {
        float th = next, x[11];
        int j;
        e->ctl.syn.phase += f;
        next = 0.0f;
        if (e->ctl.syn.phase >= 1.0f) {
            float rt, d = 0.0f;
            int rs;
            e->ctl.syn.phase -= 1.0f;
            rt = e->ctl.syn.phase / f;
            rs = (int)(32.0f * rt);
            if (e->ctl.syn.exc < LPC_PULSE_N) {
                e->ctl.syn.exc -= rs;
                d = (float)tw_lut_lpc_excitation_pulse[e->ctl.syn.exc] / 128.0f * e->ctl.syn.pulse_energy;
            }
            th += -d * tw_this_blep(rt), next += -d * tw_next_blep(rt);
            e->ctl.syn.exc = rs;
        }
        x[10] = tw_rand16() > 0 ? e->ctl.syn.noise_energy : -e->ctl.syn.noise_energy;
        if (e->ctl.syn.exc < LPC_PULSE_N) {
            next += (float)tw_lut_lpc_excitation_pulse[e->ctl.syn.exc] / 128.0f * e->ctl.syn.pulse_energy;
            e->ctl.syn.exc += 32;
        }
        x[10] += th;
        x[10] *= 1.5f;
        for (j = 9; j >= 0; j--)
            x[j] = x[j + 1] - k[j] * s[j];
        TW_CLAMP(x[0], -2.0f, 2.0f);
        for (j = 9; j >= 1; j--)
            s[j] = s[j - 1] + k[j - 1] * x[j - 1];
        s[0] = x[0];
        *exc++ = x[10];
        *out++ = x[0];
    }
    e->ctl.syn.next = next;
}

static void lpc_play(tw_speech_t *e, const tw_lpc_frame_t *f1, const tw_lpc_frame_t *f2, float b)
{
    float fq1 = f1->period == 0 ? e->ctl.syn.frequency : 1.0f / (float)f1->period;
    float fq2 = f2->period == 0 ? e->ctl.syn.frequency : 1.0f / (float)f2->period;
    float e1 = (float)f1->energy / 256.0f, e2 = (float)f2->energy / 256.0f, n1, n2, p1, p2;
    float *k = e->ctl.syn.k;
    e->ctl.syn.frequency = fq1 + (fq2 - fq1) * b;
    n1 = f1->period == 0 ? e1 : 0.0f, n2 = f2->period == 0 ? e2 : 0.0f;
    e->ctl.syn.noise_energy = n1 + (n2 - n1) * b;
    p1 = f1->period != 0 ? e1 : 0, p2 = f2->period != 0 ? e2 : 0;
    e->ctl.syn.pulse_energy = p1 + (p2 - p1) * b;
#define BL(i, a, c, sc) { float x = (float)(a) / (sc), y = (float)(c) / (sc); k[i] = x + (y - x) * b; }
    BL(0, f1->k0, f2->k0, 32768.0f) BL(1, f1->k1, f2->k1, 32768.0f) BL(2, f1->k2, f2->k2, 128.0f)
    BL(3, f1->k3, f2->k3, 128.0f) BL(4, f1->k4, f2->k4, 128.0f) BL(5, f1->k5, f2->k5, 128.0f)
    BL(6, f1->k6, f2->k6, 128.0f) BL(7, f1->k7, f2->k7, 128.0f) BL(8, f1->k8, f2->k8, 128.0f)
    BL(9, f1->k9, f2->k9, 128.0f)
#undef BL
}

static void lpc_play_at(tw_speech_t *e, const tw_lpc_frame_t *frames, float frame, int interpolate)
{
    int32_t i = (int32_t)frame;
    float f = interpolate ? frame - (float)i : 0.0f;
    lpc_play(e, &frames[i], &frames[i + 1], f);
}

/* ---------------------------------------------------------------- lpc_speech_synth_controller.cc */
static const uint8_t energy_lut[16] = {0x00, 0x02, 0x03, 0x04, 0x05, 0x07, 0x0a, 0x0f,
                                       0x14, 0x20, 0x29, 0x39, 0x51, 0x72, 0xa1, 0xff};
static const uint8_t period_lut[64] = {0,  16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30,
                                       31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 45, 47, 49,
                                       51, 53, 54, 57, 59, 61, 63, 66, 69, 71, 73, 77, 79, 81, 85, 87,
                                       92, 95, 99, 102, 106, 110, 115, 119, 123, 128, 133, 138, 143, 149, 154, 160};
static const int16_t k0_lut[32] = {-32064, -31872, -31808, -31680, -31552, -31424, -31232, -30848,
                                   -30592, -30336, -30016, -29696, -29376, -28928, -28480, -27968,
                                   -26368, -24256, -21632, -18368, -14528, -10048, -5184,  0,
                                   5184,   10048,  14528,  18368,  21632,  24256,  26368,  27968};
static const int16_t k1_lut[32] = {-20992, -19328, -17536, -15552, -13440, -11200, -8768, -6272,
                                   -3712,  -1088,  1536,   4160,   6720,   9216,   11584, 13824,
                                   15936,  17856,  19648,  21248,  22656,  24000,  25152, 26176,
                                   27072,  27840,  28544,  29120,  29632,  30080,  30464, 32384};
static const int8_t k2_lut[16] = {-110, -97, -83, -70, -56, -43, -29, -16, -2, 11, 25, 38, 52, 65, 79, 92};
static const int8_t k3_lut[16] = {-82, -68, -54, -40, -26, -12, 1, 15, 29, 43, 57, 71, 85, 99, 113, 126};
static const int8_t k4_lut[16] = {-82, -70, -59, -47, -35, -24, -12, -1, 11, 23, 34, 46, 57, 69, 81, 92};
static const int8_t k5_lut[16] = {-64, -53, -42, -31, -20, -9, 3, 14, 25, 36, 47, 58, 69, 80, 91, 102};
static const int8_t k6_lut[16] = {-77, -65, -53, -41, -29, -17, -5, 7, 19, 31, 43, 55, 67, 79, 90, 102};
static const int8_t k7_lut[8] = {-64, -40, -16, 7, 31, 55, 79, 102};
static const int8_t k8_lut[8] = {-64, -44, -24, -4, 16, 37, 57, 77};
static const int8_t k9_lut[8] = {-51, -33, -15, 4, 22, 32, 59, 77};

typedef struct { const uint8_t *p; int avail; uint16_t bits; } tw_bits_t;

static uint8_t bs_rev(uint8_t b)
{
    b = (uint8_t)((b >> 4) | (b << 4));
    b = (uint8_t)(((b & 0xcc) >> 2) | ((b & 0x33) << 2));
    return (uint8_t)(((b & 0xaa) >> 1) | ((b & 0x55) << 1));
}

static uint8_t bs_get(tw_bits_t *s, int nb)
{
    int shift = nb;
    uint8_t r;
    if (nb > s->avail) {
        s->bits = (uint16_t)(s->bits << s->avail);
        shift -= s->avail;
        s->bits |= bs_rev(*s->p++);
        s->avail += 8;
    }
    s->bits = (uint16_t)(s->bits << shift);
    r = (uint8_t)(s->bits >> 8);
    s->bits &= 0xff;
    s->avail -= nb;
    return r;
}

static size_t load_word(tw_speech_t *e, const uint8_t *data)
{
    tw_bits_t s = {data, 0, 0};
    tw_lpc_frame_t fr = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    for (;;) {
        int energy = bs_get(&s, 4);
        if (energy == 0)
            fr.energy = 0;
        else if (energy == 0xf) {
            while (s.avail)
                bs_get(&s, 1);
            break;
        } else {
            int repeat;
            fr.energy = energy_lut[energy];
            repeat = bs_get(&s, 1);
            fr.period = period_lut[bs_get(&s, 6)];
            if (!repeat) {
                fr.k0 = k0_lut[bs_get(&s, 5)];
                fr.k1 = k1_lut[bs_get(&s, 5)];
                fr.k2 = k2_lut[bs_get(&s, 4)];
                fr.k3 = k3_lut[bs_get(&s, 4)];
                if (fr.period) {
                    fr.k4 = k4_lut[bs_get(&s, 4)];
                    fr.k5 = k5_lut[bs_get(&s, 4)];
                    fr.k6 = k6_lut[bs_get(&s, 4)];
                    fr.k7 = k7_lut[bs_get(&s, 3)];
                    fr.k8 = k8_lut[bs_get(&s, 3)];
                    fr.k9 = k9_lut[bs_get(&s, 3)];
                }
            }
        }
        if (e->num_frames < TW_LPC_MAXFRAMES)
            e->frames[e->num_frames++] = fr;
    }
    return (size_t)(s.p - data);
}

static int bank_load(tw_speech_t *e, int bank)
{
    const uint8_t *data;
    size_t size;
    if (bank == e->loaded_bank || bank >= 5)
        return 0;
    e->num_frames = e->num_words = 0;
    data = tw_word_bank[bank], size = tw_word_bank_size[bank];
    while (size && e->num_words < 31) {
        size_t used;
        e->bounds[e->num_words] = e->num_frames;
        used = load_word(e, data);
        data += used, size -= used;
        ++e->num_words;
    }
    e->bounds[e->num_words] = e->num_frames;
    e->loaded_bank = bank;
    return 1;
}

static void ctl_render(tw_speech_t *e, int free_running, int trigger, int bank, float frequency, float prosody,
                       float speed, float address, float shift, float gain, float *exc, float *out, size_t n)
{
    const float rr = tw_semi((shift - 0.5f) * 36.0f), rate = rr / 6.0f;
    const float pitch_shift = frequency / (rr * 100.0f / TW_SR);
    const float ts = tw_semi(-speed * 24.0f + (shift < 0.4f ? (shift - 0.4f) * -45.0f
                                                            : (shift > 0.6f ? (shift - 0.6f) * -45.0f : 0.0f)));
    const tw_lpc_frame_t *frames;
    int num_frames;
    tw_pi_t gm;
    if (bank != -1 && bank_load(e, bank))
        e->ctl.frame = e->ctl.last_frame = -1;
    num_frames = bank == -1 ? 5 : e->num_frames;
    frames = bank == -1 ? tw_lpc_phonemes : e->frames;
    if (trigger) {
        if (bank == -1) {
            int r = (int)((address + 3.0f * shift + 7.0f * frequency) * 8.0f);
            e->ctl.frame = r % 10 + 5;
            e->ctl.last_frame = e->ctl.frame + 1;
        } else if (e->num_words == 0)
            e->ctl.frame = e->ctl.last_frame = -1;
        else {
            int w = (int)(address * (float)e->num_words);
            if (w >= e->num_words)
                w = e->num_words - 1;
            e->ctl.frame = e->bounds[w], e->ctl.last_frame = e->bounds[w + 1] - 1;
        }
        e->ctl.remaining = 0;
    }
    if (e->ctl.frame == -1 && e->ctl.remaining == 0)
        lpc_play_at(e, frames, address * ((float)num_frames - 1.0001f), 1);
    else {
        if (e->ctl.remaining == 0) {
            lpc_play_at(e, frames, (float)e->ctl.frame, 0);
            e->ctl.remaining = (uint32_t)(TW_SR / 40.0f * ts);
            ++e->ctl.frame;
            if (e->ctl.frame >= e->ctl.last_frame)
                e->ctl.frame = (bank == -1 || free_running) ? -1 : e->ctl.last_frame;
        }
        e->ctl.remaining -= e->ctl.remaining < n ? e->ctl.remaining : (uint32_t)n;
    }
    pi_init(&gm, &e->ctl.gain, gain, n);
    while (n--) {
        float th0 = e->ctl.next[0], th1 = e->ctl.next[1], g;
        e->ctl.next[0] = e->ctl.next[1] = 0.0f;
        e->ctl.clock_phase += rate;
        if (e->ctl.clock_phase >= 1.0f) {
            float rt, ns[2], d0, d1;
            e->ctl.clock_phase -= 1.0f;
            rt = e->ctl.clock_phase / rate;
            lpc_render(e, prosody, pitch_shift, &ns[0], &ns[1], 1);
            d0 = ns[0] - e->ctl.sample[0], d1 = ns[1] - e->ctl.sample[1];
            th0 += d0 * tw_this_blep(rt), e->ctl.next[0] += d0 * tw_next_blep(rt);
            th1 += d1 * tw_this_blep(rt), e->ctl.next[1] += d1 * tw_next_blep(rt);
            e->ctl.sample[0] = ns[0], e->ctl.sample[1] = ns[1];
        }
        e->ctl.next[0] += e->ctl.sample[0];
        e->ctl.next[1] += e->ctl.sample[1];
        g = pi_next(&gm);
        *exc++ = th0 * g;
        *out++ = th1 * g;
    }
    pi_end(&gm);
}

/* ---------------------------------------------------------------- speech_engine.cc */
void tw_speech_reset(tw_speech_t *e)
{
    int i;
    e->loaded_bank = -1, e->num_frames = e->num_words = 0;
    for (i = 0; i < 32; i++)
        e->bounds[i] = 0;
}

void tw_speech_init(tw_speech_t *e)
{
    int i;
    sam_init(e);
    naive_init(e);
    tw_speech_reset(e);
    e->ctl.clock_phase = 0.0f, e->ctl.frame = e->ctl.last_frame = -1, e->ctl.remaining = 0;
    e->ctl.sample[0] = e->ctl.sample[1] = e->ctl.next[0] = e->ctl.next[1] = e->ctl.gain = 0.0f;
    e->ctl.syn.phase = 0.0f, e->ctl.syn.frequency = 0.0125f, e->ctl.syn.noise_energy = e->ctl.syn.pulse_energy = 0.0f;
    e->ctl.syn.next = 0.0f, e->ctl.syn.exc = 0;
    for (i = 0; i < 10; i++)
        e->ctl.syn.k[i] = 0.0f;
    for (i = 0; i < 11; i++)
        e->ctl.syn.s[i] = 0.0f;
    e->bank_q.q = 0;
    e->prosody = 0.0f, e->speed = 1.0f;
}

void tw_speech_render(tw_speech_t *e, const tw_par_t *p, float *out, float *aux, size_t n, int *enveloped)
{
    const float f0 = tw_note_freq(p->note), group = p->harmonics * 6.0f;
    if (group <= 2.0f) {
        float blend = group;
        size_t i;
        *enveloped = 0;
        if (group <= 1.0f)
            naive_render(e, p->trigger == TW_TRIG_RISING, f0, p->morph, p->timbre, aux, out, n);
        else {
            ctl_render(e, p->trigger & TW_TRIG_UNPATCHED, p->trigger & TW_TRIG_RISING, -1, f0, 0.0f, 0.0f, p->morph,
                       p->timbre, 1.0f, aux, out, n);
            blend = 2.0f - blend;
        }
        sam_render(e, p->trigger == TW_TRIG_RISING, f0, p->morph, p->timbre, e->temp[0], e->temp[1], n);
        blend *= blend * (3.0f - 2.0f * blend);
        blend *= blend * (3.0f - 2.0f * blend);
        for (i = 0; i < n; i++) {
            aux[i] += (e->temp[0][i] - aux[i]) * blend;
            out[i] += (e->temp[1][i] - out[i]) * blend;
        }
    } else {
        const int bank = hq_proc(&e->bank_q, 0, (group - 2.0f) * 0.275f, 5 + 1, 0.25f) - 1;
        const int replay = bank >= 0 && !(p->trigger & TW_TRIG_UNPATCHED);
        *enveloped = replay;
        ctl_render(e, p->trigger & TW_TRIG_UNPATCHED, p->trigger & TW_TRIG_RISING, bank, f0, e->prosody, e->speed,
                   p->morph, p->timbre, replay ? p->accent : 1.0f, aux, out, n);
    }
}
