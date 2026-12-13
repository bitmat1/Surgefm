/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The engine's parts, shared between its units (sfm_osc.c, sfm_filter.c, sfm_mod.c, sfm.c): the per-voice state of
 * Surge XT's oscillators, filters, envelopes and LFOs, ported to scalar float C. Surge XT is Copyright 2018-2024 its
 * authors (and 2004-2018 Claes Johanson, Vember Audio), GPL-3.0-or-later. */
#pragma once
#include <stdint.h>
#include "fmath.h"
#include "sfm_patch.h"

#define SFM_SR 44100.0f
#define SFM_SR_INV (1.0f / 44100.0f)
#define BLK 32                          /* Surge's BLOCK_SIZE: modulation, envelopes and coefficients per 32 frames */
#define BLK_INV (1.0f / 32.0f)
#define SFM_UNI 4                       /* unison voices an oscillator plays at most (Surge: 16) */

/* ---------------------------------------------------------------- Surge's small conversions (SurgeStorage) */
static inline float db_to_linear(float db) { return f_exp2(db * 0.16609640474f); }        /* 10^(dB/20) */
static inline float amp_to_linear(float x) { x = x < 0.0f ? 0.0f : x; return x * x * x; }
static inline float note_to_pitch(float n) { return f_exp2(n * (1.0f / 12.0f)); }          /* 2^(n/12) */
/* Surge's envelope_rate_linear_nowrap: phase per block for a time of 2^x seconds */
/* cos(2 pi t) as 1 - 2 sin^2(pi t): exact near t = 0, where f_cos_turn's 2e-6 would put a low filter's poles outside the
 * unit circle (a low cut at 20 Hz needs 1 - cos to 3e-6) */
static inline float cos_turn_lo(float t)
{
    float h = f_sin_turn(0.5f * t);
    return 1.0f - 2.0f * h * h;
}
static inline float env_rate(float x) { return (float)BLK * SFM_SR_INV * f_exp2(-x); }
static inline float megapan_l(float p) { p = f_clamp(p, -1.0f, 1.0f); return 1.0f - 0.75f * p - 0.25f * p * p; }
static inline float megapan_r(float p) { p = f_clamp(p, -1.0f, 1.0f); return 1.0f + 0.75f * p - 0.25f * p * p; }
static inline float softclip(float x)  /* sst basic-blocks softclip_ps: a cubic to +-1.5 */
{
    x = f_clamp(x, -1.5f, 1.5f);
    return x - (4.0f / 27.0f) * x * x * x;
}
static inline float softclip8(float x)
{
    x = f_clamp(x, -8.0f, 8.0f);
    return x - (4.0f / (27.0f * 64.0f)) * x * x * x;
}
/* a parameter's extended value (Parameter::get_extended), for the types that need it */
static inline float ext(float v, int on, float mul) { return on ? v * mul : v; }

/* the engine's random numbers (audio interrupt only) */
uint32_t sfm_rand(void);
static inline float rand01(void) { return (float)(sfm_rand() >> 8) * (1.0f / 16777216.0f); }
static inline float rand11(void) { return rand01() * 2.0f - 1.0f; }

/* ---------------------------------------------------------------- oscillators (sfm_osc.c) */
typedef struct {
    float ph, sync_ph;                  /* the waveform's phase, the sync leader's (in periods) */
    float prevL, prevR;                 /* the last sample, for the polyBLEP's correction of it */
    float drift;                        /* DriftLFO's filtered noise */
    float last, last2;                  /* feedback / correlation memory */
    float tf;                           /* Modern: the sync turnover's crossfade */
    int seg;
} sfm_uni_t;

typedef struct {
    int type, n;                        /* OT_*, unison voices */
    float ph_rm1, ph_rm2, ph_am;        /* FM2/FM3 operators (radians) */
    float om_prev;                      /* the carrier's last omega (ramped across a block as Surge does) */
    float hpz[2][2], lpz[2][2];         /* the Sine oscillator's low and high cut (biquad states, L/R) */
    float pw, pw2;                      /* Classic: the widths latched at a cycle's start */
    sfm_uni_t u[SFM_UNI];
} sfm_osc_t;

/* what an oscillator reads: its 13 parameters (O_*) after modulation, their flags and deform types */
typedef struct {
    const float *p;
    const uint8_t *fl;
    const uint16_t *dt;
} sfm_oscp_t;

void osc_start(sfm_osc_t *o, sfm_oscp_t q, float pitch);
/* BLK samples into L (and R when stereo). fm: the modulating signal (0 for none) at depth (Surge's linear depth) */
void osc_run(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm, float fmdepth,
             float *L, float *R);
int osc_played_type(int surge_type);   /* the type SurgeFM plays for a Surge type */

/* ---------------------------------------------------------------- filters (sfm_filter.c) */
#define COMB_N 1024                     /* Surge's MAX_FB_COMB at 2x oversampling is 2048: the same time at 1x */
typedef struct {
    int unit;                           /* FU_* */
    int sub;
    int first;
    float C[8], dC[8], tC[8], R[5];
    float *db;                          /* a comb's delay line (COMB_N + 16 floats, in the pool) */
    int wp;
} sfm_filt_t;

enum { FU_NONE, FU_SVF_LP12, FU_SVF_LP24, FU_SVF_HP12, FU_SVF_HP24, FU_SVF_BP12, FU_SVF_BP24, FU_CFC12, FU_CFC24,
       FU_B12, FU_B24, FU_MOOG, FU_COMB, FU_SNH };

/* a filter's coefficients for this block: Surge type and subtype, cutoff (semitones from A440), resonance */
void filt_set(sfm_filt_t *f, int type, int sub, float cutoff, float reso);
void filt_reset(sfm_filt_t *f);
float filt_tick(sfm_filt_t *f, float in);
int filt_played_type(int surge_type);  /* the type SurgeFM plays for a Surge type */

/* the waveshaper: Surge's five classic shapes */
float ws_tick(int type, float x, float drive);

/* ---------------------------------------------------------------- effects (sfm_fx.c) */
void fx_arena(void *base, uint32_t bytes);
int fx_layout(int force, uint32_t comb_bytes, void **comb);
int fx_any(void);
void fx_block(float sc[2][2][BLK], const float *send_a, const float *send_b, float *L, float *R);
void ws_init(void);

/* ---------------------------------------------------------------- modulators (sfm_mod.c) */
typedef struct {
    int state, idle;
    float phase, output, scalestage;
    float v_c1, v_c1d, discharge;       /* analog mode */
} sfm_env_t;

typedef struct {
    float phase, env_phase, env_val, env_release_start, ratemult;
    int env_state, step, shuffle_id;
    float iout, hist[4], noise1, noise2;
    float out[3];                       /* Surge's three outputs: shaped, raw, envelope */
} sfm_lfo_t;

/* lc: the envelope's 8 parameters (E_*) after modulation; fl their flags */
void env_attack(sfm_env_t *e, const float *lc);
void env_release(sfm_env_t *e);
void env_run(sfm_env_t *e, const float *lc, const uint8_t *fl, const uint16_t *dt);
static inline int env_idle(const sfm_env_t *e) { return e->state == 0 && e->idle > 0; }

/* lc: the LFO's 13 parameters (L_*) after modulation; seq its step sequence */
void lfo_attack(sfm_lfo_t *l, const float *lc, const uint8_t *fl, const uint16_t *dt, const sfm_seq_t *seq);
void lfo_release(sfm_lfo_t *l, const float *lc, const uint8_t *fl);
void lfo_run(sfm_lfo_t *l, const float *lc, const uint8_t *fl, const uint16_t *dt, const sfm_seq_t *seq);
float correlated_noise(float *last, float *last2, float corr);
