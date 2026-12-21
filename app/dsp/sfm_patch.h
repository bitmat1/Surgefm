/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A Surge XT patch as SurgeFM holds it: every parameter of Surge's patch (src/common/SurgePatch.cpp), in Surge's own
 * units, by number. A Surge .fxp loads into it (sfm_fxp.c) and a preset is its non-default values (sfm_patch.c).
 *
 * Numbers: the global parameters come first (G_*), then scene A's (SC_A + S_*), then scene B's (SC_B + S_*). Inside a
 * scene, an oscillator's parameters are S_OSC + osc * O_N + O_*, and so on for the mixer, filters, envelopes and
 * LFOs. Presets store a parameter as its "key" (sfm_pkey): the scene in the top bits and the number inside the scene,
 * so that adding parameters only at the END of the global or the scene list keeps every saved preset readable.
 * NEVER reorder or remove an entry below: append. */
#pragma once
#include <stdint.h>

/* ---------------------------------------------------------------- the global parameters */
enum {
    G_VOLUME_FX1, G_VOLUME_FX2, G_VOLUME_FX3, G_VOLUME_FX4,   /* the send FX returns (S4) */
    G_VOLUME,                           /* the master volume, dB (-48 .. 0) */
    G_SCENE_ACTIVE,                     /* 0 = A, 1 = B: the scene the editor shows */
    G_SCENEMODE,                        /* SM_* */
    G_SPLITKEY,                         /* key where B starts (split), or the channel split */
    G_FX_DISABLE, G_POLYLIMIT, G_FX_BYPASS, G_CHARACTER,
    G_FX,                               /* 16 FX slots, FX_N each: type then p0..p11 (parsed and kept; S4) */
    G_N = G_FX + 16 * 13
};
enum { FX_TYPE, FX_P0, FX_N = 13 };
/* Surge's effect types (its fx_type) */
enum { FXT_OFF, FXT_DELAY, FXT_REVERB1, FXT_PHASER, FXT_ROTARY, FXT_DIST, FXT_EQ, FXT_FREQSHIFT, FXT_COND, FXT_CHORUS,
       FXT_VOCODER, FXT_REVERB2, FXT_FLANGER, FXT_RINGMOD, FXT_AIRWIN, FXT_NEURON, FXT_GEQ, FXT_RESONATOR, FXT_CHOW,
       FXT_EXCITER, FXT_ENSEMBLE, FXT_COMBULATOR, FXT_NIMBUS, FXT_TAPE, FXT_TREEMONSTER, FXT_WAVESHAPER, FXT_MSTOOL,
       FXT_SPRING, FXT_BONSAI, FXT_AUDIOIN, FXT_FLOATY, FXT_CONV, FXT_N };
/* the Surge effect types SurgeFM plays (sfm_fx.c) */
static inline int sfm_fx_played(int t)
{
    return (t >= FXT_DELAY && t <= FXT_CHORUS) || t == FXT_REVERB2 || t == FXT_FLANGER || t == FXT_RINGMOD ||
           t == FXT_GEQ || t == FXT_WAVESHAPER || t == FXT_MSTOOL || t == FXT_AIRWIN ||
           t == FXT_RESONATOR || t == FXT_TREEMONSTER || t == FXT_COMBULATOR ||
           t == FXT_EXCITER || t == FXT_NEURON || t == FXT_CHOW;
}
enum { SM_SINGLE, SM_SPLIT, SM_DUAL, SM_CHSPLIT };

/* ---------------------------------------------------------------- a scene's parameters */
enum { O_TYPE, O_OCTAVE, O_PITCH, O_P0, O_P1, O_P2, O_P3, O_P4, O_P5, O_P6, O_KEYTRACK, O_RETRIGGER, O_STARTPHASE,
       O_N };
enum { MX_LEVEL, MX_MUTE, MX_SOLO, MX_ROUTE, MX_N };
enum { MX_O1, MX_O2, MX_O3, MX_RING12, MX_RING23, MX_NOISE, MX_NSRC };
enum { F_TYPE, F_SUBTYPE, F_CUTOFF, F_RESO, F_ENVMOD, F_KEYTRACK, F_N };
enum { E_A, E_AS, E_D, E_DS, E_S, E_R, E_RS, E_MODE, E_N };
enum { L_SHAPE, L_RATE, L_PHASE, L_MAG, L_DEFORM, L_TRIG, L_UNI, L_DELAY, L_ATTACK, L_HOLD, L_DECAY, L_SUSTAIN,
       L_RELEASE, L_N };

enum {
    S_OCTAVE, S_PITCH, S_PORTA,
    S_OSC,                                              /* 3 oscillators */
    S_POLYMODE = S_OSC + 3 * O_N,
    S_FM_SWITCH, S_FM_DEPTH, S_DRIFT, S_NOISECOL, S_KTRKROOT, S_VOLUME, S_PAN, S_PAN2,
    S_SEND1, S_SEND2, S_SEND3, S_SEND4,
    S_MIX,                                              /* o1, o2, o3, ring12, ring23, noise: level, mute, solo, route */
    S_LEVEL_PFG = S_MIX + MX_NSRC * MX_N,
    S_PBRANGE_UP, S_PBRANGE_DN, S_VCA_LEVEL, S_VCA_VELSENSE,
    S_FEEDBACK, S_FB_CONFIG, S_F_BALANCE, S_LOWCUT, S_WS_TYPE, S_WS_DRIVE,
    S_FILT,                                             /* 2 filters */
    S_F2_OFFSET = S_FILT + 2 * F_N, S_F2_LINKRESO,
    S_ENV,                                              /* 2 envelopes: amp, filter */
    S_LFO = S_ENV + 2 * E_N,                            /* 12 LFOs: 0..5 voice LFOs, 6..11 scene LFOs */
    S_N = S_LFO + 12 * L_N
};

#define SC_A G_N
#define SC_B (G_N + S_N)
#define SFM_NP (G_N + 2 * S_N)
#define SFM_SC(sc) (G_N + (sc) * S_N)

/* Surge's enums the engine follows */
enum { OT_CLASSIC, OT_SINE, OT_WAVETABLE, OT_SHNOISE, OT_AUDIOIN, OT_FM3, OT_FM2, OT_WINDOW, OT_MODERN, OT_STRING,
       OT_TWIST, OT_ALIAS, OT_N };
#define SFM_OSC_TABLE(t) ((t) == OT_WAVETABLE || (t) == OT_WINDOW)   /* a type that plays the patch's wavetable */
enum { PM_POLY, PM_MONO, PM_MONO_ST, PM_MONO_FP, PM_MONO_ST_FP, PM_LATCH };
enum { FB_SERIAL1, FB_SERIAL2, FB_SERIAL3, FB_DUAL1, FB_DUAL2, FB_STEREO, FB_RING, FB_WIDE };
enum { FM_OFF, FM_21, FM_321, FM_2AND3 };
enum { LT_SINE, LT_TRI, LT_SQUARE, LT_RAMP, LT_NOISE, LT_SNH, LT_ENVELOPE, LT_STEPSEQ, LT_MSEG, LT_FORMULA };
enum { LM_FREERUN, LM_KEYTRIGGER, LM_RANDOM };
/* sst-filters' FilterType, by number as patches store it */
enum { FT_NONE, FT_LP12, FT_LP24, FT_LPMOOG, FT_HP12, FT_HP24, FT_BP12, FT_NOTCH12, FT_COMB_POS, FT_SNH,
       FT_VINTAGELADDER, FT_OBXD_2POLE_LP, FT_OBXD_4POLE, FT_K35_LP, FT_K35_HP, FT_DIODE, FT_CUTOFFWARP_LP,
       FT_CUTOFFWARP_HP, FT_CUTOFFWARP_N, FT_CUTOFFWARP_BP, FT_OBXD_2POLE_HP, FT_OBXD_2POLE_N, FT_OBXD_2POLE_BP,
       FT_BP24, FT_NOTCH24, FT_COMB_NEG, FT_APF, FT_CUTOFFWARP_AP, FT_RESWARP_LP, FT_RESWARP_HP, FT_RESWARP_N,
       FT_RESWARP_BP, FT_RESWARP_AP, FT_TRIPOLE, FT_CYTOMIC_SVF, FT_OBXD_XPANDER, FT_CASCADE_LP, FT_CASCADE_HP,
       FT_CASCADE_BP, FT_CASCADE_N, FT_CASCADE_PK, FT_CASCADE_AP, FT_NTYPES };
enum { ST_STANDARD, ST_DRIVEN, ST_CLEAN, ST_MEDIUM };
/* sst-waveshapers' WaveshaperType: the first six are the classic ones */
enum { WS_NONE, WS_SOFT, WS_HARD, WS_ASYM, WS_SINE, WS_DIGITAL, WS_NTYPES = 44 };
/* Surge's modulation sources (ModulationSource.h modsources) */
enum { MS_ORIGINAL, MS_VELOCITY, MS_KEYTRACK, MS_POLYAT, MS_AFTERTOUCH, MS_PITCHBEND, MS_MODWHEEL, MS_CTRL1,
       MS_AMPEG = MS_CTRL1 + 8, MS_FILTEREG, MS_LFO1, MS_SLFO1 = MS_LFO1 + 6, MS_TIMBRE = MS_SLFO1 + 6,
       MS_RELVEL, MS_RANDOM_BI, MS_RANDOM_UNI, MS_ALT_BI, MS_ALT_UNI, MS_BREATH, MS_EXPRESSION, MS_SUSTAIN,
       MS_LOWEST, MS_HIGHEST, MS_LATEST, MS_N };

/* a parameter's flags, from the attributes Surge saves */
enum { PF_EXT = 1, PF_ABS = 2, PF_DEACT = 4, PF_TSYNC = 8, PF_PORTA_CONST = 16, PF_PORTA_GLISS = 32,
       PF_PORTA_RETRIG = 64 };

#define SFM_NMOD 128
typedef struct {
    uint16_t dst;                       /* the parameter, 0 .. SFM_NP-1 */
    uint8_t src, src_index;             /* MS_*; which output (an LFO's 0 = wave, 1 = raw, 2 = envelope) */
    uint8_t src_scene, muted;           /* a scene source's scene (for a global target), Surge's mute */
    float depth;                        /* in the target's units, as Surge stores it */
} sfm_mod_t;

typedef struct {
    float steps[16];
    int8_t loop_start, loop_end;
    uint16_t pad;
    uint32_t trigmask;                  /* the low 16 bits: both EGs; then 16 filter EG, 16 amp EG (48 bits in Surge:
                                         * stored here in trigmask and trigmask_hi) */
    uint16_t trigmask_hi;
    uint16_t pad2;
} sfm_seq_t;

/* what a patch uses that SurgeFM plays as something close, not as Surge does (shown on the patch page) */
enum { LIM_OSC = 1, LIM_FILTER = 2, LIM_WS = 4, LIM_FX = 8, LIM_LFO = 16, LIM_UNISON = 32, LIM_WAVETABLE = 64,
       LIM_MPE = 128, LIM_VOICES = 256 };

/* ---------------------------------------------------------------- wavetables (sfm_wt.c)
 * A table an oscillator plays: int16 at 1/16384, frame after frame (size samples each), and after it, where it is
 * built for the render, its mipmaps (sfm_wt_words in all). Surge's wtflags: */
enum { WTF_SAMPLE = 1, WTF_LOOP = 2, WTF_INT16 = 4, WTF_INT16_16 = 8 };
#define SFM_WT_LEVELS 13                /* mipmap levels at most (Surge: 16; a frame is 4096 samples at most) */
#define SFM_WT_MAX0 512u                /* samples a table keeps at most (1 KB): bigger ones shrink (sfm_wt_fit) */
#define SFM_WT_ID0 1024u                /* a table's name (its CRC) is of its samples shrunk to this: tables were kept so
                                           long once, and patches saved then still name them so */
#define SFM_WT_NONE 0xFFFFFFFFu
typedef struct {
    uint32_t crc;                       /* its name: the CRC of its samples shrunk to SFM_WT_ID0; 0: no table */
    uint16_t size, frames, flags, pad;  /* samples a frame (a power of 2), frames, WTF_* */
    uint32_t off;                       /* where its samples are in the bank it came from; SFM_WT_NONE: not known */
    const int16_t *src;                 /* its samples, once found (flash, or the arena it was received into) */
} sfm_wt_t;

int sfm_wt_levels(int size);
uint32_t sfm_wt_level_at(int size, int frames, int l);   /* level l's first word */
uint32_t sfm_wt_words(int size, int frames);             /* the words of a table and its mipmaps */
void sfm_wt_mips(int16_t *t, int size, int frames, int flags);   /* level 0 there: the rest after it */
/* shrinks level 0 in place to max0 samples at most (halved in length to 256, then every other frame, then shorter):
 * it needs half its words free after it. Its words, 0 when it cannot */
uint32_t sfm_wt_fit(int16_t *t, int *size, int *frames, int flags, uint32_t max0);
uint32_t sfm_wt_crc(const int16_t *t, uint32_t words);

typedef struct {
    char name[32], category[24], author[24];
    int32_t revision;
    float v[SFM_NP];
    uint8_t fl[SFM_NP];                 /* PF_* */
    uint16_t dt[SFM_NP];                /* deform_type */
    uint16_t nmod, limited;             /* LIM_* */
    sfm_mod_t mod[SFM_NMOD];
    sfm_seq_t seq[2][12];               /* step sequences, per scene and LFO */
    float macro[8];                     /* Surge's 8 macros (ctrl1..8): 0..1, a bipolar one -1..1 */
    uint8_t macro_bip;                  /* bit i: macro i is bipolar */
    uint8_t mono_prio[2], mono_env[2];  /* nonparamconfig: per scene */
    uint8_t pad;
    char macro_label[8][12];
    sfm_wt_t wt[2][3];                  /* each oscillator's wavetable, [scene][oscillator] */
    int8_t alias_amp[2][3][16];         /* the Alias oscillator's additive partials, as it plays them (Surge's
                                           extraConfig data normalised to 127: AliasOscillator.cpp's amps) */
} sfm_patch_t;

/* a parameter's name as Surge saves it ("a_filter1_cutoff"); 0 when unknown */
int sfm_param_find(const char *name);
void sfm_param_name(int id, char *out, int n);
int sfm_param_is_int(int id);
/* Surge's defaults (SurgePatch's constructor, as its Init Saw patch holds them) */
void sfm_patch_init(sfm_patch_t *p);
const sfm_patch_t *sfm_patch_defaults(void);   /* the same, made once */
/* the Alias oscillator's partials as it plays them, from Surge's extraConfig data (n of them; past n, or no data:
 * Surge's defaults, 1 / (h + 1)) */
void sfm_alias_amps(const float *data, int n, int8_t amp[16]);
/* Surge's patch-version fixes (SurgePatch::load_xml's "revision" cases) and SurgeFM's LIM_ flags */
void sfm_patch_migrate(sfm_patch_t *p);
void sfm_patch_limits(sfm_patch_t *p);
/* 1 when scene sc's oscillator o is heard in p (its scene plays, it is not muted) */
int sfm_osc_heard(const sfm_patch_t *p, int sc, int o);
/* 1 when p needs an audio input to sound (a heard Audio In oscillator, a vocoder or Audio In effect): the FM-1 has none */
int sfm_needs_input(const sfm_patch_t *p);

/* the stored form: a header, then the values that differ from the defaults. 0 = too big for n */
uint32_t sfm_patch_pack(const sfm_patch_t *p, uint8_t *out, uint32_t n);
uint32_t sfm_patch_no_author(uint8_t *pk, uint32_t n);   /* without its creator: its new length */
int sfm_patch_unpack(sfm_patch_t *p, const uint8_t *in, uint32_t n);   /* 0 ok */
/* a packed patch's wavetables' CRCs, read in place (crc[scene * 3 + oscillator], 0 none): how many */
int sfm_patch_wt_crcs(const uint8_t *in, uint32_t n, uint32_t crc[6]);

/* a parameter's key in a preset, and back */
static inline uint16_t sfm_pkey(int id)
{
    return id < G_N ? (uint16_t)id : id < SC_B ? (uint16_t)(0x1000 + id - SC_A) : (uint16_t)(0x2000 + id - SC_B);
}
static inline int sfm_pid(uint16_t key)
{
    uint16_t sc = key >> 12, i = key & 0xFFFu;
    if (sc == 0)
        return i < G_N ? i : -1;
    if (sc > 2 || i >= S_N)
        return -1;
    return SFM_SC(sc - 1) + i;
}
