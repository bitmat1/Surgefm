/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Plaits' speech engine (plaits/dsp/speech/, engine/speech_engine.cc) in C: its naive formant, SAM and LPC10 synths.
 * Plaits: Copyright 2016-2021 Emilie Gillet, MIT licence (its notice: sfm_tw_osc.c). */
#ifndef SFM_TW_SPEECH_H
#define SFM_TW_SPEECH_H
#include "sfm_twist.h"

typedef struct { uint8_t energy, period; int16_t k0, k1; int8_t k2, k3, k4, k5, k6, k7, k8, k9; } tw_lpc_frame_t;
extern const tw_lpc_frame_t tw_lpc_phonemes[15];
extern const uint8_t *const tw_word_bank[5];
extern const uint16_t tw_word_bank_size[5];

#define TW_LPC_MAXFRAMES 1024
typedef struct {
    tw_hq_t bank_q;
    struct { tw_osc_t pulse; float frequency; uint32_t click; tw_svf_t filter[5], color; } naive;
    struct { float phase, frequency, pulse_next, pulse_lp; uint32_t fph[3], consonant_samples; float consonant_index; } sam;
    struct {
        float clock_phase, sample[2], next[2], gain;
        struct { float phase, frequency, noise_energy, pulse_energy, next; int exc; float k[10], s[11]; } syn;
        int frame, last_frame;
        uint32_t remaining;
    } ctl;
    int loaded_bank, num_frames, num_words, bounds[32];
    float temp[2][TW_MAXBLK], prosody, speed;
    tw_lpc_frame_t frames[TW_LPC_MAXFRAMES];     /* (last: the word bank, 14 KB) */
} tw_speech_t;
void tw_speech_init(tw_speech_t *e);
void tw_speech_reset(tw_speech_t *e);
void tw_speech_render(tw_speech_t *e, const tw_par_t *p, float *out, float *aux, size_t n, int *enveloped);

#endif
