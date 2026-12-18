// SPDX-License-Identifier: GPL-3.0-or-later
// The reference for twist_test.c: Plaits' own voice (Surge's copy, libs/eurorack), driven as TwistOscillator.cpp does.
#include <stdint.h>
#include <string.h>
#include "plaits/dsp/voice.h"
#include "stmlib/utils/random.h"

static char buffer[65536];
static plaits::Voice voice;
static plaits::Patch patch;
static plaits::Modulations mod;

extern "C" void ref_init(void)
{
    stmlib::BufferAllocator alloc(buffer, sizeof buffer);
    voice.Init(&alloc);
    memset(&patch, 0, sizeof patch);
    memset(&mod, 0, sizeof mod);
}

extern "C" void ref_seed(uint32_t s) { stmlib::Random::Seed(s); }

extern "C" void ref_render(int engine, float note, float h, float t, float m, float dec, float col, int lpg, int gate,
                           float fm_note, float fm_amount, int16_t *out, int16_t *aux, int n)
{
    plaits::Voice::Frame f[24];
    patch.engine = engine, patch.note = note, patch.harmonics = h, patch.timbre = t, patch.morph = m;
    patch.decay = dec, patch.lpg_colour = col;
    patch.frequency_modulation_amount = fm_amount;
    mod.frequency_patched = fm_amount != 0.0f;
    mod.frequency = fm_note;
    if (lpg)
        mod.trigger = gate ? 1.0f : 0.0f, mod.trigger_patched = true;
    voice.Render(patch, mod, f, (size_t)n);
    for (int i = 0; i < n; i++)
        out[i] = f[i].out, aux[i] = f[i].aux;
}
