/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The engine's parts, shared between its units (sfm_osc.c, sfm_filter.c, sfm_mod.c, sfm.c): the per-voice state of
 * Surge XT's oscillators, filters, envelopes and LFOs, ported to scalar float C. Surge XT is Copyright 2018-2024 its
 * authors (and 2004-2018 Claes Johanson, Vember Audio), GPL-3.0-or-later. */
#pragma once
#include <stdint.h>
#include "fmath.h"
#include "sfm_patch.h"

/* The render's hot code runs from RAM on the FM-1 (SFM_DEVICE: fm1.toml o2_cflags), out of the XIP cache's way: in
 * fm1-base's section .c1_text, which either core may run (base docs/SECOND-CORE.md). Code there reaches flash code
 * only through a pointer (SFM_FAR: a direct call does not reach), and flash code reaches it so too. Its helpers are
 * always inline (F_AI, and fmath's larger ones with F_ALL_INLINE). The host: plain calls. */
#if SFM_DEVICE && !defined(PLAT_HOST)
#define SFM_HOT __attribute__((section(".c1_text")))
F_AI __attribute__((always_inline)) void *sfm_far_ptr(void *fn)
{
    void *volatile held = fn;           /* read back from memory: the compiler no longer knows the target */
    return held;
}
#define SFM_FAR(fn) ((__typeof__(&(fn)))sfm_far_ptr((void *)&(fn)))
#define SFM_POOL __attribute__((section(".pool")))   /* fm1-base's RAM pool (plat.h PLAT_POOL): not zeroed */
#else
#define SFM_POOL
#define SFM_HOT
#define SFM_FAR(fn) (&(fn))
#endif
/* once a load, an edit or a note: built for size (flash is short) */
#ifdef __clang__
#define SFM_COLD __attribute__((noinline, minsize))
#else
#define SFM_COLD __attribute__((noinline))
#endif

#define SFM_SR 44100.0f
#define SFM_SR_INV (1.0f / 44100.0f)
#define BLK 32                          /* Surge's BLOCK_SIZE: modulation, envelopes and coefficients per 32 frames */
#define BLK_INV (1.0f / 32.0f)
#define SFM_UNI 4                       /* unison voices an oscillator plays at most (Surge: 16) */

/* Surge's temposyncratio (SurgeStorage: the tempo / 120) and its inverse, set by sfm_render each call from the tempo
 * it plays at (sfm_tempo: the arpeggiator's TEMPO, or the MIDI clock's). A parameter saved with temposync=1 (PF_TSYNC)
 * is a rate multiplied by the ratio, or a time by its inverse, where Surge does so */
extern float sfm_tsr, sfm_tsr_inv;
F_AI float ts_rate(uint8_t fl) { return (fl & PF_TSYNC) ? sfm_tsr : 1.0f; }
F_AI float ts_time(uint8_t fl) { return (fl & PF_TSYNC) ? sfm_tsr_inv : 1.0f; }

/* ---------------------------------------------------------------- Surge's small conversions (SurgeStorage) */
F_AI float db_to_linear(float db) { return f_exp2(db * 0.16609640474f); }        /* 10^(dB/20) */
F_AI float amp_to_linear(float x) { x = x < 0.0f ? 0.0f : x; return x * x * x; }
F_AI float note_to_pitch(float n) { return f_exp2(n * (1.0f / 12.0f)); }          /* 2^(n/12) */
/* Surge's envelope_rate_linear_nowrap: phase per block for a time of 2^x seconds */
/* cos(2 pi t) as 1 - 2 sin^2(pi t): exact near t = 0, where f_cos_turn's 2e-6 would put a low filter's poles outside the
 * unit circle (a low cut at 20 Hz needs 1 - cos to 3e-6) */
F_AI float cos_turn_lo(float t)
{
    float h = f_sin_turn(0.5f * t);
    return 1.0f - 2.0f * h * h;
}
F_AI float env_rate(float x) { return (float)BLK * SFM_SR_INV * f_exp2(-x); }
F_AI float megapan_l(float p) { p = f_clamp(p, -1.0f, 1.0f); return 1.0f - 0.75f * p - 0.25f * p * p; }
F_AI float megapan_r(float p) { p = f_clamp(p, -1.0f, 1.0f); return 1.0f + 0.75f * p - 0.25f * p * p; }
F_AI float softclip(float x)  /* sst basic-blocks softclip_ps: a cubic to +-1.5 */
{
    x = f_clamp(x, -1.5f, 1.5f);
    return x - (4.0f / 27.0f) * x * x * x;
}
F_AI float softclip8(float x)
{
    x = f_clamp(x, -8.0f, 8.0f);
    return x - (4.0f / (27.0f * 64.0f)) * x * x * x;
}
/* a parameter's extended value (Parameter::get_extended), for the types that need it */
F_AI float ext(float v, int on, float mul) { return on ? v * mul : v; }

/* the engine's random numbers (audio interrupt only) */
extern uint32_t sfm_rng;               /* (both cores step it: a race only makes noise noisier) */
F_AI uint32_t sfm_rand(void)
{
    uint32_t r = sfm_rng;
    r ^= r << 13;
    r ^= r >> 17;
    r ^= r << 5;
    sfm_rng = r;
    return r;
}
F_AI float rand01(void) { return (float)(sfm_rand() >> 8) * (1.0f / 16777216.0f); }
F_AI float rand11(void) { return rand01() * 2.0f - 1.0f; }

/* ---------------------------------------------------------------- oscillators (sfm_osc.c) */
typedef struct {
    float ph, sync_ph;                  /* the waveform's phase, the sync leader's (in periods) */
    float prevL, prevR;                 /* the last sample, for the polyBLEP's correction of it */
    float drift;                        /* DriftLFO's filtered noise */
    union {
        struct {
            float last, last2;          /* feedback / correlation memory */
        };
        struct {                        /* Alias: its noise's 8-bit xorshift (AliasOscillator.h UInt8RNG) */
            uint8_t rx, ry, rz, ra, rc;
        };
        struct {                        /* Window: the grain's formant ratio (16.16), a sample's frame, its plays
                                           left (WIN_LOOP_INF: looped), done */
            uint32_t wfm;
            int16_t wframe;
            int8_t wloop;
            uint8_t wdone;
        };
    };
    union {
        float tf;                       /* Modern: the sync turnover's crossfade */
        struct {                        /* Window: the grain's two frames (Window.Table) */
            uint16_t wt0, wt1;
        };
    };
    union {
        int seg;
        uint32_t aph;                   /* Alias: its phase, a whole turn in 2^32; Window: the grain's (16.16 of the
                                           window's 1024 samples) */
    };
} sfm_uni_t;

typedef struct {
    int type, n;                        /* OT_*, unison voices */
    /* Each type's own state, one at a time (osc_start sets the type's; a type changed under a voice restarts its
     * oscillator, sfm.c). The new oscillators' state goes here too (PLAN.md S2): small state in the union, lines
     * and tables in the arena. */
    union {
        struct {                        /* Classic: the widths latched at a cycle's start */
            float pw, pw2;
        };
        struct {                        /* FM2, FM3: the operators (radians); the carrier's last omega (ramped */
            float ph_rm1, ph_rm2, ph_am, om_prev;   /* across a block as Surge does) */
        };
        /* Wavetable: the lagged morph, skews and saturation; the frame position (last block's, this one's); the skew
         * and formant a cycle started with; the integrator's leak. Each unison voice: ph the cycles to its next step,
         * seg the table's sample, last its level, sync_ph its frame, tf a sample's plays left, prevR its mipmap level */
        struct {
            float w_shape, w_vskew, w_hskew, w_clip, w_ipol, w_lipol, w_skew, w_form, w_hpf;
            int w_first;
        };
        struct {                        /* Window: the lagged morph; its low and high cuts' states [channel][2] */
            float n_morph, n_hp[2][2], n_lp[2][2];
        };
    };
    sfm_uni_t u[SFM_UNI];
} sfm_osc_t;

/* a wavetable as the render plays it (built by sfm_poll): level 0, then its mipmaps (sfm_wt_level_at) */
typedef struct {
    const int16_t *t;                   /* 0: no table (a saw stands in) */
    int size, frames, flags, levels;
} sfm_wtr_t;
const sfm_wtr_t *sfm_wt(int sc, int o);   /* scene sc's oscillator o's, as the render plays it (sfm.c) */

/* String (StringOscillator.cpp): a voice's two strings, in the arena (sfm.c arena_layout), one for each oscillator
 * that plays String. Its lines are int16 at 1/16384 (Surge: 16,384 floats at 2x), 2,048 samples at 1x: down to
 * 21.6 Hz. Its lags are Surge's (a value and its target). */
#define STR_LINE 2048
typedef struct {
    int16_t line[2][STR_LINE];
    float tap[2][2], t2l[2], fb[2][2], tone[2], ex[2], fmd[2];   /* lags: [0] the value, [1] its target */
    float lp[2][2], hp[2][2], nlp[2][2];   /* the loop's low and high pass, the pink noise's low pass: [string][z] */
    float dust[2][BLK];                 /* the constant exciter's block (str_block) */
    float tapk[2][BLK];                 /* the lines' lengths in the block, a sample each (str_block) */
    float ph[2];                        /* the exciter's phases */
    float xph[2], xr[2], xd0, xpitch, xtone, pz[2][2];   /* the burst before the note: its phases, their steps, its
                                                          level, the pitch and stiffness it began with, its filter */
    int xmode, pre, pn;                 /* the exciter; the burst's samples made, of all pn (str_fill) */
    uint32_t pbase, since, clr;         /* the burst's first place; samples since the note; places this old or newer
                                           hold the burst or the strings (older: cleared before a read reaches them) */
    uint32_t wp;                        /* the lines' write place */
    int fresh;                          /* not yet excited (the first block knows the pitch) */
} sfm_str_t;

/* what an oscillator reads: its 13 parameters (O_*) after modulation, their flags and deform types */
typedef struct {
    const float *p;
    const uint8_t *fl;
    const uint16_t *dt;
    const sfm_wtr_t *wt;                /* its wavetable */
    const uint8_t *atab;                /* Alias: its additive wave (256 samples, sfm.c alias_tab) */
    const uint8_t *mem[3];              /* Alias's "memory" waves: the scene's values, its step sequences, the patch */
    sfm_str_t *str;                     /* String: its strings (0: none, Classic stands in) */
    struct tw_state *tw;                /* Twist: its Plaits voice (sfm_tw_voice.h; 0: none, Classic stands in) */
    int gate;                           /* the voice's key is held (Twist's LPG) */
} sfm_oscp_t;

/* (debugging) String's time: its block's setup and its note's start (flash), its sample loop; sums and blocks */
extern uint32_t (*sfm_osc_clock)(void);
extern uint32_t sfm_str_tk[3], sfm_str_n, sfm_str_pk;
extern uint32_t sfm_win_tk[3], sfm_win_n;
extern uint32_t sfm_tw_tk, sfm_tw_n, sfm_tw_pk;   /* (debugging) Twist's blocks: their sum, how many, the longest */
void osc_start(sfm_osc_t *o, sfm_oscp_t q, float pitch);
/* BLK samples into L (and R when stereo). fm: the modulating signal (0 for none) at depth (Surge's linear depth) */
void osc_run(sfm_osc_t *o, sfm_oscp_t q, float pitch, float drift, int stereo, const float *fm, float fmdepth,
             float *L, float *R);
int osc_has(int t, sfm_oscp_t q);
int osc_played_type(int surge_type, int has_table);   /* the type SurgeFM plays for a Surge type (has_table: its
                                                         wavetable, or String's lines) */
float osc_sine_shape(int mode, float s, float c);   /* the sine oscillator's shape mode from sin and cos */
uint8_t osc_alias_sine(int i);          /* the Alias oscillator's 8-bit sine (its additive wave's partials) */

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
void filt_block(sfm_filt_t *f, float *x);  /* filt_tick over a block (BLK samples), in place */
int filt_played_type(int surge_type);  /* the type SurgeFM plays for a Surge type */

/* the waveshaper: Surge's five classic shapes */
float ws_tick(int type, float x, float drive);

/* ---------------------------------------------------------------- effects (sfm_fx.c) */
void fx_arena(void *base, uint32_t bytes);
int fx_layout(int force, uint32_t comb_bytes, void **comb);
int fx_any(void);
void fx_mod_clear(void);
int fx_mod_target(int dst);
void fx_mod_begin(void);
void fx_mod_add(int dst, float x);
void fx_set_clock(uint32_t (*ticks)(void));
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
    int env_state;
    int16_t step;                       /* the step sequencer's: the step to come */
    uint8_t shuffle_id;
    uint8_t retrig;                     /* a step begun this block retriggers: bit 0 the amp's envelope, 1 the filter's */
    float iout, hist[4], noise1, noise2;
    float out[3];                       /* Surge's three outputs: shaped, raw, envelope */
} sfm_lfo_t;

/* lc: the envelope's 8 parameters (E_*) after modulation; fl their flags */
void env_attack(sfm_env_t *e, const float *lc);
void env_attack_from(sfm_env_t *e, const float *lc, float start);
void env_retrigger(sfm_env_t *e, const float *lc, int from_now);
void env_release(sfm_env_t *e);
void env_run(sfm_env_t *e, const float *lc, const uint8_t *fl, const uint16_t *dt);
F_AI int env_idle(const sfm_env_t *e) { return e->state == 0 && e->idle > 0; }

/* lc: the LFO's 13 parameters (L_*) after modulation; seq its step sequence */
void lfo_attack(sfm_lfo_t *l, const float *lc, const uint8_t *fl, const uint16_t *dt, const sfm_seq_t *seq);
void lfo_env_attack(sfm_lfo_t *l, const float *lc);
void lfo_release(sfm_lfo_t *l, const float *lc, const uint8_t *fl);
void lfo_run(sfm_lfo_t *l, const float *lc, const uint8_t *fl, const uint16_t *dt, const sfm_seq_t *seq);
/* Surge's correlated_noise_o2mk2 (always inline: the voice's noise runs from RAM) */
F_AI float correlated_noise(float *last, float *last2, float corr)
{
    float wf = corr * 0.9f, wfabs = f_abs(wf) * 0.8f, m;
    wfabs = 1.0f - (1.0f - wfabs) * (1.0f - wfabs);
    if (wf < 0.0f)
        wfabs = -wfabs;
    m = f_rsqrt(f_max(0.01f, 1.0f - wfabs * wfabs));
    *last2 = rand11() * (1.0f - f_abs(wfabs)) + wfabs * *last2;
    *last = *last2 * (1.0f - f_abs(wfabs)) + wfabs * *last;
    return f_clamp(*last * m, -1.0f, 1.0f);
}
