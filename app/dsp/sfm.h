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
#define SFM_ARENA_BYTES 254000u        /* what sfm_init wants: the comb filters' lines (when a patch has one) and the effects' */
void sfm_init(void *arena, uint32_t bytes);   /* arena: the pool's, 0 for no comb filters and no effects */

/* load a whole patch: copied by the render at its next block (all notes stop). Keep p unchanged until sfm_loaded()
 * says the copy is done */
void sfm_load(const sfm_patch_t *p);
int sfm_loaded(void);
/* Wavetables: a patch with tables (sfm_patch_t wt, their src set) parks the render (fades out, lets go of the
 * arena) until sfm_poll, on the main loop, has built them in the arena; then it loads. sfm_park parks it for a
 * transfer that receives tables into the arena (sfm_arena gives it while parked, 0 before); a load ends the park. */
#define SFM_WT_RAM (128u * 1024u)       /* the arena's bytes the tables may take at most: the effects keep the rest */
void sfm_poll(void);
void sfm_park(void);
int sfm_parked(void);
/* a count of the loads and parks (the render's): a main-loop reader of sfm_patch or sfm_wt copies what it needs, then
 * checks the count has not moved (the copy is whole) */
uint32_t sfm_gen(void);
void *sfm_arena(uint32_t *bytes);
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
void sfm_macro(int i, float v);         /* Surge's macros 1..8 (0..7 here): 0..1, a bipolar one -1..1 */
void sfm_clock(int what);               /* MIDI real time: 0 clock tick, 1 start, 2 stop, 3 continue */

/* the arpeggiator (SurgeFM's own): the main loop sets single fields, the render reads them each block */
enum { ARP_UP, ARP_DOWN, ARP_UPDOWN, ARP_DOWNUP, ARP_PLAYED, ARP_RANDOM, ARP_CHORD, ARP_NMODES };
enum { ARP_INT, ARP_MIDI, ARP_AUTO };    /* the clock: its own TEMPO, MIDI clock, MIDI clock while it comes */
#define ARP_NRATES 8                    /* 1/1, 1/2, 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32 */
typedef struct {
    volatile int8_t on, mode, rate, oct, latch, clock, gate;   /* gate: % of a step, 5..100 */
    volatile int16_t bpm;
} sfm_arp_t;
extern sfm_arp_t sfm_arp;
int sfm_arp_held(uint8_t *keys, int max);   /* the notes it holds (for the screen) */
int sfm_arp_playing(void);              /* the note it plays now, -1 none */
/* the tempo now (BPM): TEMPO, or the MIDI clock's while it is followed; it times the arpeggiator and the sequencer, and
 * the patch's tempo-synced LFOs, envelopes, portamento and effects (Surge's temposync), as Surge's host tempo does */
float sfm_tempo(void);
int sfm_tempo_ext(void);                /* 1: that tempo is the MIDI clock's */

/* the note sequencer (SurgeFM's own, the SEQ page): 64 steps, LEN of them looped at RATE (the arpeggiator's rates),
 * on the arpeggiator's tempo or MIDI clock and its gate; the main loop sets single fields */
enum { SEQ_REST, SEQ_ACCENT, SEQ_TIE, SEQ_NOTE, SEQ_NTYPES };
#define SEQ_STEPS 64
typedef struct {
    volatile uint8_t note[SEQ_STEPS], type[SEQ_STEPS];
    volatile int8_t on, len, rate;
} sfm_nseq_t;
extern sfm_nseq_t sfm_nseq;
int sfm_nseq_step(void);                /* the step playing now, -1 stopped */

/* n stereo frames into lr (interleaved, 24-bit as fm1-base wants), at gain (full scale) */
void sfm_render(int32_t *lr, uint32_t n, float gain);
/* the second core (fm1-base's plat_cpu2_run, plat_cpu2_wait): half the voices are rendered there, each block; 0, 0 for
 * one core (the default). From app_init */
void sfm_set_cpu2(int (*run)(void (*)(uint32_t), uint32_t), int (*wait)(void));
/* the CPU readout (app.c): a clock for timing the second core's jobs (plat_ticks24; 0: none), and the ticks it spent
 * on voices since the last call (read in the audio interrupt, after sfm_render) */
void sfm_set_clock(uint32_t (*ticks)(void));
uint32_t sfm_fx_ticks(int slot, int *type);   /* an effect slot's longest block since last read (clock ticks), its type */
uint32_t sfm_cpu2_ticks(void);
uint32_t sfm_cpu1_wait(void);          /* the first core's waits for the second (ticks) since last read */
void sfm_arena_use(uint32_t *tables, uint32_t *all);   /* the arena's bytes: the wavetables', and all of it */

/* for the screen */
void sfm_piano(int on);                 /* 1 (the default): a key played again reuses its voice (Surge's "one voice per key") */
uint32_t sfm_voice_guess(void);         /* a voice's cost guessed from the patch, % x 256 of a block (app.c vc_reset) */
uint32_t sfm_osc_ticks(int t);          /* an oscillator of type t's longest block (ticks), -1 a voice without them; read resets */
uint32_t sfm_block_part(int i);         /* (debugging) a block's part i's average ticks (scenes, voices, wait, fx, out); i = 4 resets */
uint32_t sfm_voice_part(int i);         /* (debugging) a voice's part i's average ticks a block; i = 8 resets */
void sfm_edited(void);
const uint8_t *sfm_alias_tab(int sc, int o);   /* the Alias oscillator's additive wave (256 samples): its picture */                  /* a parameter's value was written (sfm_patch.v): after the write */
void sfm_voice_cap(int n);              /* the voices a new note may have at most (the CPU's: app.c), 1..SFM_VOICES */
int sfm_active(void);                   /* voices sounding */
float sfm_peak(void);                   /* the output's peak since the last call, 0..1+ */
float sfm_slfo(int scene, int i);       /* a scene LFO's output, for its display */
