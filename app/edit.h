/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Editing sfm_patch, shared by the FM-1's pages (ui.c), the web editor's SysEx (app.c 11-13) and the web editor itself
 * (host/wasm/engine.c): a value as text, what a change of type sets, the routings, one edit as the editor sends it.
 * No platform and no screen here: sfm_patch, par.h and the engine's own calls. */

static char *put(char *d, const char *s)
{
    while (*s)
        *d++ = *s++;
    *d = 0;
    return d;
}
static char *put_int(char *d, int32_t v)
{
    char t[12];
    int k = 0;
    uint32_t u = v < 0 ? (uint32_t)-v : (uint32_t)v;
    if (v < 0)
        *d++ = '-';
    do {
        t[k++] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u);
    while (k)
        *d++ = t[--k];
    *d = 0;
    return d;
}
/* v with dec decimals (0..3), rounded */
static char *put_fix(char *d, float v, int dec)
{
    static const float SC[4] = {1.0f, 10.0f, 100.0f, 1000.0f};
    int32_t m = (int32_t)(f_abs(v) * SC[dec] + 0.5f), ip, fp, k;
    if (v < 0.0f && m)
        *d++ = '-';
    ip = m / (int32_t)SC[dec];
    fp = m % (int32_t)SC[dec];
    d = put_int(d, ip);
    if (dec) {
        *d++ = '.';
        for (k = dec - 1; k >= 0; k--) {
            int32_t p10 = (int32_t)SC[k];
            *d++ = (char)('0' + (fp / p10) % 10);
        }
        *d = 0;
    }
    return d;
}

/* Surge's Parameter::tempoSyncNotationValue (f: log2 of the time in half notes at 120 BPM): "1/4", "1/8 DOT",
 * "1/16 TRIP", "1/1" (whole), "2/1" (double whole), "3/1", "3/1 TRIP" (Surge's "3 whole triplets") */
static void ts_note(char *d, float f)
{
    float a = (float)(int)f, b = f - a, q, n;
    int t;                              /* 0 note, 1 triplet, 2 dotted */
    if (b >= 0.0f)
        b -= 1.0f, a += 1.0f;
    if (f >= 1.0f) {
        q = f_exp2(f - 1.0f), n = 1.0f;
        if (q >= 3.0f) {
            if (f_abs(q - f_floor(q + 0.01f)) < 0.01f)
                put(put_int(d, (int32_t)f_floor(q + 0.01f)), "/1");
            else
                put(put_int(d, (int32_t)f_floor(q * 1.5f + 0.02f)), "/1 TRIP");
            return;
        }
        if (q >= 2.0f)
            n = 2.0f, q *= 0.5f;
        t = q < 1.3f ? 0 : q < 1.4f ? 1 : 2;
        if (t == 1) {
            if (n == 1.0f)
                n = 2.0f;
            else {
                put(put_int(d, (int32_t)f_floor(f_exp2(f - 1.0f) * 1.5f + 0.02f)), "/1 TRIP");
                return;
            }
        }
        d = put(put_int(d, (int32_t)n), "/1");
    } else {
        float dv = f_exp2(2.0f - a);
        q = f_exp2(b + 1.0f);
        t = q < 1.3f ? 0 : q < 1.4f ? 1 : 2;
        if (t == 1)
            dv *= 0.5f;
        d = dv <= 1.0f ? put(d, "1/1") : put_int(put(d, "1/"), (int32_t)(dv + 0.5f));
    }
    put(d, t == 1 ? " TRIP" : t == 2 ? " DOT" : "");
}

static void fmt_val(char *d, const par_t *p, float v)
{
    switch (p->fmt) {
    case FM_PCT:
        d = put_fix(d, v * 100.0f, 1);
        put(d, "%");
        break;
    case FM_BIP:
        if (v > 0.0f)
            *d++ = '+';
        d = put_fix(d, v * 100.0f, 1);
        put(d, "%");
        break;
    case FM_SEMI:
        if (v > 0.0f)
            *d++ = '+';
        d = put_fix(d, v, 2);
        put(d, " ST");
        break;
    case FM_OCT:
        if (v > 0.0f)
            *d++ = '+';
        put_int(d, (int32_t)v);
        break;
    case FM_INT:
        put_int(d, (int32_t)(v + (v < 0.0f ? -0.5f : 0.5f)));
        break;
    case FM_TIME: {
        float s = f_exp2(v);
        if (v <= -8.0f + 0.001f)
            put(d, "0 MS");
        else if (s < 1.0f)
            put(put_fix(d, s * 1000.0f, s < 0.1f ? 1 : 0), " MS");
        else
            put(put_fix(d, s, 2), " S");
        break;
    }
    case FM_FREQ: {
        float hz = 440.0f * f_exp2(v * (1.0f / 12.0f));
        if (hz >= 1000.0f)
            put(put_fix(d, hz * 0.001f, 2), " KHZ");
        else
            put(put_fix(d, hz, hz < 100.0f ? 1 : 0), " HZ");
        break;
    }
    case FM_DB:
        if (v > 0.0f)
            *d++ = '+';
        put(put_fix(d, v, 1), " DB");
        break;
    case FM_AMP:
        if (v <= 0.0f)
            put(d, "-INF DB");
        else
            put(put_fix(d, 18.0617997f * f_log2(v), 1), " DB");
        break;
    case FM_LIST: {
        int i = (int)(v + 0.5f);
        put(d, p->names && i >= 0 && i < p->n ? p->names[i] : "?");
        break;
    }
    case FM_ONOFF:
        put(d, v > 0.5f ? "ON" : "OFF");
        break;
    case FM_RATE: {
        float hz = f_exp2(v);
        put(put_fix(d, hz, hz < 10.0f ? 2 : 1), " HZ");
        break;
    }
    case FM_TSR: case FM_TST:           /* a note value, as Surge's Parameter::tempoSyncNotationValue */
        ts_note(d, p->fmt == FM_TSR ? -v : v);
        break;
    case FM_KEY: {
        static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        int k = (int)(v + 0.5f);
        d = put(d, NN[((k % 12) + 12) % 12]);
        put_int(d, k / 12 - 1);
        break;
    }
    case FM_CENT:
        put(put_fix(d, v * 100.0f, 1), " CT");
        break;
    case FM_SHIFT:
        if (v > 0.0f)
            *d++ = '+';
        put(put_fix(d, v * 10.0f, 1), " HZ");
        break;
    case FM_RATIO:
        *d++ = 'X';
        put_fix(d, v, p->lo >= 1.0f ? 0 : 2);
        break;
    default:
        put_fix(d, v, 2);
        break;
    }
}

static int stepped(const par_t *p)
{
    return p->fmt == FM_LIST || p->fmt == FM_ONOFF || p->fmt == FM_INT || p->fmt == FM_OCT || p->fmt == FM_KEY ||
           (p->fmt == FM_RATIO && p->lo >= 1.0f);
}

/* a type, routing or mode changed: the render's tables again */
static int structural(int id)
{
    int i = id >= SC_A ? (id - SC_A) % S_N : -1;
    if (id < G_N)
        return 1;
    return i == S_FB_CONFIG || (i >= S_OSC && i < S_OSC + 3 * O_N && (i - S_OSC) % O_N == O_TYPE) ||
           (i >= S_LFO && (i - S_LFO) % L_N == L_SHAPE);
}

/* Surge's defaults for an effect type's twelve (approximate where Surge's differ by slot); bit k of DX deactivates k */
static void fx_defaults(int type_id, int t)
{
    static const float D[FXT_N][12] = {
        [FXT_DELAY] = {-2, -2, 0.5f, 0, -24, 30, -2, 0, 0, 0, 0.5f, 0},
        [FXT_REVERB1] = {-4, 0, 0.5f, 1, 0.2f, -24, 0, 0, 72, 0.5f, 0, 0},
        [FXT_PHASER] = {0, 0, 0, -2, 1, 1, 0.5f, 0, 4, 0, 1, 0},
        [FXT_ROTARY] = {1, 0.25f, 0.5f, 0.7f, 0, 0, 0, 0.33f},
        [FXT_DIST] = {0, 0, 2, 64, -3, 0, 0, 0, 2, 64, 0, 0},
        [FXT_EQ] = {0, -2.5f, 2, 0, 4.75f, 2, 0, 46, 2, 0, 1, 0},
        [FXT_FREQSHIFT] = {0, 1, -8, 0, 1},
        [FXT_COND] = {0, 0, 0, 0, 0, 0, 0, 0, -72, 0, 0, 0},
        [FXT_CHORUS] = {-6, -2, 0.3f, 0.5f, -36, 72, 0.5f, 0, 0, 0, 0, 0},
        [FXT_REVERB2] = {-4, 0, 0.75f, 1, 1, 0.5f, 0.2f, 0.2f, 0, 0.33f},
        [FXT_FLANGER] = {0, 0, -2, 1, 4, 60, 0, 0, 0.1f, 0, 0.8f},
        [FXT_RINGMOD] = {0, 60, 0.2f, 1, 0.3f, 0.7f, -72, 70, 1},
        [FXT_GEQ] = {0},
        [FXT_WAVESHAPER] = {-72, 70, 1, 0, 0, -72, 70, 0, 1},
        [FXT_MSTOOL] = {0, -60, 0, -6.63049f, 70, -60, 0, 50.2131f, 70, 0, 0, 0},
        [FXT_RESONATOR] = {-18.6305f, 0.75f, 0.7937005f, 8.038216f, 0.75f, 0.7937005f, 35.90135f, 0.75f, 0.7937005f, 1, 0,
                           1},
        [FXT_TREEMONSTER] = {-24, 0.5f, -60, 70, 0, 0.5f, 0, 1},
        [FXT_CHOW] = {-24, 10, 0, 1},
        [FXT_NEURON] = {0, 0.5f, 0.5f, 1, 0, 70, 0.5f, 0, -2, 0, 0, 0},
        [FXT_EXCITER] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f},
        [FXT_COMBULATOR] = {0, -9, 0.25f, -0.25f, 0.75f, 0, 0.7937005f, 0.7937005f, 0.7937005f, 0.25f, -0.25f, 1}};
    static const uint16_t DX[FXT_N] = {[FXT_ROTARY] = 1u << 4, [FXT_WAVESHAPER] = 3u, [FXT_MSTOOL] = 0x176u,
                                       [FXT_TREEMONSTER] = 0xCu};
    int k;
    if (t < 0 || t >= FXT_N)
        return;
    for (k = 0; k < 12; k++) {
        sfm_patch.v[type_id + FX_P0 + k] = D[t][k], sfm_edited();
        sfm_patch.fl[type_id + FX_P0 + k] = (DX[t] >> k & 1u) ? PF_DEACT : 0;
        sfm_patch.dt[type_id + FX_P0 + k] = (t == FXT_DELAY && k == 2) ? 1u : 0u;   /* the delay's soft clip */
    }
}

/* an Airwindows algorithm's own start values, as Surge gives a newly picked one (its constructor's) */
static void aw_defaults(int type_id, int algo)
{
    const sfm_aw_t *a = sfm_aw_find(algo);
    int k;
    sfm_patch.v[type_id + FX_P0] = (float)algo;
    for (k = 1; k < 12; k++) {
        float d = a && k - 1 < a->np ? a->def[k - 1] : 0.0f;
        if (a && k - 1 == a->int_p)
            d = (float)(int)(d * (float)a->int_max + 0.5f);
        sfm_patch.v[type_id + FX_P0 + k] = d, sfm_patch.fl[type_id + FX_P0 + k] = 0, sfm_patch.dt[type_id + FX_P0 + k] = 0;
    }
    sfm_edited();
}

/* Surge's tempo-synced values (Parameter::bound_value): whole octaves, each also dotted (x 1.5) and triplet (x 4/3);
 * k counts them, three an octave */
#define TS_TRIP 0.4150375f              /* log2(4/3) */
#define TS_DOT 0.5849625f               /* log2(1.5) */
static int ts_index(float v)
{
    float a = f_floor(v), b = f_exp2(v - a);
    return 3 * (int)a + (b > 1.41f ? 2 : b > 1.167f ? 1 : 0);
}
static float ts_value(int k)
{
    int a = k >= 0 ? k / 3 : -((-k + 2) / 3), r = k - 3 * a;
    return (float)a + (r == 2 ? TS_DOT : r == 1 ? TS_TRIP : 0.0f);
}
/* a parameter's tempo sync on or off; on, its value snaps to a note as Surge's does */
static void ts_set(int id, int on)
{
    if (on)
        sfm_patch.fl[id] |= PF_TSYNC, sfm_patch.v[id] = ts_value(ts_index(sfm_patch.v[id]));
    else
        sfm_patch.fl[id] &= (uint8_t)~PF_TSYNC;
}

/* choices left out of a list: the Audio In oscillator (the FM-1 has no input) and the effects not played */
static int hidden(int id, float v)
{
    int i = id >= SC_A && id < SFM_NP ? (id - SC_A) % S_N : -1;
    if (id >= G_FX && id < G_N && (id - G_FX) % FX_N == FX_TYPE)
        return (int)v != FXT_OFF && !sfm_fx_played((int)v);
    if (id >= G_FX && id < G_N && (id - G_FX) % FX_N == FX_P0 && (int)sfm_patch.v[id - FX_P0 + FX_TYPE] == FXT_AIRWIN)
        return !sfm_aw_known((int)v);   /* an Airwindows algorithm not ported */
    if (i >= S_OSC && i < S_OSC + 3 * O_N && (i - S_OSC) % O_N == O_P0 && (int)sfm_patch.v[id - O_P0 + O_TYPE] == OT_ALIAS)
        return (int)v == 9;             /* Alias's AUDIO IN wave */
    return i >= S_OSC && i < S_OSC + 3 * O_N && (i - S_OSC) % O_N == O_TYPE && (int)v == OT_AUDIOIN;
}

static char *src_name(char *d, int src)
{
    if (src >= MS_LFO1 && src < MS_LFO1 + 6)
        return put_int(put(d, "LFO "), src - MS_LFO1 + 1);
    if (src >= MS_SLFO1 && src < MS_SLFO1 + 6)
        return put_int(put(d, "S-LFO "), src - MS_SLFO1 + 1);
    if (src >= MS_CTRL1 && src < MS_CTRL1 + 8)
        return put_int(put(d, "MACRO "), src - MS_CTRL1 + 1);
    switch (src) {
    case MS_AMPEG: return put(d, "AMP EG");
    case MS_FILTEREG: return put(d, "FILTER EG");
    case MS_VELOCITY: return put(d, "VELOCITY");
    case MS_KEYTRACK: return put(d, "KEYTRACK");
    case MS_MODWHEEL: return put(d, "MODWHEEL");
    case MS_AFTERTOUCH: return put(d, "AFTERTOUCH");
    case MS_POLYAT: return put(d, "POLY AT");
    case MS_PITCHBEND: return put(d, "PITCHBEND");
    case MS_BREATH: return put(d, "BREATH");
    case MS_EXPRESSION: return put(d, "EXPRESSION");
    case MS_SUSTAIN: return put(d, "SUSTAIN");
    case MS_RANDOM_BI: case MS_RANDOM_UNI: return put(d, "RANDOM");
    case MS_ALT_BI: case MS_ALT_UNI: return put(d, "ALTERNATE");
    case MS_RELVEL: return put(d, "REL VELOCITY");
    case MS_TIMBRE: return put(d, "TIMBRE");
    default: return put(d, "OTHER");
    }
}

/* a target's section and name: "F1 CUTOFF" */
static char *dst_name(char *d, int id)
{
    int i = id >= SC_A ? (id - SC_A) % S_N : -1;
    if (i < 0)
        d = put(d, "GLOBAL ");
    else if (i >= S_OSC && i < S_OSC + 3 * O_N)
        d = put(put_int(put(d, "OSC"), (i - S_OSC) / O_N + 1), " ");
    else if (i >= S_FILT && i < S_FILT + 2 * F_N)
        d = put(put_int(put(d, "F"), (i - S_FILT) / F_N + 1), " ");
    else if (i >= S_ENV && i < S_ENV + 2 * E_N)
        d = put(d, i < S_ENV + E_N ? "AEG " : "FEG ");
    else if (i >= S_LFO && i < S_LFO + 12 * L_N) {
        int l = (i - S_LFO) / L_N;
        d = put(put_int(put(d, l < 6 ? "LFO" : "SLFO"), l % 6 + 1), " ");
    }
    return put(d, par_of(id).name);
}

static int modable(int id, const par_t *p)
{
    return id >= SC_A && id < SFM_NP && !stepped(p);
}

/* a depth as Surge shows it: in the target's units */
static void fmt_depth(char *d, const par_t *p, float v)
{
    float a = f_abs(v);
    int dec = 2;
    const char *u = "";
    *d++ = v < 0.0f ? '-' : '+';
    switch (p->fmt) {
    case FM_SEMI: case FM_FREQ: dec = 1, u = " ST"; break;
    case FM_SHIFT: a *= 10.0f, dec = 1, u = " HZ"; break;
    case FM_TIME: case FM_RATE: case FM_TSR: case FM_TST: u = " OCT"; break;
    case FM_DB: dec = 1, u = " DB"; break;
    case FM_CENT: dec = 0, u = " CT"; break;
    case FM_PCT: case FM_BIP: case FM_AMP: a *= 100.0f, dec = 1, u = "%"; break;
    default: break;
    }
    put(put_fix(d, a, dec), u);
}

#define MOD_FREE 0xFFFFu
static void mod_free(int i)
{
    sfm_mod_t *m = &sfm_patch.mod[i];
    m->muted = 1;
    m->depth = 0.0f;
    m->dst = MOD_FREE;
    while (sfm_patch.nmod > 0 && sfm_patch.mod[sfm_patch.nmod - 1].dst == MOD_FREE)
        sfm_patch.nmod--;
}

/* a routing of src to id added (depth 0) in the first free place: its number, -1 no room */
static int mod_add(int src, int id, int sc)
{
    sfm_mod_t *m;
    int i;
    for (i = 0; i < sfm_patch.nmod && sfm_patch.mod[i].dst != MOD_FREE; i++)
        ;
    if (i >= SFM_NMOD)
        return -1;
    m = &sfm_patch.mod[i];
    m->depth = 0.0f, m->src = (uint8_t)src, m->src_index = 0, m->src_scene = (uint8_t)sc, m->muted = 0;
    m->dst = (uint16_t)id;              /* (the place is the engine's once nmod covers it and sfm_touch) */
    if (i == sfm_patch.nmod)
        sfm_patch.nmod++;
    return i;
}

/* oscillator parameter k of id's scene parameter, -1 not an oscillator's */
static int osc_par(int id)
{
    int i = id >= SC_A && id < SFM_NP ? (id - SC_A) % S_N : -1;
    return i >= S_OSC && i < S_OSC + 3 * O_N ? (i - S_OSC) % O_N : -1;
}

/* parameter id made v, with what goes with it: a new type's defaults, notes let go, the render's tables */
static void par_set(int id, float v)
{
    if (v == sfm_patch.v[id])
        return;
    if (id >= G_FX && id < G_N && (id - G_FX) % FX_N == FX_TYPE) {
        fx_defaults(id, (int)v);    /* a new effect: Surge's defaults for it */
        if ((int)v == FXT_AIRWIN) { /* (Airwindows: the first algorithm SurgeFM plays) */
            int i, lo = 999;
            for (i = 0; i < sfm_aw_n; i++)
                lo = sfm_aw_algos[i].id < lo ? sfm_aw_algos[i].id : lo;
            aw_defaults(id, lo);
        }
    }
    if (id >= G_FX && id < G_N && (id - G_FX) % FX_N == FX_P0 &&
        (int)sfm_patch.v[id - FX_P0 + FX_TYPE] == FXT_AIRWIN)
        aw_defaults(id - FX_P0 + FX_TYPE, (int)v);   /* another algorithm: its own start values */
    if (osc_par(id) == O_TYPE && (int)v == OT_STRING && (int)sfm_patch.v[id] != OT_STRING) {
        static const float sd[7] = {0.0f, 1.0f, 0.95f, 0.95f, 0.1f, 0.0f, 0.0f};
        int k;                      /* a new String: Surge's defaults (StringOscillator.cpp init_default_values;
                                       its deform types choose the sinc and the fixed filters) */
        for (k = 0; k < 7; k++)
            sfm_patch.v[id - O_TYPE + O_P0 + k] = sd[k], sfm_patch.fl[id - O_TYPE + O_P0 + k] = 0,
            sfm_patch.dt[id - O_TYPE + O_P0 + k] = 0;
        sfm_patch.dt[id - O_TYPE + O_P1] = 2u | 32u, sfm_patch.dt[id - O_TYPE + O_P6] = 64u;
    }
    if (osc_par(id) == O_TYPE && (int)v == OT_TWIST && (int)sfm_patch.v[id] != OT_TWIST) {
        static const float td[7] = {0.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f};
        int k;                      /* a new Twist: Surge's defaults (TwistOscillator.cpp init_default_values: its
                                       LPG off, its aux mix mono) */
        for (k = 0; k < 7; k++)
            sfm_patch.v[id - O_TYPE + O_P0 + k] = td[k], sfm_patch.fl[id - O_TYPE + O_P0 + k] = 0,
            sfm_patch.dt[id - O_TYPE + O_P0 + k] = 0;
        sfm_patch.fl[id - O_TYPE + O_P5] = PF_DEACT;
    }
    if (osc_par(id) == O_TYPE && (int)v == OT_ALIAS && (int)sfm_patch.v[id] != OT_ALIAS) {
        static const float ad[7] = {0.0f, 0.0f, 0.0f, 0.5f, 8.0f, 0.2f, 1.0f};
        int k;                      /* a new Alias: Surge's defaults (AliasOscillator.cpp init_default_values): at another
                                       type's near 0 its BITS are 1, silent */
        for (k = 0; k < 7; k++)
            sfm_patch.v[id - O_TYPE + O_P0 + k] = ad[k], sfm_patch.fl[id - O_TYPE + O_P0 + k] = 0,
            sfm_patch.dt[id - O_TYPE + O_P0 + k] = 0;
    }
    if (id >= SC_A && (id - SC_A) % S_N == S_POLYMODE)
        sfm_all_off();              /* (a note latched, or held in another mode: let go) */
    sfm_patch.v[id] = v;            /* one float: the render reads it at its next block */
    sfm_edited();
    if (structural(id))
        sfm_touch();
}

/* ---------------------------------------------------------------- one edit from the web editor (SysEx 12)
 * A number, 32 bits, a byte and 16 bits:
 *   0 .. SFM_NP-1      a parameter: its value (a float's bits), its flags (PF_*), its deform type
 *   ED_MOD + target    a routing: its depth; ED_DEL or ED_MUTE; source | output << 6 | the source's scene << 10
 *   ED_SEQ + 32 * (scene * 12 + LFO) + k    k 0..15 a step; ED_LOOP start | end << 8; ED_TRIG the trigger masks
 *   ED_MACRO + i       a macro: its value; 1 when it is bipolar
 * 0 done, 2 refused. The page makes the same edit with this same code, so the two stay alike. */
#define ED_MOD 0x1000
#define ED_SEQ 0x1800
#define ED_MACRO 0x1C00
enum { ED_LOOP = 16, ED_TRIG = 17 };
enum { ED_DEL = 1, ED_MUTE = 2 };
SFM_COLD static int ed_set(int id, uint32_t bits, int fl, int dt)
{
    union { uint32_t u; float f; } x;
    float v;
    x.u = bits;
    v = x.f;
    if (id >= ED_SEQ && id < ED_SEQ + 24 * 32) {
        sfm_seq_t *q = &sfm_patch.seq[(id - ED_SEQ) / 384][(id - ED_SEQ) / 32 % 12];
        int k = id & 31, a = dt & 0xFF, b = dt >> 8;
        if (k == ED_TRIG)
            q->trigmask = bits, q->trigmask_hi = (uint16_t)dt;
        else if (k == ED_LOOP && a <= b && b < 16)
            q->loop_start = (int8_t)a, q->loop_end = (int8_t)b;
        else if (k < 16 && v >= -1.0f && v <= 1.0f)
            q->steps[k] = v;
        else
            return 2;
        if (k == ED_TRIG)
            sfm_touch();
        return 0;
    }
    if (!(v >= -200.0f && v <= 200.0f) && id != G_FX_DISABLE)   /* (nor NaN) */
        return 2;
    if (id >= ED_MACRO && id < ED_MACRO + 8) {
        id -= ED_MACRO;
        sfm_patch.macro_bip = (uint8_t)((sfm_patch.macro_bip & ~(1u << id)) | (uint32_t)(fl & 1) << id);
        sfm_macro(id, v);
        return 0;
    }
    if (id >= ED_MOD && id < ED_MOD + SFM_NP) {
        int src = dt & 63, ix = dt >> 6 & 15, sc = dt >> 10 & 1, i;
        par_t p = par_of(id -= ED_MOD);
        if (src == MS_ORIGINAL || src >= MS_N || ((fl & ED_DEL) == 0 && stepped(&p)))
            return 2;
        for (i = 0; i < sfm_patch.nmod; i++) {
            const sfm_mod_t *m = &sfm_patch.mod[i];
            if (m->dst == id && m->src == src && m->src_index == ix && (id >= G_N || m->src_scene == sc))
                break;
        }
        if (i == sfm_patch.nmod)
            i = (fl & ED_DEL) ? -1 : mod_add(src, id, sc);
        if (i < 0)
            return 2;
        if (fl & ED_DEL)
            mod_free(i);
        else
            sfm_patch.mod[i].src_index = (uint8_t)ix, sfm_patch.mod[i].depth = v,
            sfm_patch.mod[i].muted = (uint8_t)((fl & ED_MUTE) != 0);
        sfm_touch();
        return 0;
    }
    if (id < 0 || id >= SFM_NP)
        return 2;
    if (id == G_FX_DISABLE) {
        if (!(v >= 0.0f && v < 65536.0f))
            return 2;
    } else {
        par_t p = par_of(id);
        if (p.name[0] == '-')
            return 2;
        if (stepped(&p))
            v = (float)(int)(f_clamp(v, p.lo, p.hi) + (v < 0.0f ? -0.5f : 0.5f));
        if (hidden(id, v))
            return 2;
    }
    if (sfm_patch.fl[id] != (uint8_t)fl || sfm_patch.dt[id] != (uint16_t)dt)
        sfm_patch.fl[id] = (uint8_t)fl, sfm_patch.dt[id] = (uint16_t)dt, sfm_edited(), sfm_touch();
    par_set(id, v);
    return 0;
}

/* The patch's values as one number, a sum over them in any order: the page compares its copy's changes with the
 * FM-1's, and reads the patch again when a knob moved there */
static uint32_t ed_mix(uint32_t i, uint32_t x)
{
    x = (x ^ x >> 15) * 0x2C1B3C6Du + i;
    x = (x ^ x >> 12) * 0x297A2D39u;
    return x ^ x >> 15;
}
/* a value, in thousandths: one read back from a .fxp's text may differ in its float's last bit */
static uint32_t ed_mil(uint32_t i, float v)
{
    return ed_mix(i, (uint32_t)(int32_t)(v * 1000.0f + (v < 0.0f ? -0.5f : 0.5f)));
}
SFM_COLD static uint32_t ed_hash(void)
{
    uint32_t h = 0;
    int i, k;
    for (i = 0; i < SFM_NP; i++) {
        h += ed_mil((uint32_t)i, sfm_patch.v[i]) + ed_mix((uint32_t)i + 0x1000u, sfm_patch.fl[i] | (uint32_t)sfm_patch.dt[i] << 8);
    }
    for (i = 0; i < sfm_patch.nmod; i++) {
        const sfm_mod_t *m = &sfm_patch.mod[i];
        if (m->dst < SFM_NP)
            h += ed_mil(m->dst | (uint32_t)m->src << 12 | (uint32_t)m->src_index << 20 | (uint32_t)m->muted << 28, m->depth);
    }
    for (i = 0; i < 24; i++) {
        const sfm_seq_t *q = &sfm_patch.seq[i / 12][i % 12];
        for (k = 0; k < 16; k++)
            h += ed_mil(0x2000u + (uint32_t)(32 * i + k), q->steps[k]);
        h += ed_mix(0x3000u + (uint32_t)i, (uint32_t)(q->loop_start | q->loop_end << 8));
    }
    for (i = 0; i < 8; i++)
        h += ed_mil(0x4000u + (uint32_t)i, sfm_patch.macro[i]);
    return h;
}
