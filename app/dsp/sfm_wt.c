/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's wavetables (sfm_patch.h, "wavetables"): a patch's tables as int16 at 1/16384 (Surge's own int16 scale,
 * i152float_block), frame after frame, then their mipmaps, level after level. From Surge XT's Wavetable.cpp
 * (BuildWT, MipMapWT and its half-band filter). Surge XT is Copyright 2018-2024 its authors (and 2004-2018 Claes
 * Johanson, Vember Audio), GPL-3.0-or-later.
 * SurgeFM shrinks a table too big for the FM-1 (sfm_wt_fit): halved in length with the mipmaps' filter down to 256
 * samples a frame, every other frame left out down to 8 (not a sample's), then 128 samples, then fewer frames, then
 * shorter still. */
#include "sfm_patch.h"

/* Surge's hrfilter: the half-band filter a mipmap level is made with, from the level above */
static const float HR[63] = {
    -9.637663112e-008f, -2.216513622e-006f, -1.200509132e-006f, 1.79627641e-005f,  1.773084477e-005f,
    -5.898886593e-005f, -8.980041457e-005f, 0.0001233910152f,   0.0002964516752f,  -0.0001573183545f,
    -0.0007465034723f,  1.204636671e-018f,  0.001525280299f,    0.0006605535164f,  -0.002588451374f,
    -0.002282966627f,   0.003618633142f,    0.005384810269f,    -0.003885820275f,  -0.01036664937f,
    0.002154163085f,    0.0172905419f,      0.003383208299f,    -0.02569983155f,   -0.01536878385f,
    0.03457865119f,     0.0387589559f,      -0.04251147807f,    -0.0895993337f,    0.04802387953f,
    0.3125254214f,      0.4499996006f,      0.3125254214f,      0.04802387953f,    -0.0895993337f,
    -0.04251147807f,    0.0387589559f,      0.03457865119f,     -0.01536878385f,   -0.02569983155f,
    0.003383208299f,    0.0172905419f,      0.002154163085f,    -0.01036664937f,   -0.003885820275f,
    0.005384810269f,    0.003618633142f,    -0.002282966627f,   -0.002588451374f,  0.0006605535164f,
    0.001525280299f,    1.204636671e-018f,  -0.0007465034723f,  -0.0001573183545f, 0.0002964516752f,
    0.0001233910152f,   -8.980041457e-005f, -5.898886593e-005f, 1.773084477e-005f, 1.79627641e-005f,
    -1.200509132e-006f, -2.216513622e-006f, -9.637663112e-008f};

int sfm_wt_levels(int size)
{
    int l = 1;
    while ((1 << l) < size && l < SFM_WT_LEVELS)
        l++;
    return l;
}

uint32_t sfm_wt_level_at(int size, int frames, int l)
{
    return (uint32_t)frames * (uint32_t)(2 * size - 2 * (size >> l));
}

uint32_t sfm_wt_words(int size, int frames)
{
    return sfm_wt_level_at(size, frames, sfm_wt_levels(size));
}

static int16_t sat16(float v)
{
    v = v < 0.0f ? v - 0.5f : v + 0.5f;
    return (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int)v);
}

/* level l from level l - 1 (psize samples a frame): MipMapWT. A sample's frames run on into each other. */
static void halve(const int16_t *src, int16_t *dst, int psize, int frames, int sample)
{
    int s, i, a, lsize = psize >> 1;
    for (s = 0; s < frames; s++)
        for (i = 0; i < lsize; i++) {
            float acc = 0.0f;
            for (a = 0; a < 63; a++) {
                int si = (i << 1) + a - 31, st = s;
                if (sample) {
                    st = s + si / psize;    /* (C's division, as Surge's: toward zero) */
                    if (st < 0)
                        st = 0;
                    if (st >= frames)
                        continue;
                }
                acc += HR[a] * (float)src[st * psize + (si & (psize - 1))];
            }
            dst[s * lsize + i] = sat16(acc);
        }
}

void sfm_wt_mips(int16_t *t, int size, int frames, int flags)
{
    int l, n = sfm_wt_levels(size);
    for (l = 1; l < n; l++)
        halve(t + sfm_wt_level_at(size, frames, l - 1), t + sfm_wt_level_at(size, frames, l), size >> (l - 1), frames,
              flags & WTF_SAMPLE);
}

static void fit_halve(int16_t *t, int *size, int frames, int flags)   /* the second level, moved up */
{
    int16_t *d = t + (uint32_t)*size * (uint32_t)frames;
    int i;
    halve(t, d, *size, frames, flags & WTF_SAMPLE);
    *size >>= 1;
    for (i = 0; i < *size * frames; i++)
        t[i] = d[i];
}

static void fit_thin(int16_t *t, int size, int *frames)   /* every other frame */
{
    int i, f, nf = (*frames + 1) >> 1;
    for (f = 1; f < nf; f++)
        for (i = 0; i < size; i++)
            t[f * size + i] = t[2 * f * size + i];
    *frames = nf;
}

uint32_t sfm_wt_fit(int16_t *t, int *size, int *frames, int flags, uint32_t max0)
{
    int smp = flags & WTF_SAMPLE;
#define BIG ((uint32_t)*size * (uint32_t)*frames > max0)
    /* 256 samples a frame, 8 frames; then 128 samples; then fewer frames; then shorter (a sample's frames: kept) */
    while (BIG && *size > 256)
        fit_halve(t, size, *frames, flags);
    while (BIG && !smp && *frames > 8)
        fit_thin(t, *size, frames);
    while (BIG && *size > 128)
        fit_halve(t, size, *frames, flags);
    while (BIG && !smp && *frames > 2)
        fit_thin(t, *size, frames);
    while (BIG && *size > 64)
        fit_halve(t, size, *frames, flags);
    return BIG ? 0u : (uint32_t)*size * (uint32_t)*frames;
#undef BIG
}

uint32_t sfm_wt_crc(const int16_t *t, uint32_t words)
{
    uint32_t c = 0xFFFFFFFFu, i;
    int k;
    for (i = 0; i < words * 2u; i++) {
        c ^= (uint32_t)((const uint8_t *)t)[i];
        for (k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c ? ~c : 1u;                /* (never 0: 0 is "no table") */
}
