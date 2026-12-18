/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Twist's voice and Surge's wrapper (sfm_tw_voice.c): what sfm_osc.c calls. */
#ifndef SFM_TW_VOICE_H
#define SFM_TW_VOICE_H
#include "sfm_twist.h"
#include "sfm_tw_speech.h"

/* ---------------------------------------------------------------- the voice (plaits/dsp/voice.cc) and Surge's wrapper
 * (TwistOscillator.cpp): one engine's state at a time (Plaits keeps all 16, sharing their buffers); in the arena */
#define TW_RS 128                        /* the 48 kHz samples the resampler keeps (a power of 2) */
typedef struct { float v, target; int first; } tw_lag_t;
typedef struct tw_state {
    union {
        tw_va_t va; tw_ws_t ws; tw_fm_t fm; tw_grain_t grain; tw_add_t add; tw_wt_t wt; tw_chord_t chord;
        tw_speech_t speech; tw_swarm_t swarm; tw_noise_t noise; tw_particle_t particle; tw_string_t string;
        tw_modal_t modal; tw_bd_t bd; tw_sd_t sd; tw_hihat_t hihat;
    } e;
    int engine, trig_state, fresh;
    float prev_note, decay_env;
    float vactrol, lpg_gain, lpg_freq, lpg_bleed;
    int ramp_up;
    float peak[2], lpg_prev[2];          /* the post processors: [out, aux] */
    tw_svf_t lpg_f[2];
    float out[TW_MAXBLK], aux[TW_MAXBLK];
    float in[2][TW_RS * 2];             /* the Lanczos resampler (sst-basic-blocks LanczosResampler.h) */
    float phase_i, phase_o;
    int wp;
    float fmbuf[TW_RS], fm_prev, fm_ph; /* the FM source at 48 kHz */
    int fm_wp, fm_rp;
    tw_lag_t harm, timb, morph, col, dec, auxmix;
} tw_state_t;

/* Surge's parameters, as Twist reads them */
typedef struct {
    int engine, lpg_on, stereo_aux, fm, gate;
    float note, harmonics, timbre, morph, aux_mix, lpg_col, lpg_dec, fm_depth;
} tw_in_t;
void tw_start(tw_state_t *s, const tw_in_t *in, int retrig, float rnd);
void tw_block(tw_state_t *s, const tw_in_t *in, const float *fm, float *L, float *R, int n);
extern const float tw_lanczos[65][8];

#endif
