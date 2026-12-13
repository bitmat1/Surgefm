/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's parameters as the screen shows them (part of app.c's unity build): Surge XT's names, ranges and units
 * (src/common/Parameter.cpp's control types; SurgeStorage.h's type names), for the values in sfm_patch_t. */

/* how a value is shown */
enum { FM_PCT,          /* 0..1 as % */
       FM_BIP,          /* -1..1 as % */
       FM_SEMI,         /* semitones */
       FM_INT,          /* a whole number */
       FM_OCT,          /* a signed whole number */
       FM_TIME,         /* log2 seconds */
       FM_FREQ,         /* semitones from A 440, as Hz */
       FM_DB,           /* decibels */
       FM_AMP,          /* 0..1 as Surge's amplitude, in dB (x^3) */
       FM_LIST,         /* one of names[] */
       FM_ONOFF,        /* off / on */
       FM_RATE,         /* log2 Hz */
       FM_KEY,          /* a MIDI note */
       FM_CENT,         /* 0..1 as cents x 100 */
       FM_RATIO };      /* a ratio, x n */

typedef struct {
    const char *name;
    float lo, hi;
    uint8_t fmt, n;     /* n: how many names (FM_LIST) */
    const char *const *names;
} par_t;

static const char *const N_OSC[] = {"CLASSIC", "SINE", "WAVETABLE", "S&H NOISE", "AUDIO IN", "FM3", "FM2", "WINDOW",
                                    "MODERN", "STRING", "TWIST", "ALIAS"};
static const char *const N_POLY[] = {"POLY", "MONO", "MONO ST", "MONO FP", "MONO ST+FP", "LATCH"};
static const char *const N_FM[] = {"OFF", "2 > 1", "3 > 2 > 1", "2 + 3 > 1"};
static const char *const N_ROUTE[] = {"FILTER 1", "BOTH", "FILTER 2"};
static const char *const N_FBC[] = {"SERIAL 1", "SERIAL 2", "SERIAL 3", "DUAL 1", "DUAL 2", "STEREO", "RING", "WIDE"};
static const char *const N_WS[] = {"OFF", "SOFT", "HARD", "ASYM", "SINE", "DIGITAL"};
static const char *const N_SHAPE[] = {"SQRT", "LINEAR", "SQUARE"};
static const char *const N_EMODE[] = {"DIGITAL", "ANALOG"};
static const char *const N_LFO[] = {"SINE", "TRIANGLE", "SQUARE", "SAW", "NOISE", "S&H", "ENVELOPE", "STEP SEQ", "MSEG",
                                    "FORMULA"};
static const char *const N_TRIG[] = {"FREERUN", "KEYTRIG", "RANDOM"};
static const char *const N_SMODE[] = {"SINGLE", "KEY SPLIT", "DUAL", "CH SPLIT"};
static const char *const N_SCENE[] = {"A", "B"};
static const char *const N_FT[FT_NTYPES] = {
    "OFF", "LP 12", "LP 24", "LP LEGACY LADDER", "HP 12", "HP 24", "BP 12", "N 12", "COMB +", "S&H",
    "LP VINTAGE LADDER", "LP OB-XD 12", "LP OB-XD 24", "LP K35", "HP K35", "LP DIODE LADDER", "LP CUTOFF WARP",
    "HP CUTOFF WARP", "N CUTOFF WARP", "BP CUTOFF WARP", "HP OB-XD 12", "N OB-XD 12", "BP OB-XD 12", "BP 24", "N 24",
    "COMB -", "ALLPASS", "AP CUTOFF WARP", "LP RES WARP", "HP RES WARP", "N RES WARP", "BP RES WARP", "AP RES WARP",
    "MULTI TRI-POLE", "FX CYTOMIC SVF", "MULTI OB-XPANDER", "LP CASCADE", "HP CASCADE", "BP CASCADE", "N CASCADE",
    "PK CASCADE", "AP CASCADE"};
static const char *const N_SUB_BQ[] = {"STANDARD", "DRIVEN", "CLEAN", "MEDIUM"};
static const char *const N_SUB_MOOG[] = {"6 DB", "12 DB", "18 DB", "24 DB"};
static const char *const N_SUB_N[] = {"STANDARD", "MILD"};
static const char *const N_SUB_COMB[] = {"50%", "100%"};

#define L(a) (uint8_t)(sizeof(a) / sizeof((a)[0])), a
static const par_t P_SCENE_[S_N] = {
    [S_OCTAVE] = {"OCTAVE", -3, 3, FM_OCT, 0, 0},
    [S_PITCH] = {"PITCH", -7, 7, FM_SEMI, 0, 0},
    [S_PORTA] = {"PORTAMENTO", -8, 2, FM_TIME, 0, 0},
    [S_POLYMODE] = {"PLAY MODE", 0, 5, FM_LIST, L(N_POLY)},
    [S_FM_SWITCH] = {"FM ROUTING", 0, 3, FM_LIST, L(N_FM)},
    [S_FM_DEPTH] = {"FM DEPTH", -24, 24, FM_DB, 0, 0},
    [S_DRIFT] = {"DRIFT", 0, 1, FM_PCT, 0, 0},
    [S_NOISECOL] = {"NOISE COLOR", -1, 1, FM_BIP, 0, 0},
    [S_KTRKROOT] = {"KEYTRK ROOT", 0, 127, FM_KEY, 0, 0},
    [S_VOLUME] = {"VOLUME", 0, 1, FM_AMP, 0, 0},
    [S_PAN] = {"PAN", -1, 1, FM_BIP, 0, 0},
    [S_PAN2] = {"WIDTH", -1, 1, FM_BIP, 0, 0},
    [S_LEVEL_PFG] = {"PRE-FILTER", -48, 48, FM_DB, 0, 0},
    [S_PBRANGE_UP] = {"BEND UP", 0, 24, FM_INT, 0, 0},
    [S_PBRANGE_DN] = {"BEND DOWN", 0, 24, FM_INT, 0, 0},
    [S_VCA_LEVEL] = {"GAIN", -48, 48, FM_DB, 0, 0},
    [S_VCA_VELSENSE] = {"VEL > GAIN", 0, 48, FM_DB, 0, 0},
    [S_FEEDBACK] = {"FEEDBACK", -1, 1, FM_BIP, 0, 0},
    [S_FB_CONFIG] = {"CONFIG", 0, 7, FM_LIST, L(N_FBC)},
    [S_F_BALANCE] = {"BALANCE", -1, 1, FM_BIP, 0, 0},
    [S_LOWCUT] = {"LOW CUT", -72, 15, FM_FREQ, 0, 0},
    [S_WS_TYPE] = {"SHAPER", 0, 5, FM_LIST, L(N_WS)},
    [S_WS_DRIVE] = {"DRIVE", -24, 24, FM_DB, 0, 0},
    [S_F2_OFFSET] = {"F2 OFFSET", 0, 1, FM_ONOFF, 0, 0},
    [S_F2_LINKRESO] = {"LINK RESO", 0, 1, FM_ONOFF, 0, 0},
};
#undef L

/* a scene parameter's look: osc params by the osc's type, filter subtypes by the filter's */
static par_t par_scene(const float *sc, int i)
{
    static const char *const MIXN[MX_NSRC] = {"OSC 1", "OSC 2", "OSC 3", "RING 1x2", "RING 2x3", "NOISE"};
    par_t p = {"-", 0, 1, FM_PCT, 0, 0};
    if (i >= S_OSC && i < S_OSC + 3 * O_N) {
        int o = (i - S_OSC) / O_N, k = (i - S_OSC) % O_N, t = (int)sc[S_OSC + o * O_N + O_TYPE];
        static const char *const CL[7] = {"SHAPE", "WIDTH 1", "WIDTH 2", "SUB MIX", "SYNC", "UNI DETUNE", "UNI VOICES"};
        static const char *const MO[7] = {"SAWTOOTH", "PULSE", "MULTI", "WIDTH", "SYNC", "UNI DETUNE", "UNI VOICES"};
        static const char *const SI[7] = {"SHAPE", "FEEDBACK", "FM BEHAVIOR", "LOW CUT", "HIGH CUT", "UNI DETUNE",
                                          "UNI VOICES"};
        static const char *const F2[7] = {"M1 AMOUNT", "M1 RATIO", "M2 AMOUNT", "M2 RATIO", "M1/2 OFFSET", "M1/2 PHASE",
                                          "FEEDBACK"};
        static const char *const F3[7] = {"M1 AMOUNT", "M1 RATIO", "M2 AMOUNT", "M2 RATIO", "M3 AMOUNT", "M3 FREQ",
                                          "FEEDBACK"};
        static const char *const SH[7] = {"CORRELATION", "WIDTH", "-", "-", "SYNC", "UNI DETUNE", "UNI VOICES"};
        static const char *const OT[7] = {"PARAM 1", "PARAM 2", "PARAM 3", "PARAM 4", "PARAM 5", "PARAM 6", "PARAM 7"};
        const char *const *nm = t == OT_CLASSIC ? CL : t == OT_MODERN ? MO : t == OT_SINE ? SI : t == OT_FM2 ? F2
                              : t == OT_FM3 ? F3 : t == OT_SHNOISE ? SH : OT;
        switch (k) {
        case O_TYPE: p.name = "TYPE", p.lo = 0, p.hi = 11, p.fmt = FM_LIST, p.n = 12, p.names = N_OSC; break;
        case O_OCTAVE: p.name = "OCTAVE", p.lo = -3, p.hi = 3, p.fmt = FM_OCT; break;
        case O_PITCH: p.name = "PITCH", p.lo = -7, p.hi = 7, p.fmt = FM_SEMI; break;
        case O_KEYTRACK: p.name = "KEYTRACK", p.hi = 1, p.fmt = FM_ONOFF; break;
        case O_RETRIGGER: p.name = "RETRIGGER", p.hi = 1, p.fmt = FM_ONOFF; break;
        case O_STARTPHASE: p.name = "PHASE", p.fmt = FM_PCT; break;
        default: {
            int j = k - O_P0;
            p.name = nm[j];
            if (j == 5 && t != OT_FM2 && t != OT_FM3)
                p.fmt = FM_CENT;
            else if (j == 6 && t != OT_FM2 && t != OT_FM3)
                p.lo = 1, p.hi = 16, p.fmt = FM_INT;
            else if (j == 4 && (t == OT_CLASSIC || t == OT_MODERN || t == OT_SHNOISE))
                p.hi = 60, p.fmt = FM_SEMI;
            else if (t == OT_CLASSIC && j == 0)
                p.lo = -1, p.fmt = FM_BIP;
            else if (t == OT_MODERN && j < 3)
                p.lo = -1, p.fmt = FM_BIP;
            else if (t == OT_SINE && j == 0)
                p.hi = 27, p.fmt = FM_INT;
            else if (t == OT_SINE && j == 1)
                p.lo = -1, p.fmt = FM_BIP;
            else if (t == OT_SINE && j == 2)
                p.hi = 3, p.fmt = FM_INT;
            else if (t == OT_SINE && (j == 3 || j == 4))
                p.lo = -72, p.hi = 70, p.fmt = FM_FREQ;
            else if (t == OT_FM2 && (j == 1 || j == 3))
                p.lo = 1, p.hi = 32, p.fmt = FM_RATIO;
            else if (t == OT_FM2 && j == 4)
                p.lo = -1, p.fmt = FM_BIP;
            else if ((t == OT_FM2 || t == OT_FM3) && j == 6)
                p.lo = -1, p.fmt = FM_BIP;
            else if (t == OT_FM3 && (j == 1 || j == 3))
                p.hi = 32, p.fmt = FM_RATIO;
            else if (t == OT_FM3 && j == 5)
                p.lo = -60, p.hi = 70, p.fmt = FM_FREQ;
            else if (t == OT_SHNOISE && j == 0)
                p.lo = -1, p.fmt = FM_BIP;
            break;
        }
        }
        return p;
    }
    if (i >= S_MIX && i < S_MIX + MX_NSRC * MX_N) {
        int s = (i - S_MIX) / MX_N, k = (i - S_MIX) % MX_N;
        static char nm[MX_NSRC][MX_N][14];
        static const char *const what[MX_N] = {"", " MUTE", " SOLO", " ROUTE"};
        char *d = nm[s][k];
        const char *a = MIXN[s], *b = what[k];
        while (*a)
            *d++ = *a++;
        while (*b)
            *d++ = *b++;
        *d = 0;
        p.name = nm[s][k];
        if (k == MX_LEVEL)
            p.fmt = FM_AMP;
        else if (k == MX_ROUTE)
            p.hi = 2, p.fmt = FM_LIST, p.n = 3, p.names = N_ROUTE;
        else
            p.fmt = FM_ONOFF;
        return p;
    }
    if (i >= S_FILT && i < S_FILT + 2 * F_N) {
        int f = (i - S_FILT) / F_N, k = (i - S_FILT) % F_N, t = (int)sc[S_FILT + f * F_N + F_TYPE];
        switch (k) {
        case F_TYPE: p.name = "TYPE", p.hi = FT_NTYPES - 1, p.fmt = FM_LIST, p.n = FT_NTYPES, p.names = N_FT; break;
        case F_SUBTYPE:
            p.name = "SUBTYPE", p.fmt = FM_LIST;
            if (t == FT_LPMOOG)
                p.hi = 3, p.n = 4, p.names = N_SUB_MOOG;
            else if (t == FT_NOTCH12 || t == FT_NOTCH24)
                p.hi = 1, p.n = 2, p.names = N_SUB_N;
            else if (t == FT_COMB_POS || t == FT_COMB_NEG)
                p.hi = 1, p.n = 2, p.names = N_SUB_COMB;
            else if (t >= FT_LP12 && t <= FT_BP24)
                p.hi = 3, p.n = 4, p.names = N_SUB_BQ;
            else
                p.hi = 3, p.fmt = FM_INT;
            break;
        case F_CUTOFF:
            p.name = f && sc[S_F2_OFFSET] > 0.5f ? "OFFSET" : "CUTOFF", p.lo = -60, p.hi = 70, p.fmt = FM_FREQ;
            if (f && sc[S_F2_OFFSET] > 0.5f)
                p.lo = -60, p.hi = 60, p.fmt = FM_SEMI;
            break;
        case F_RESO: p.name = "RESONANCE", p.fmt = FM_PCT; break;
        case F_ENVMOD: p.name = "FEG > CUT", p.lo = -96, p.hi = 96, p.fmt = FM_SEMI; break;
        default: p.name = "KEYTRACK", p.lo = -2, p.hi = 2, p.fmt = FM_BIP; break;
        }
        return p;
    }
    if (i >= S_ENV && i < S_ENV + 2 * E_N) {
        static const char *const EN[E_N] = {"ATTACK", "ATK SHAPE", "DECAY", "DEC SHAPE", "SUSTAIN", "RELEASE",
                                            "REL SHAPE", "MODE"};
        int k = (i - S_ENV) % E_N;
        p.name = EN[k];
        if (k == E_A || k == E_D || k == E_R)
            p.lo = -8, p.hi = 5, p.fmt = FM_TIME;
        else if (k == E_AS || k == E_DS || k == E_RS)
            p.hi = 2, p.fmt = FM_LIST, p.n = 3, p.names = N_SHAPE;
        else if (k == E_MODE)
            p.fmt = FM_LIST, p.n = 2, p.names = N_EMODE;
        return p;
    }
    if (i >= S_LFO && i < S_LFO + 12 * L_N) {
        static const char *const LN[L_N] = {"SHAPE", "RATE", "PHASE", "AMPLITUDE", "DEFORM", "TRIGGER", "UNIPOLAR",
                                            "DELAY", "ATTACK", "HOLD", "DECAY", "SUSTAIN", "RELEASE"};
        int k = (i - S_LFO) % L_N;
        p.name = LN[k];
        switch (k) {
        case L_SHAPE: p.hi = 9, p.fmt = FM_LIST, p.n = 10, p.names = N_LFO; break;
        case L_RATE: p.lo = -7, p.hi = 9, p.fmt = FM_RATE; break;
        case L_MAG: case L_DEFORM: p.lo = -1, p.fmt = FM_BIP; break;
        case L_TRIG: p.hi = 2, p.fmt = FM_LIST, p.n = 3, p.names = N_TRIG; break;
        case L_UNI: p.fmt = FM_ONOFF; break;
        case L_PHASE: case L_SUSTAIN: break;
        default: p.lo = -8, p.hi = 5, p.fmt = FM_TIME; break;
        }
        return p;
    }
    if (i >= S_SEND1 && i < S_SEND1 + 4) {
        static const char *const SN[4] = {"SEND FX 1", "SEND FX 2", "SEND FX 3", "SEND FX 4"};
        p.name = SN[i - S_SEND1];
        return p;
    }
    if (P_SCENE_[i].name)
        return P_SCENE_[i];
    return p;
}

/* the effects: Surge's types (sfm_fx.c plays those marked) and each one's twelve parameters, in Surge's units */
static const char *const N_FXT[] = {"OFF", "DELAY", "REVERB 1", "PHASER", "ROTARY*", "DISTORTION", "EQ", "FREQ SHIFT*",
                                    "CONDITIONER", "CHORUS", "VOCODER*", "REVERB 2*", "FLANGER*", "RING MOD*",
                                    "AIRWINDOWS*", "NEURON*", "GRAPHIC EQ*", "RESONATOR*", "CHOW*", "EXCITER*",
                                    "ENSEMBLE*", "COMBULATOR*", "NIMBUS*", "TAPE*", "TREEMONSTER*", "WAVESHAPER*",
                                    "MS TOOL*", "SPRING VERB*", "BONSAI*", "AUDIO IN*", "FLOATY DLY*", "CONVOLUTION*"};
#define NFXT ((int)(sizeof N_FXT / sizeof N_FXT[0]))
static const char *const N_FXWS[] = {"SOFT", "HARD", "ASYM", "SINE", "DIGITAL"};
static const char *const N_PHW[] = {"SINE", "TRI", "SAW", "RAMP", "SQUARE", "NOISE", "S&H"};
typedef struct {
    const char *name;
    int8_t lo, hi;
    uint8_t fmt;
} fxp_t;
#define T_ FM_TIME
static const fxp_t FXP[10][12] = {
    {{0}},
    {{"LEFT", -8, 5, T_}, {"RIGHT", -8, 5, T_}, {"FEEDBACK", 0, 1, FM_PCT}, {"CROSSFEED", 0, 1, FM_PCT},
     {"LOW CUT", -72, 70, FM_FREQ}, {"HIGH CUT", -72, 70, FM_FREQ}, {"MOD RATE", -7, 9, FM_RATE},
     {"MOD DEPTH", 0, 2, FM_SEMI}, {"CHANNEL", -1, 1, FM_BIP}, {0}, {"MIX", 0, 1, FM_PCT}, {"WIDTH", -24, 24, FM_DB}},
    {{"PRE-DELAY", -8, 1, T_}, {"SHAPE", 0, 3, FM_INT}, {"SIZE", 0, 1, FM_PCT}, {"DECAY", -4, 6, T_},
     {"DAMPING", 0, 1, FM_PCT}, {"LOW CUT", -72, 70, FM_FREQ}, {"PEAK FREQ", -72, 70, FM_FREQ},
     {"PEAK GAIN", -24, 24, FM_DB}, {"HIGH CUT", -72, 70, FM_FREQ}, {"MIX", 0, 1, FM_PCT}, {"WIDTH", -24, 24, FM_DB},
     {0}},
    {{"CENTER", -1, 1, FM_BIP}, {"FEEDBACK", -1, 1, FM_BIP}, {"SHARPNESS", -1, 1, FM_BIP}, {"RATE", -7, 9, FM_RATE},
     {"DEPTH", 0, 2, FM_PCT}, {"STEREO", 0, 1, FM_PCT}, {"MIX", 0, 1, FM_PCT}, {"WIDTH", -24, 24, FM_DB},
     {"STAGES", 1, 16, FM_INT}, {"SPREAD", 0, 1, FM_PCT}, {"WAVE", 0, 6, FM_LIST}, {"TONE", -1, 1, FM_BIP}},
    {{0}},
    {{"PRE GAIN", -48, 48, FM_DB}, {"PRE FREQ", -72, 70, FM_FREQ}, {"PRE BW", 0, 5, FM_RATIO},
     {"PRE HICUT", -72, 70, FM_FREQ}, {"DRIVE", -24, 24, FM_DB}, {"FEEDBACK", -1, 1, FM_BIP},
     {"POST GAIN", -48, 48, FM_DB}, {"POST FREQ", -72, 70, FM_FREQ}, {"POST BW", 0, 5, FM_RATIO},
     {"POST HICUT", -72, 70, FM_FREQ}, {"GAIN", -24, 24, FM_DB}, {"MODEL", 0, 4, FM_LIST}},
    {{"GAIN 1", -48, 48, FM_DB}, {"FREQ 1", -72, 70, FM_FREQ}, {"BW 1", 0, 5, FM_RATIO}, {"GAIN 2", -48, 48, FM_DB},
     {"FREQ 2", -72, 70, FM_FREQ}, {"BW 2", 0, 5, FM_RATIO}, {"GAIN 3", -48, 48, FM_DB},
     {"FREQ 3", -72, 70, FM_FREQ}, {"BW 3", 0, 5, FM_RATIO}, {"GAIN", -48, 48, FM_DB}, {"MIX", 0, 1, FM_PCT}, {0}},
    {{0}},
    {{"BASS", -12, 12, FM_DB}, {"TREBLE", -12, 12, FM_DB}, {"WIDTH", -1, 1, FM_BIP}, {"BALANCE", -1, 1, FM_BIP},
     {"THRESHOLD", -48, 0, FM_DB}, {"ATTACK", -1, 1, FM_BIP}, {"RELEASE", -1, 1, FM_BIP}, {"GAIN", -48, 48, FM_DB},
     {"SIDE LOW CUT", -72, 70, FM_FREQ}, {0}, {0}, {0}},
    {{"TIME", -11, -3, T_}, {"RATE", -7, 9, FM_RATE}, {"DEPTH", 0, 1, FM_PCT}, {"FEEDBACK", 0, 1, FM_PCT},
     {"LOW CUT", -72, 70, FM_FREQ}, {"HIGH CUT", -72, 70, FM_FREQ}, {"MIX", 0, 1, FM_PCT}, {"WIDTH", -24, 24, FM_DB},
     {0}, {0}, {0}, {0}},
};
#undef T_

static par_t par_fx(int i)              /* G_FX + slot * FX_N + k */
{
    int s = (i - G_FX) / FX_N, k = (i - G_FX) % FX_N, t = (int)sfm_patch.v[G_FX + s * FX_N + FX_TYPE];
    par_t p = {"-", 0, 1, FM_PCT, 0, 0};
    if (k == FX_TYPE) {
        p.name = "TYPE", p.hi = (float)(NFXT - 1), p.fmt = FM_LIST, p.n = NFXT, p.names = N_FXT;
        return p;
    }
    if (t < 0 || t >= 10 || !FXP[t][k - 1].name)
        return p;
    p.name = FXP[t][k - 1].name, p.lo = FXP[t][k - 1].lo, p.hi = FXP[t][k - 1].hi, p.fmt = FXP[t][k - 1].fmt;
    if (t == 5 && k - 1 == 11)
        p.n = 5, p.names = N_FXWS;
    if (t == 3 && k - 1 == 10)
        p.n = 7, p.names = N_PHW;
    return p;
}

static const char *const N_FXBY[] = {"ALL FX", "NO SENDS", "SCENE ONLY", "NO FX"};
static par_t par_global(int i)
{
    par_t p = {"-", 0, 1, FM_PCT, 0, 0};
    if (i >= G_FX && i < G_N)
        return par_fx(i);
    switch (i) {
    case G_VOLUME_FX1: case G_VOLUME_FX2: case G_VOLUME_FX3: case G_VOLUME_FX4:
        p.name = "RETURN", p.fmt = FM_AMP;
        break;
    case G_FX_BYPASS: p.name = "FX BYPASS", p.hi = 3, p.fmt = FM_LIST, p.n = 4, p.names = N_FXBY; break;
    case G_VOLUME: p.name = "VOLUME", p.lo = -48, p.hi = 0, p.fmt = FM_DB; break;
    case G_SCENE_ACTIVE: p.name = "ACTIVE SCENE", p.fmt = FM_LIST, p.n = 2, p.names = N_SCENE; break;
    case G_SCENEMODE: p.name = "SCENE MODE", p.hi = 3, p.fmt = FM_LIST, p.n = 4, p.names = N_SMODE; break;
    case G_SPLITKEY: p.name = "SPLIT", p.hi = 127, p.fmt = FM_KEY; break;
    case G_POLYLIMIT: p.name = "POLY LIMIT", p.lo = 1, p.hi = SFM_VOICES, p.fmt = FM_INT; break;
    default: break;
    }
    return p;
}

/* a parameter by its number in sfm_patch_t (global or scene) */
static par_t par_of(int id)
{
    if (id < G_N)
        return par_global(id);
    {
        int sc = id >= SC_B;
        return par_scene(sfm_patch.v + SFM_SC(sc), id - SFM_SC(sc));
    }
}
