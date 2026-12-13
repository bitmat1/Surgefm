/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's sound engine: a C port of parts of Surge XT's DSP (github.com/surge-synthesizer/surge, GPL-3.0-or-later)
 * for the M-VAVE FM-1. Float and 32-bit integers only (no double, no 64-bit multiplies: felucca-bsp docs/CPU.md),
 * no libm (fmath.h), no malloc. Runs in the audio interrupt; the main loop talks to it through sfm_event() and the
 * parameter struct. */
#pragma once
#include <stdint.h>

#define SFM_SR 44100.0f                 /* the FM-1's sample rate, Hz */
#define SFM_SUB 32u                     /* Surge's BLOCK_SIZE: envelopes and filter coefficients per 32 frames */
#define SFM_VOICES 8u

enum { SFM_FT_LP, SFM_FT_BP, SFM_FT_HP, SFM_FT_NOTCH, SFM_NFT };   /* the filter's types */

/* an envelope's settings: Surge's ADSR (digital mode), times in log2 seconds as Surge stores them (-8 .. 5) */
typedef struct {
    float a, d, s, r;                   /* a, d, r: log2(seconds); s: level 0..1 */
} sfm_adsr_t;

/* every value the render reads, written by the main loop (single floats: no lock needed) */
typedef struct {
    /* Modern oscillator (Surge: ModernOscillator, mo_*) */
    float saw, pulse, tri;              /* the three mixes, -1..1 (Surge lets them reach -2..2; we keep -1..1) */
    float width;                        /* pulse width, 0.01..0.99 */
    float sync;                         /* hard sync, semitones above the played note (0: off) */
    /* filter: a Cytomic/Simper SVF (Surge's sst-filters CytomicSVF) */
    int ftype;                          /* SFM_FT_* */
    float cutoff;                       /* semitones from A440 (Surge's cutoff units): -60 .. 70 */
    float reso;                         /* 0..1 */
    float fenv;                         /* filter envelope depth, semitones (-96..96) */
    float ktrack;                       /* keytrack, 0..1 (1: cutoff follows the note) */
    sfm_adsr_t aeg, feg;                /* the amp and filter envelopes */
    float drive;                        /* the output's soft clip drive, 1..8 */
    float vel_amp;                      /* how much velocity sets loudness, 0..1 */
    float volume;                       /* 0..1 */
} sfm_params_t;

extern volatile sfm_params_t sfm_p;

void sfm_init(void);
/* the main loop's notes: queued for the render (a single-producer, single-consumer ring) */
void sfm_note_on(int note, int vel);
void sfm_note_off(int note);
void sfm_all_off(void);
/* n stereo frames into lr (interleaved, 24-bit as fm1-base wants), at gain (full scale) */
void sfm_render(int32_t *lr, uint32_t n, float gain);
/* for the screen: how many voices sound */
int sfm_active(void);
