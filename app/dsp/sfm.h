/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's sound engine: a C port of Surge XT's voice architecture (github.com/surge-synthesizer/surge,
 * GPL-3.0-or-later) for the M-VAVE FM-1: two scenes, three oscillators a voice with ring modulation and noise, two
 * filters in Surge's eight configurations, the waveshaper, two ADSRs, six voice LFOs and six scene LFOs, and Surge's
 * modulation routing, all driven by a Surge patch (sfm_patch.h) in Surge's own units.
 *
 * Float and 32-bit integers only (no double, no 64-bit multiplies: felucca-bsp docs/CPU.md), no libm, no malloc.
 * sfm_render runs in the audio interrupt. The main loop sends notes and controllers through a ring, edits single
 * values of sfm_patch in place, and loads a whole patch with sfm_load (the render copies it between blocks). */
#pragma once
#include <stdint.h>
#include "sfm_patch.h"

#define SFM_VOICES 8u                   /* voices on the FM-1 (Surge: up to 64); a dual patch uses two a note */

extern sfm_patch_t sfm_patch;           /* the patch playing: the main loop may change single values in place */

/* comb filters' delay lines: 4 a voice (2 filters x 2 channels), COMB_N + 16 floats each; the app gives the pool */
#define SFM_COMB_FLOATS (SFM_VOICES * 4u * (1024u + 16u))
#define SFM_ARENA_BYTES 256000u        /* what sfm_init wants: the comb filters' lines (when a patch has one) and the effects' */
void sfm_init(void *arena, uint32_t bytes);   /* arena: the pool's, 0 for no comb filters and no effects */

/* load a whole patch: copied by the render at its next block (all notes stop). Keep p unchanged until sfm_loaded()
 * says the copy is done */
void sfm_load(const sfm_patch_t *p);
int sfm_loaded(void);
/* after changing a value that sets up voices (a type, the scene mode, a routing): the render re-reads the patch */
void sfm_touch(void);

/* the main loop's MIDI: queued for the render (a single-producer, single-consumer ring) */
void sfm_note_on(int ch, int note, int vel);
void sfm_note_off(int ch, int note, int vel);
void sfm_all_off(void);
void sfm_shed(void);                    /* the oldest voice stops (the render ran late) */
void sfm_pitchbend(int ch, int v14);    /* 0 .. 16383, centre 8192 */
void sfm_cc(int ch, int cc, int v);     /* 1 mod wheel, 2 breath, 11 expression, 64 sustain, 120/123 all off */
void sfm_aftertouch(int ch, int v);
void sfm_macro(int i, float v);         /* Surge's macros 1..8 (0..7 here), 0..1 */

/* n stereo frames into lr (interleaved, 24-bit as fm1-base wants), at gain (full scale) */
void sfm_render(int32_t *lr, uint32_t n, float gain);

/* for the screen */
int sfm_active(void);                   /* voices sounding */
float sfm_peak(void);                   /* the output's peak since the last call, 0..1+ */
float sfm_slfo(int scene, int i);       /* a scene LFO's output, for its display */
