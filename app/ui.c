/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's pages, controls and drawing (part of app.c's unity build), in Surge XT's colours and words. */

/* ================================================================ pages: rows of four parameters */
#define GLB(i) (0x4000 | (i))           /* a global parameter (else a scene's, by its number in the scene) */
#define ARPE(i) (0x2000 | (i))          /* an arpeggiator setting (par.h ID_ARP) */
#define WTE(o) (0x1000 | (o))           /* a Wavetable oscillator's TABLE (par.h ID_WT) */
#define TSE(i) (0x0800 | (i))           /* SYNC: the tempo sync of the scene's parameter i (par.h ID_TS) */
#define NONE_ (-1)
#define MAXROWS 6

typedef struct {
    int16_t p[MAXROWS][4];
    uint8_t rows;
} rows_t;

/* each page's button (its LED); HOME has two: the preset list and the Perform page */
static const uint8_t PB[NPG] = {B_HOME, B_SEL, B_GLO, B_FX, B_ENV, B_LFO, B_GLO, B_SAVE, B_EDIT, B_FX, B_ARP, B_SAVE,
                                B_HOME, B_SEQ};

/* the pages with no rows of four parameters */
static int list_page(int pg)
{
    return pg == PG_BROWSE || pg == PG_SAVE || pg == PG_MODS || pg == PG_WTS || pg == PG_PERF || pg == PG_STEP;
}

/* a knob's speed: the time between its detents sets how far each one goes, from 1 (slow, the finest step) to 32 */
static float knob_speed(int en, int32_t d)
{
    uint32_t now = plat_ms(), per = (now - ui.enc_at[en]) / (uint32_t)(d < 0 ? -d : d);
    ui.enc_at[en] = now;
    return per >= 100u ? 1.0f : per >= 60u ? 2.0f : per >= 40u ? 4.0f : per >= 25u ? 8.0f : per >= 15u ? 16.0f : 32.0f;
}
#define FINE_STEP (1.0f / 400.0f)       /* a slow detent: this much of a parameter's range */
#define FAV_MS 4000u                    /* after a save, SAVE again within this: a favourite */
#define HOLD_MS 600u                    /* EDIT or SEQ held this long on its own page: its long press */

static int page_subs(int pg)
{
    switch (pg) {
    case PG_OSC: return 3;
    case PG_FILT: return 2;
    case PG_ENV: return 2;
    case PG_LFO: return 12;
    case PG_FX: return 16;
    default: return 1;
    }
}

static rows_t page_rows(int pg, int sub)
{
    rows_t r;
    int i, j;
    for (i = 0; i < MAXROWS; i++)
        for (j = 0; j < 4; j++)
            r.p[i][j] = NONE_;
    r.rows = 1;
    switch (pg) {
    case PG_OSC: {
        int b = S_OSC + sub * O_N;
        static const int8_t o[3][4] = {{O_TYPE, O_OCTAVE, O_PITCH, O_KEYTRACK}, {O_P0, O_P1, O_P2, O_P3},
                                       {O_P4, O_P5, O_P6, O_RETRIGGER}};
        for (i = 0; i < 3; i++)
            for (j = 0; j < 4; j++)
                r.p[i][j] = (int16_t)(b + o[i][j]);
        r.rows = 3;
        if (SFM_OSC_TABLE((int)sfm_patch.v[SFM_SC(ui.scene) + b + O_TYPE]))
            r.p[3][0] = (int16_t)WTE(sub), r.rows = 4;   /* its table */
        break;
    }
    case PG_MIX:                        /* SELECT: a source (osc 1-3, the rings, noise); K1-K4 its level, mute, solo,
                                         * route (the pre-filter gain and the noise's colour: GLO's last row) */
        for (i = 0; i < MX_NSRC; i++)
            for (j = 0; j < 4; j++)
                r.p[i][j] = (int16_t)(S_MIX + i * MX_N + (j == 0 ? MX_LEVEL : j == 1 ? MX_MUTE : j == 2 ? MX_SOLO : MX_ROUTE));
        r.rows = MX_NSRC;
        break;
    case PG_FILT: {
        int b = S_FILT + sub * F_N;
        r.p[0][0] = (int16_t)(b + F_TYPE), r.p[0][1] = (int16_t)(b + F_SUBTYPE), r.p[0][2] = (int16_t)(b + F_CUTOFF);
        r.p[0][3] = (int16_t)(b + F_RESO);
        r.p[1][0] = (int16_t)(b + F_ENVMOD), r.p[1][1] = (int16_t)(b + F_KEYTRACK);
        if (sub)
            r.p[1][2] = S_F2_OFFSET, r.p[1][3] = S_F2_LINKRESO;
        r.p[2][0] = S_FB_CONFIG, r.p[2][1] = S_FEEDBACK, r.p[2][2] = S_F_BALANCE, r.p[2][3] = S_LOWCUT;
        r.p[3][0] = S_WS_TYPE, r.p[3][1] = S_WS_DRIVE;
        r.rows = 4;
        break;
    }
    case PG_ENV: {
        int b = S_ENV + sub * E_N;
        r.p[0][0] = (int16_t)(b + E_A), r.p[0][1] = (int16_t)(b + E_D), r.p[0][2] = (int16_t)(b + E_S);
        r.p[0][3] = (int16_t)(b + E_R);
        r.p[1][0] = (int16_t)(b + E_AS), r.p[1][1] = (int16_t)(b + E_DS), r.p[1][2] = (int16_t)(b + E_RS);
        r.p[1][3] = (int16_t)(b + E_MODE);
        r.rows = 2;
        if (!sub) {
            r.p[2][0] = S_VCA_LEVEL, r.p[2][1] = S_VCA_VELSENSE;
            r.rows = 3;
        }
        break;
    }
    case PG_LFO: {
        int b = S_LFO + sub * L_N;
        static const int8_t l[4][4] = {{L_SHAPE, L_RATE, L_MAG, L_DEFORM}, {L_PHASE, L_TRIG, L_UNI, -2},
                                       {L_DELAY, L_ATTACK, L_HOLD, L_DECAY}, {L_SUSTAIN, L_RELEASE, -1, -1}};
        for (i = 0; i < 4; i++)
            for (j = 0; j < 4; j++)
                r.p[i][j] = l[i][j] == -2 ? (int16_t)TSE(b + L_RATE)   /* SYNC: the rate's tempo sync */
                            : l[i][j] < 0 ? NONE_ : (int16_t)(b + l[i][j]);
        r.rows = (int)sfm_patch.v[SFM_SC(ui.scene) + b + L_SHAPE] == LT_STEPSEQ ? 5 : 4;   /* the fifth: its steps */
        break;
    }
    case PG_FX: {                       /* slot sub: its type (a send's levels, the bypass), then its twelve */
        int b = G_FX + sub * FX_N, k, kind = sub & 7;
        r.p[0][0] = GLB(b + FX_TYPE), r.p[0][3] = GLB(G_FX_BYPASS);
        if (kind == 4 || kind == 5) {
            int n = (kind - 4) + (sub >= 8 ? 2 : 0);
            r.p[0][1] = (int16_t)(S_SEND1 + n), r.p[0][2] = GLB(G_VOLUME_FX1 + n);
        }
        for (k = 0; k < 12; k++)
            r.p[1 + k / 4][k % 4] = GLB(b + FX_P0 + k);
        r.rows = 4;
        break;
    }
    case PG_ARP:
        for (j = 0; j < 8; j++)
            r.p[j / 4][j % 4] = (int16_t)(ARPE(j));
        r.rows = 2;
        break;
    case PG_GLO:
        r.p[0][0] = S_POLYMODE, r.p[0][1] = S_PORTA, r.p[0][2] = S_OCTAVE, r.p[0][3] = S_PITCH;
        if ((int)sfm_patch.v[SFM_SC(ui.scene) + S_POLYMODE] == PM_POLY)   /* poly: its voices first, pitch below */
            r.p[0][3] = GLB(G_POLYLIMIT);
        r.p[1][0] = S_VOLUME, r.p[1][1] = S_PAN, r.p[1][2] = S_PAN2, r.p[1][3] = S_DRIFT;
        r.p[2][0] = S_FM_SWITCH, r.p[2][1] = S_FM_DEPTH, r.p[2][2] = S_PBRANGE_UP, r.p[2][3] = S_PBRANGE_DN;
        r.p[3][0] = GLB(G_VOLUME), r.p[3][1] = GLB(G_SCENEMODE), r.p[3][2] = GLB(G_SPLITKEY);
        r.p[3][3] = r.p[0][3] == S_PITCH ? GLB(G_POLYLIMIT) : S_PITCH;
        r.p[4][0] = S_KTRKROOT, r.p[4][1] = S_LEVEL_PFG, r.p[4][2] = S_NOISECOL;
        /* the tempo (the arpeggiator's settings, the same as its page's): it times the patch's tempo-synced LFOs,
         * envelopes and effects too */
        r.p[5][0] = (int16_t)ARPE(ARP_TEMPO), r.p[5][1] = (int16_t)ARPE(ARP_CLOCK);
        r.rows = 6;
        break;
    default:
        break;
    }
    return r;
}

/* a page entry's number in sfm_patch_t */
static int entry_id(int e)
{
    if (e < 0)
        return -1;
    if (e & 0x4000)
        return e & 0x3FFF;
    if (e & 0x2000)
        return ID_ARP + (e & 0xFF);
    if (e & 0x1000)
        return ID_WT + (e & 3);
    if (e & 0x0800)
        return ID_TS + SFM_SC(ui.scene) + (e & 0x7FF);
    return SFM_SC(ui.scene) + e;
}

/* ================================================================ text */
static int ui_eq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}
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

/* the name of a patch that uses the table like w (the playing bank's first, else a user slot's), "" none */
static const char *wt_user_name(const sfm_wt_t *w)
{
    uint32_t i, n, c[6];
    int s, k;
    const char *nm, *ct;
    for (i = 0; i < bank_n; i++) {
        const uint8_t *p = bank_patch(i, &n);
        if (p && sfm_patch_wt_crcs(p, n, c))
            for (k = 0; k < 6; k++)
                if (c[k] == w->crc) {
                    packed_names(p, n, &nm, &ct);
                    return nm;
                }
    }
    for (s = 0; s < SFM_USER_N; s++) {
        const uint8_t *p = user_name[s][0] && user_obj(s / 2) ? user_half(s, &n) : 0;
        if (p && sfm_patch_wt_crcs(p, n, c))
            for (k = 0; k < 6; k++)
                if (c[k] == w->crc)
                    return user_name[s];
    }
    return "";
}

/* ================================================================ the wavetable picker
 * TABLE, a Wavetable oscillator's last row, picks from wt_walk's list (the banks' tables, then the user store's).
 * Once it rests WT_REST ms, the patch playing loads again with that table (a copy of it: the render parks, sfm_poll
 * builds the table, the patch comes back). Nothing reads the tables live meanwhile. */
#define WT_REST 150u
static struct {
    int on, sc, o, at;                  /* a pick waiting: place at for scene sc's oscillator o */
    uint32_t due;
} wtp;
static float wt_v, ts_v;

static int wt_count(void) { return -1 - wt_walk(-1, 0, 0); }

/* the place of scene sc's oscillator o's table in the list (a pick waiting: its), -1 none */
static int wt_place(int sc, int o)
{
    sfm_wt_t w;
    if (wtp.on && wtp.sc == sc && wtp.o == o)
        return wtp.at;
    w = sfm_patch.wt[sc][o];
    o = w.crc ? wt_walk(-1, &w, 0) : -1;
    return o < 0 ? -1 : o;
}

static void wt_ask(int sc, int o, int at)
{
    wtp.on = 1, wtp.sc = sc, wtp.o = o, wtp.at = at, wtp.due = plat_ms() + WT_REST;
    ui.dirty_main = ui.dirty_foot = 1;
}

static void wt_turn(int o, int32_t d)
{
    int n = wt_count(), at = wt_place(ui.scene, o);
    if (n < 1) {
        app_say("NO WAVETABLES", "NO BANK HAS ONE");
        return;
    }
    at = at < 0 ? (d > 0 ? 0 : n - 1) : at + (int)d;
    wt_ask(ui.scene, o, at < 0 ? 0 : at >= n ? n - 1 : at);
}

/* from app_frame: a pick that has rested, loaded */
static void wt_poll(void)
{
    sfm_wt_t w;
    uint32_t g;
    int sc, o;
    if (!wtp.on || (int32_t)(plat_ms() - wtp.due) < 0 || !sfm_loaded() || sfm_parked() || rx.on || cb.on)
        return;                         /* (a load under way: later) */
    if (wt_walk(wtp.at, 0, &w) < 0) {
        wtp.on = 0;
        return;
    }
    g = sfm_gen();
    stage = sfm_patch;
    if (g != sfm_gen() || !sfm_loaded())
        return;                         /* (not whole: again) */
    wtp.on = 0;
    for (sc = 0; sc < 2; sc++)          /* the other tables from flash again (none from the arena) */
        for (o = 0; o < 3; o++) {
            sfm_wt_t *t = &stage.wt[sc][o];
            if (!t->crc || (sc == wtp.sc && o == wtp.o))
                continue;
            if (!wt_in(bank, bank_len, t) && !wt_in(factory_bank, sizeof factory_bank, t) && !uwt_find(t)) {
                app_say("SAVE IT FIRST", "A TABLE IS NOT KEPT YET");
                return;
            }
        }
    stage.wt[wtp.sc][wtp.o] = w;
    sfm_patch_limits(&stage);
    sfm_load(&stage);
    ui.dirty_main = ui.dirty_foot = 1;
}

/* the table on screen (a pick waiting: its): its place, size, frames and a patch that uses it */
static int wt_info(int sc, int o, sfm_wt_t *w, const char **who)
{
    static uint32_t crc;
    static char nm[32];
    int at = wt_place(sc, o), k;
    if (at < 0 || wt_walk(at, 0, w) < 0)
        return -1;
    if (w->crc != crc) {
        const char *s = wt_user_name(w);
        for (k = 0; s[k] && k < 31; k++)
            nm[k] = s[k];
        nm[k] = 0;
        crc = w->crc;
    }
    *who = nm;
    return at;
}

/* an entry's value: the patch's, or an arpeggiator setting */
static float *pv(int id)
{
    if (id >= ID_WT) {
        int a = wt_place(ui.scene, id - ID_WT);
        wt_v = a < 0 ? 0.0f : (float)a;
        return &wt_v;
    }
    if (id >= ID_TS) {                  /* SYNC: on or off */
        ts_v = (sfm_patch.fl[id - ID_TS] & PF_TSYNC) ? 1.0f : 0.0f;
        return &ts_v;
    }
    return id >= ID_ARP ? &arp_v[id - ID_ARP] : &sfm_patch.v[id];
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
    if (i >= S_OSC && i < S_OSC + 3 * O_N && (i - S_OSC) % O_N == O_P0 && (int)*pv(id - O_P0 + O_TYPE) == OT_ALIAS)
        return (int)v == 9;             /* Alias's AUDIO IN wave */
    return i >= S_OSC && i < S_OSC + 3 * O_N && (i - S_OSC) % O_N == O_TYPE && (int)v == OT_AUDIOIN;
}

static void edit(int e, int32_t d, float sp)
{
    int id = entry_id(e);
    par_t p;
    float v, step;
    if (id < 0)
        return;
    if (id >= ID_WT) {
        wt_turn(id - ID_WT, d);
        return;
    }
    if (id >= ID_TS) {                  /* SYNC: clockwise on, anticlockwise off */
        if ((d > 0) != ((sfm_patch.fl[id - ID_TS] & PF_TSYNC) != 0)) {
            ts_set(id - ID_TS, d > 0);
            sfm_edited();
            ui.dirty_main = ui.dirty_foot = 1;
        }
        return;
    }
    p = par_of(id);
    v = *pv(id);
    if (p.fmt == FM_TSR || p.fmt == FM_TST) {   /* tempo-synced: a note a detent (faster when quick) */
        int k = ts_index(v) + d * (sp > 3.0f ? 3 : 1);
        while (ts_value(k) > p.hi + 1e-4f)
            k--;
        while (ts_value(k) < p.lo - 1e-4f)
            k++;
        v = ts_value(k), step = 0.0f;   /* (the note itself: no step below) */
    } else if (stepped(&p)) {           /* a choice or a whole number: 1 a detent; a wide range faster when quick */
        float most = (float)(int)((p.hi - p.lo) * (1.0f / 24.0f));
        step = sp < most ? sp : most;
        step = step < 1.0f ? 1.0f : (float)(int)step;
        v = (float)(int)(v + (v < 0.0f ? -0.5f : 0.5f));
    } else {
        step = (p.hi - p.lo) * FINE_STEP * sp;
    }
    v = f_clamp(v + (float)d * step, p.lo, p.hi);
    while (hidden(id, v)) {             /* a choice the FM-1 cannot play: the next one */
        float w = f_clamp(v + (d < 0 ? -1.0f : 1.0f), p.lo, p.hi);
        if (w == v) {
            v = *pv(id);
            break;
        }
        v = w;
    }
    if (id >= ID_ARP) {                 /* the arpeggiator: the render's copy, and kept with the settings */
        if (v != *pv(id)) {
            *pv(id) = v;
            arp_apply();
            settings_touch();
            ui.dirty_main = ui.dirty_foot = 1;
        }
        return;
    }
    if (v != sfm_patch.v[id]) {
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
        if (id >= SC_A && (id - SC_A) % S_N >= S_OSC && (id - SC_A) % S_N < S_OSC + 3 * O_N &&
            ((id - SC_A) % S_N - S_OSC) % O_N == O_TYPE && (int)v == OT_STRING && (int)sfm_patch.v[id] != OT_STRING) {
            static const float sd[7] = {0.0f, 1.0f, 0.95f, 0.95f, 0.1f, 0.0f, 0.0f};
            int k;                      /* a new String: Surge's defaults (StringOscillator.cpp init_default_values;
                                           its deform types choose the sinc and the fixed filters) */
            for (k = 0; k < 7; k++)
                sfm_patch.v[id - O_TYPE + O_P0 + k] = sd[k], sfm_patch.fl[id - O_TYPE + O_P0 + k] = 0,
                sfm_patch.dt[id - O_TYPE + O_P0 + k] = 0;
            sfm_patch.dt[id - O_TYPE + O_P1] = 2u | 32u, sfm_patch.dt[id - O_TYPE + O_P6] = 64u;
        }
        if (id >= SC_A && (id - SC_A) % S_N >= S_OSC && (id - SC_A) % S_N < S_OSC + 3 * O_N &&
            ((id - SC_A) % S_N - S_OSC) % O_N == O_TYPE && (int)v == OT_TWIST && (int)sfm_patch.v[id] != OT_TWIST) {
            static const float td[7] = {0.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f};
            int k;                      /* a new Twist: Surge's defaults (TwistOscillator.cpp init_default_values: its
                                           LPG off, its aux mix mono) */
            for (k = 0; k < 7; k++)
                sfm_patch.v[id - O_TYPE + O_P0 + k] = td[k], sfm_patch.fl[id - O_TYPE + O_P0 + k] = 0,
                sfm_patch.dt[id - O_TYPE + O_P0 + k] = 0;
            sfm_patch.fl[id - O_TYPE + O_P5] = PF_DEACT;
        }
        if (id >= SC_A && (id - SC_A) % S_N == S_POLYMODE)
            sfm_all_off();              /* (a note latched, or held in another mode: let go) */
        sfm_patch.v[id] = v;            /* one float: the render reads it at its next block */
        sfm_edited();
        if (structural(id))
            sfm_touch();
        if (id == G_SCENE_ACTIVE)
            ui.scene = (int)v == 1;
        if (id >= SC_A && (id - SC_A) % S_N >= S_OSC && (id - SC_A) % S_N < S_OSC + 3 * O_N &&
            ((id - SC_A) % S_N - S_OSC) % O_N == O_TYPE && SFM_OSC_TABLE((int)v)) {
            int sc = id >= SC_B, o = ((id - SC_A) % S_N - S_OSC) / O_N;
            if (!sfm_patch.wt[sc][o].crc && wt_count() > 0)
                wt_ask(sc, o, 0);       /* a Wavetable with no table: the first */
        }
        ui.dirty_main = ui.dirty_foot = 1;
    }
    ui.ov_e = e, ui.ov_mac = -1, ui.ov_mr = 0, ui.ov_until = plat_ms() + 1000u;   /* the value overlay */
    ui.dirty_main = 1;
}

/* ================================================================ modulation (Surge's routings: source, target, depth)
 * REC arms a source (the LFO or envelope on screen, else the last one; ALGO picks another) and K1-K4 then set its
 * depth on the page's four, in the target's units as Surge's; a depth turned back to 0 removes the routing. SEQ lists
 * the routings. A removed routing leaves its place (dst SFM_NP .. : skipped by the engine and not saved) for the
 * next, so the render's tables (sfm_touch) never see entries move. */
#define MOD_FREE 0xFFFFu
static const uint8_t MSRC[] = {MS_LFO1, MS_LFO1 + 1, MS_LFO1 + 2, MS_LFO1 + 3, MS_LFO1 + 4, MS_LFO1 + 5,
                               MS_SLFO1, MS_SLFO1 + 1, MS_SLFO1 + 2, MS_SLFO1 + 3, MS_SLFO1 + 4, MS_SLFO1 + 5,
                               MS_AMPEG, MS_FILTEREG, MS_VELOCITY, MS_KEYTRACK, MS_MODWHEEL, MS_AFTERTOUCH,
                               MS_PITCHBEND, MS_CTRL1, MS_CTRL1 + 1, MS_CTRL1 + 2, MS_CTRL1 + 3, MS_CTRL1 + 4,
                               MS_CTRL1 + 5, MS_CTRL1 + 6, MS_CTRL1 + 7, MS_BREATH, MS_EXPRESSION, MS_RANDOM_BI,
                               MS_ALT_BI, MS_RELVEL};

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

/* the routing of src (this scene's, for a scene source) to id, -1 none */
static int mod_find(int src, int id)
{
    int i;
    for (i = 0; i < sfm_patch.nmod; i++) {
        const sfm_mod_t *m = &sfm_patch.mod[i];
        if (m->dst == id && m->src == src && m->src_index == 0)
            return i;
    }
    return -1;
}

/* the sums of the positive and of the negative depths on id (shown on its slider) */
static void mod_span(int id, float *up, float *dn)
{
    int i;
    *up = *dn = 0.0f;
    for (i = 0; i < sfm_patch.nmod; i++) {
        const sfm_mod_t *m = &sfm_patch.mod[i];
        if (m->dst != id || m->muted)
            continue;
        if (m->depth > 0.0f)
            *up += m->depth;
        else
            *dn -= m->depth;
    }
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

static void mod_free(int i)
{
    sfm_mod_t *m = &sfm_patch.mod[i];
    m->muted = 1;
    m->depth = 0.0f;
    m->dst = MOD_FREE;
    while (sfm_patch.nmod > 0 && sfm_patch.mod[sfm_patch.nmod - 1].dst == MOD_FREE)
        sfm_patch.nmod--;
}

/* K1-K4 with REC: the armed source's depth on the page entry e */
static void mod_edit(int e, int32_t d, float sp)
{
    int id = entry_id(e), i;
    par_t p;
    float step;
    sfm_mod_t *m;
    if (id < 0)
        return;
    p = par_of(id);
    if (!modable(id, &p)) {
        app_say("NOT MODULATABLE", p.name);
        return;
    }
    step = (p.hi - p.lo) * FINE_STEP * sp;
    i = mod_find(ui.mod_src, id);
    if (i < 0) {
        for (i = 0; i < sfm_patch.nmod && sfm_patch.mod[i].dst != MOD_FREE; i++)
            ;
        if (i >= SFM_NMOD) {
            app_say("NO ROOM", "128 ROUTINGS ALREADY");
            return;
        }
        m = &sfm_patch.mod[i];
        m->depth = 0.0f, m->src = (uint8_t)ui.mod_src, m->src_index = 0, m->src_scene = (uint8_t)ui.scene;
        m->muted = 0;
        m->dst = (uint16_t)id;          /* (the place is the engine's once nmod covers it and sfm_touch) */
        if (i == sfm_patch.nmod)
            sfm_patch.nmod++;
    }
    m = &sfm_patch.mod[i];
    m->depth = f_clamp(m->depth + (float)d * step, p.lo - p.hi, p.hi - p.lo);
    if (f_abs(m->depth) < 0.5f * step)
        mod_free(i);
    sfm_touch();
    ui.ov_e = e, ui.ov_mac = -1, ui.ov_mr = 0, ui.ov_until = plat_ms() + 1000u;
    ui.dirty_main = ui.dirty_foot = 1;
}

/* the Perform page's knob j: macro j (or j + 4), 0..1; a bipolar one -1..1 in as many clicks */
static void macro_edit(int j, int32_t d, float sp)
{
    int i = j + 4 * ui.mbank;
    sfm_macro(i, sfm_patch.macro[i] + (float)d * FINE_STEP * sp * (sfm_patch.macro_bip >> i & 1 ? 2.0f : 1.0f));
    ui.ov_e = -1, ui.ov_mac = i, ui.ov_mr = 0, ui.ov_until = plat_ms() + 1000u;
    ui.dirty_main = ui.dirty_foot = 1;
}

/* the targets of macro i: their number; the first's name in d (d may be 0) */
static int macro_targets(int i, char *d)
{
    int k, n = 0;
    for (k = 0; k < sfm_patch.nmod; k++) {
        const sfm_mod_t *t = &sfm_patch.mod[k];
        if (t->src != MS_CTRL1 + i || t->dst == MOD_FREE || t->dst >= SFM_NP)
            continue;
        if (!n++ && d)
            dst_name(d, t->dst);
    }
    return n;
}

/* macro i's name: Surge's label, else MACRO n */
static const char *macro_name(int i, char *d)
{
    const char *l = sfm_patch.macro_label[i];
    if (l[0] && !(l[0] == '-' && !l[1]))
        return l;
    put_int(put(d, "MACRO "), i + 1);
    return d;
}

/* REC: the source on screen armed (an LFO's page: that LFO; an envelope's: that envelope) */
static void mod_arm(void)
{
    if (ui.page == PG_LFO)
        ui.mod_src = ui.sub[PG_LFO] < 6 ? MS_LFO1 + ui.sub[PG_LFO] : MS_SLFO1 + ui.sub[PG_LFO] - 6;
    else if (ui.page == PG_ENV)
        ui.mod_src = ui.sub[PG_ENV] ? MS_FILTEREG : MS_AMPEG;
    else if (!ui.mod_src)
        ui.mod_src = MS_LFO1;
}

static void mod_next_src(int d)
{
    int n = (int)sizeof MSRC, k;
    for (k = 0; k < n && MSRC[k] != ui.mod_src; k++)
        ;
    ui.mod_src = MSRC[(((k == n ? 0 : k) + d) % n + n) % n];
    ui.dirty_main = ui.dirty_foot = ui.dirty_top = 1;
}

/* the routing list: this scene's targets and the globals */
static int mod_l[SFM_NMOD];            /* the routings shown (mods_list's), shared by their users */
static int mods_list(int *out)
{
    int i, n = 0;
    for (i = 0; i < sfm_patch.nmod; i++) {
        int dst = sfm_patch.mod[i].dst;
        if (dst == MOD_FREE)
            continue;
        if (dst >= SC_A && (dst >= SC_B) != ui.scene)
            continue;
        out[n++] = i;
    }
    return n;
}

/* EDIT's page: the routings of the scene shown, then "+ NEW". K1 (or SELECT) the row, K2 the destination, K3 the
 * source, K4 the depth (a depth of 0 keeps the routing); EDIT held on "+ NEW" adds one, on a routing removes it. */
static int mods_row(int *l, int d)      /* SELECT or K1: the row, "+ NEW" (n) included; the number of routings */
{
    int n = mods_list(l);
    ui.mod_cur = ((ui.mod_cur + d) % (n + 1) + n + 1) % (n + 1);
    ui.dirty_main = ui.dirty_foot = 1;
    return n;
}

static int mod_dst_next(int id, int d)  /* the scene's next parameter that takes modulation, d of them on */
{
    int a = SFM_SC(ui.scene), n = S_N, k = id >= a && id < a + n ? id - a : 0, s = d > 0 ? 1 : -1, guard;
    for (; d; d -= s)
        for (guard = 0; guard < n; guard++) {
            par_t p;
            k = (k + s + n) % n;
            p = par_of(a + k);
            if (modable(a + k, &p) && p.name && p.name[0])
                break;
        }
    return a + k;
}

/* the EDIT page's four values (the routing's number, source, target, depth) into v */
static void mods_vals(char v[4][40])
{
    int *l = mod_l;
    int n = mods_list(l), j;
    for (j = 0; j < 4; j++)
        put(v[j], "-");
    put_int(put(put_int(v[0], ui.mod_cur + 1), "/"), n + 1);
    if (ui.mod_cur < n) {
        const sfm_mod_t *m = &sfm_patch.mod[l[ui.mod_cur]];
        par_t p = par_of(m->dst);
        src_name(v[1], m->src);
        dst_name(v[2], m->dst);
        fmt_depth(v[3], &p, m->depth);
    } else
        put(v[0], "+ NEW");
}

/* the EDIT page's column j turned: its value overlay */
static void mods_overlay(int j)
{
    ui.ov_e = ui.ov_mac = -1, ui.ov_mr = j + 1, ui.ov_until = plat_ms() + 1000u;
    ui.dirty_main = 1;
}

static void mods_input(int j, int32_t d)
{
    int *l = mod_l;
    int n = mods_list(l), i, k;
    sfm_mod_t *m;
    if (j == 0) {
        mods_row(l, d);
        mods_overlay(0);
        return;
    }
    if (ui.mod_cur > n)
        ui.mod_cur = n;
    if (ui.mod_cur == n) {
        app_say("+ NEW: HOLD EDIT", "TO ADD A ROUTING");
        return;
    }
    i = l[ui.mod_cur];
    m = &sfm_patch.mod[i];
    if (j == 2) {                       /* K3: the target */
        m->dst = (uint16_t)mod_dst_next(m->dst, d);
        m->depth = 0.0f;                /* (its units are the new target's) */
    } else if (j == 1) {                /* K2: the source */
        for (k = 0; k < (int)sizeof MSRC && MSRC[k] != m->src; k++)
            ;
        k = k == (int)sizeof MSRC ? 0 : ((k + d) % (int)sizeof MSRC + (int)sizeof MSRC) % (int)sizeof MSRC;
        m->src = MSRC[k], m->src_index = 0, m->src_scene = (uint8_t)ui.scene;
    } else {
        par_t p = par_of(m->dst);
        m->depth = f_clamp(m->depth + (float)d * (p.hi - p.lo) * FINE_STEP * knob_speed(EN_K1 + j, d),
                           p.lo - p.hi, p.hi - p.lo);
    }
    sfm_touch();
    ui.dirty_main = ui.dirty_foot = 1;
    mods_overlay(j);
}

/* EDIT held: on "+ NEW" a routing (LFO 1 to filter 1's cutoff, depth 0), on a routing its removal */
static void mods_hold(void)
{
    int *l = mod_l;
    int n = mods_list(l), i, k;
    if (ui.mod_cur < n) {
        mod_free(l[ui.mod_cur]);
        app_say("ROUTING", "REMOVED");
    } else {
        sfm_mod_t *m;
        for (i = 0; i < sfm_patch.nmod && sfm_patch.mod[i].dst != MOD_FREE; i++)
            ;
        if (i >= SFM_NMOD) {
            app_say("NO ROOM", "128 ROUTINGS ALREADY");
            return;
        }
        m = &sfm_patch.mod[i];
        m->src = MS_LFO1, m->src_index = 0, m->src_scene = (uint8_t)ui.scene, m->muted = 0, m->depth = 0.0f;
        m->dst = (uint16_t)(SFM_SC(ui.scene) + S_FILT + F_CUTOFF);
        if (i == sfm_patch.nmod)
            sfm_patch.nmod++;
        n = mods_list(l);
        for (k = 0; k < n && l[k] != i; k++)
            ;
        ui.mod_cur = k;
        app_say("ROUTING ADDED", "K2 SOURCE K3 TARGET K4 DEPTH");
    }
    sfm_touch();
    ui.dirty_main = ui.dirty_foot = 1;
}

/* SEQ's page: an LFO's step sequence (ALGO the LFO, K1 or SELECT the step, K2 its value, K3 and K4 the loop); an LFO
 * of another shape: SEQ held makes it a step sequencer */
static float *step_shape(void) { return &sfm_patch.v[SFM_SC(ui.scene) + S_LFO + ui.sub[PG_LFO] * L_N + L_SHAPE]; }
static int lsteps(void)                 /* the LFO page's fifth row: a step sequencer's steps */
{
    return ui.page == PG_LFO && ui.row[PG_LFO] == 4 && (int)*step_shape() == LT_STEPSEQ;
}

static void step_input(int j, int32_t d) /* the LFO page's steps: K1 the step, K2 its value, K3/K4 the loop */
{
    sfm_seq_t *q = &sfm_patch.seq[ui.scene][ui.sub[PG_LFO]];
    if (j == 0)
        ui.lstep = ((ui.lstep + d) % 16 + 16) % 16;
    else if (j == 1)
        q->steps[ui.lstep] = f_clamp(q->steps[ui.lstep] + (float)d * 2.0f * FINE_STEP * knob_speed(EN_K2, d),
                                     -1.0f, 1.0f);
    else if (j == 2)
        q->loop_start = (int8_t)(q->loop_start + d < 0 ? 0 : q->loop_start + d > q->loop_end ? q->loop_end
                                                                                           : q->loop_start + d);
    else
        q->loop_end = (int8_t)(q->loop_end + d > 15 ? 15 : q->loop_end + d < q->loop_start ? q->loop_start
                                                                                          : q->loop_end + d);
    ui.dirty_main = ui.dirty_foot = 1;
}

/* the note sequencer (SEQ): K1 the step, K2 its kind, K3 the length, K4 the rate; the keys its notes */
static const char *const SEQ_T[SEQ_NTYPES] = {"REST", "ACCENT", "SUSTAIN", "NOTE"};
static void seq_input(int j, int32_t d)
{
    int s = d > 0 ? 1 : -1;
    if (j == 0)
        ui.step_cur = ((ui.step_cur + d) % SEQ_STEPS + SEQ_STEPS) % SEQ_STEPS;
    else if (j == 1)
        sfm_nseq.type[ui.step_cur] = (uint8_t)((sfm_nseq.type[ui.step_cur] + s + SEQ_NTYPES) % SEQ_NTYPES);
    else if (j == 2)
        sfm_nseq.len = (int8_t)(sfm_nseq.len + s < 1 ? 1 : sfm_nseq.len + s > SEQ_STEPS ? SEQ_STEPS : sfm_nseq.len + s);
    else
        sfm_nseq.rate = (int8_t)(sfm_nseq.rate + s < 0 ? 0 : sfm_nseq.rate + s >= ARP_NRATES ? ARP_NRATES - 1
                                                                                         : sfm_nseq.rate + s);
    settings_touch();
    ui.dirty_main = ui.dirty_foot = 1;
}

/* the step at the cursor: note n (an accent stays one), or a rest (n < 0); then the next step of the LEN played */
static void seq_enter(int n)
{
    int c = ui.step_cur, len = sfm_nseq.len < 1 ? 1 : sfm_nseq.len;
    if (n < 0)
        sfm_nseq.type[c] = SEQ_REST;
    else {
        sfm_nseq.note[c] = (uint8_t)n;
        if (sfm_nseq.type[c] != SEQ_ACCENT)
            sfm_nseq.type[c] = SEQ_NOTE;
    }
    ui.step_cur = c + 1 < len ? c + 1 : 0;
    settings_touch();
    ui.dirty_main = ui.dirty_foot = 1;
}

/* ================================================================ input */
/* A key let go plays its note off KEY_HOLD ms later: back down meanwhile (a hard press's contact bouncing), the note
 * plays on, where it would have started another voice beside the one releasing. */
#define KEY_HOLD 25u
static void note(int on, int k)
{
    if (on) {
        int n = 53 + k + 12 * ui.oct;
        n = n < 0 ? 0 : n > 127 ? 127 : n;
        if (ui.page == PG_STEP)         /* the note sequencer: the step's note, then the next step */
            seq_enter(n);
        if (ui.key_up[k] && ui.key_note[k] == (uint8_t)n) {
            dlog_put("key %d bounced %dms", k, (int32_t)(plat_ms() - (ui.key_up[k] - KEY_HOLD)), 0, 0, 0);
            ui.key_up[k] = 0;           /* (its note still sounds) */
            return;
        }
        if (ui.key_up[k])
            sfm_note_off(0, ui.key_note[k], 64);
        ui.key_up[k] = 0;
        ui.key_note[k] = (uint8_t)n;
        sfm_note_on(0, n, 100);
    } else {
        ui.key_up[k] = plat_ms() + KEY_HOLD;
        if (!ui.key_up[k])
            ui.key_up[k] = 1;
    }
}

static void key_offs(void)              /* the notes off that have waited long enough */
{
    uint32_t now = plat_ms();
    int k;
    for (k = 0; k < NKEYS; k++)
        if (ui.key_up[k] && (int32_t)(now - ui.key_up[k]) >= 0) {
            ui.key_up[k] = 0;
            sfm_note_off(0, ui.key_note[k], 64);
        }
}

static int midi_bank_msb, midi_bank_lsb;   /* bank select (CC 0, CC 32): 128 patches a bank */

static void key_input(void)
{
    uint32_t k = plat_keys(), ch = k ^ ui.keys, i, pkt;
    int port;
    for (i = 0; i < NKEYS; i++)
        if (ch >> i & 1u)
            note((int)(k >> i & 1u), (int)i);
    ui.keys = k;
    key_offs();
    while (plat_midi_in(&pkt, &port)) { /* USB-MIDI packets: CIN, status, data 1, data 2 */
        uint32_t st = pkt >> 8 & 0xF0u, c = pkt >> 8 & 0x0Fu, d1 = pkt >> 16 & 0x7Fu, d2 = pkt >> 24 & 0x7Fu;
        switch (st) {
        case 0x90u:
            if (d2) {
                sfm_note_on((int)c, (int)d1, (int)d2);
                break;
            }
            /* fall through: velocity 0 is a note off */
        case 0x80u:
            sfm_note_off((int)c, (int)d1, (int)d2);
            break;
        case 0xB0u:                     /* bank select kept for the next program change: CC 0 or CC 32 (the bank is
                                         * their sum, so a controller sending either one alone works) */
            if (d1 == 0u)
                midi_bank_msb = (int)d2;
            else if (d1 == 32u)
                midi_bank_lsb = (int)d2;
            else
                sfm_cc((int)c, (int)d1, (int)d2);
            break;
        case 0xC0u: {                   /* program change: patch bank * 128 + program of the whole list (the factory
                                         * bank's first, then the user slots); one past the end: nothing */
            int i = (midi_bank_msb + midi_bank_lsb) * 128 + (int)d1;
            if (i < npatches()) {
                choose(i);
                view_sync();
            }
            break;
        }
        case 0xD0u:
            sfm_aftertouch((int)c, (int)d1);
            break;
        case 0xE0u:
            sfm_pitchbend((int)c, (int)(d1 | d2 << 7));
            break;
        case 0xF0u:                     /* real time: the arpeggiator's MIDI clock */
            if (c == 0x8u || c == 0xAu || c == 0xCu || c == 0xBu)
                sfm_clock(c == 0x8u ? 0 : c == 0xAu ? 1 : c == 0xCu ? 2 : 3);
            break;
        default:
            break;
        }
    }
}

void app_input_only(void) { key_input(); }

static void fx_move(int dc, int dr);
static void go_page(int pg)
{
    if (pg != ui.page) {
        ui.page = pg;
        ui.ov_until = plat_ms();        /* (a new page: no overlay over it) */
        ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
    }
}

/* after a save: the patch's wavetables that no bank has into the user store; a full store: its page */
static void keep_tables(void)
{
    int r = uwt_keep();
    if (r > 0) {
        ui.wt_sel = 0;
        uwt_usage();
        go_page(PG_WTS);
        app_say("WAVETABLE STORE FULL", "SAVE DELETES ONE");
    } else if (r < 0) {
        app_say("SAVED, BUT NOT", "ITS WAVETABLE");
    }
}

static void set_scene(int sc)
{
    ui.scene = sc & 1;
    if ((int)sfm_patch.v[G_SCENEMODE] == SM_SINGLE) {
        sfm_patch.v[G_SCENE_ACTIVE] = (float)ui.scene;
        sfm_all_off();
    }
    ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
}

static void patch_line(int i, const char **nm, const char **ct);

/* K2-K4 on the browser: K2 copies the patch shown; K3 pastes the copy over it, K4 deletes it (a user slot), each on a
 * second turn after a pause (300 ms) within 4 s, on the same patch */
static void list_edit(int j)
{
    uint32_t now = plat_ms();
    int i = ui.patch, u = i - (int)bank_n, k;
    const char *nm, *ct;
    char t[32], w[24], *we;
    if (ui.arm_k == j && ui.arm_i == i && now - ui.arm_last < 300u) {
        ui.arm_last = now;              /* (the same turn's next step) */
        return;
    }
    if (j == 1) {
        ui.arm_k = 0;
        if (u >= 0 && !user_name[u][0]) {
            app_say("COPY", "NOTHING SAVED HERE");
            return;
        }
        ui.clip = i;
        ui.dirty_foot = 1;
        patch_line(i, &nm, &ct);
        app_say("COPIED: PASTE IN USER", nm);
        return;
    }
    if (ui.cat != CAT_USER || u < 0)  /* (paste and delete: in USER only, where the footer shows them) */
        return;
    if (j == 3 && !user_name[u][0]) {
        app_say("DELETE", "THIS SLOT IS EMPTY");
        return;
    }
    if (j == 2 && (ui.clip < 0 || ui.clip == i)) {
        app_say("PASTE", ui.clip < 0 ? "NOTHING COPIED: K2 FIRST" : "THIS IS THE COPY");
        return;
    }
    we = put_int(put(w, "USER "), u + 1);
    if (ui.arm_k != j || ui.arm_i != i || now - ui.arm_ms >= 4000u) {   /* the first turn: what a second would do */
        ui.arm_k = j, ui.arm_i = i, ui.arm_ms = ui.arm_last = now;
        if (j == 2)
            patch_line(ui.clip, &nm, &ct);
        app_say(j == 2 ? "K3 AGAIN: PASTE HERE" : "K4 AGAIN: DELETE", j == 2 ? nm : user_name[u]);
        ui.msg_until = now + 4000u;
        return;
    }
    ui.arm_k = 0;
    for (k = 0; k < 31 && user_name[u][k]; k++)   /* (the name before user_names changes it) */
        t[k] = user_name[u][k];
    t[k] = 0;
    k = j == 2 ? user_paste(ui.clip, u) : user_put(u, 0, 0);
    if (k) {
        app_say(j == 2 ? "NOT PASTED" : "NOT DELETED", k == 1 ? "THE COPY IS GONE" : k == -2 ? "TOO BIG BESIDE ITS PAIR"
                : "THE FLASH REFUSED");
        return;
    }
    ui.fav[u >> 5] &= ~(1u << (u & 31));   /* (a new patch there, or none: no favourite) */
    settings_save();
    view_build();
    if (j == 2) {
        put(we, " PASTED");
        app_say(w, user_name[u]);
        choose(i);                      /* (heard at once) */
    } else {
        put(we, " DELETED");
        app_say(w, t);
    }
}

static void input(void)
{
    uint32_t b = plat_buttons(), press = b & ~ui.btn, now = plat_ms(), oct = 1u << B_OCTDN | 1u << B_OCTUP;
    int32_t d;
    int j, pg;
    key_input();
    ui.btn = b;
    if (press && ui.help >= 0) {        /* another button: the card goes */
        ui.help = -1;
        ui.dirty_main = 1;
    }
    if (press & oct && b & ~oct) {      /* OCT- or OCT+ while a button is held: that button's help card, no octave */
        for (j = 0; j < NB && !((b & ~oct) >> j & 1u); j++)
            ;
        ui.help = j, ui.help_until = now + 4000u;
        ui.dirty_main = 1;
        press &= ~oct;
    }
    if (press & 1u << B_OCTDN && ui.oct > -3)
        ui.oct--, ui.dirty_top = 1, pj_touch();
    if (press & 1u << B_OCTUP && ui.oct < 3)
        ui.oct++, ui.dirty_top = 1, pj_touch();
    if (press & 1u << B_PLAY) {         /* PLAY: the note sequencer starts, again stops */
        sfm_nseq.on = (int8_t)!sfm_nseq.on;
        app_say(sfm_nseq.on ? "SEQUENCER PLAYING" : "SEQUENCER STOPPED", "SEQ: ITS STEPS");
        ui.dirty_top = ui.dirty_main = 1;
    }
    if (press & 1u << B_SEL)            /* SEL held: back where it was, the other scene */
        ui.hold_btn = B_SEL, ui.hold_at = now, ui.hold_pg = ui.page, ui.hold_sub = ui.sub[PG_OSC];
    if (press & 1u << B_REC) {          /* modulation: on, with the source on screen armed; off */
        ui.mod_on = !ui.mod_on;
        if (ui.mod_on && ui.page == PG_PERF) {   /* macro learn: a macro's knob picks it, a target's knob its depth */
            app_say("MACRO LEARN", "TURN A MACRO'S KNOB");
        } else if (ui.mod_on) {
            char t[24];
            mod_arm();
            src_name(t, ui.mod_src);
            app_say("MOD: K1-K4 SET DEPTH", t);
        } else {
            app_say("MODULATION OFF", "");
        }
        ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
    }
    if (ui.page == PG_SAVE && press & 1u << B_SAVE) {
        int r = save_user(ui.save_slot);
        app_say(r ? "NOT SAVED" : "SAVED", sfm_patch.name);
        if (!user_name[ui.save_slot][0])
            app_say("NOT SAVED", "THE STORE IS FULL");
        else
            ui.patch = (int)bank_n + ui.save_slot, view_sync(), settings_save();
        go_page(PG_BROWSE);
        if (!r) {
            ui.fav_slot = ui.save_slot, ui.fav_until = now + FAV_MS;
            app_say("SAVED. SAVE AGAIN:", "ADD TO FAVOURITES");
            ui.msg_until = ui.fav_until;
            keep_tables();
        }
        press = 0;
    } else if (press & 1u << B_SAVE && ui.fav_slot >= 0 && (int32_t)(ui.fav_until - now) > 0) {
        int u = ui.fav_slot;            /* SAVE again just after a save: the patch a favourite (again: not) */
        ui.fav[u >> 5] ^= 1u << (u & 31);
        ui.fav_slot = -1;
        app_say(ui.fav[u >> 5] >> (u & 31) & 1u ? "ADDED TO FAVOURITES" : "NOT A FAVOURITE NOW", user_name[u]);
        settings_touch();
        view_build();
        press = 0;
    }
    if (ui.page == PG_WTS && press & 1u << B_SAVE) {   /* the chosen table out, the new one in its place */
        int r;
        uwt_delete(ui.wt_sel);
        r = uwt_keep();
        if (r > 0) {                    /* (another of the patch's tables waits) */
            uwt_usage();
            app_say("DELETED: ANOTHER", "WAVETABLE WAITS");
            ui.dirty_main = 1;
        } else {
            app_say(r ? "WAVETABLE NOT KEPT" : "WAVETABLE KEPT", r ? "THE FLASH REFUSED IT" : sfm_patch.name);
            go_page(PG_BROWSE);
        }
        press = 0;
    } else if (ui.page == PG_WTS && press) {
        app_say("WAVETABLE NOT KEPT", "THE PATCH WILL PLAY A SAW");
        uwt_pend = -1;
    }
    if (press & 1u << B_FX) {           /* FX: the effects; again, filter 1; again, filter 2; again, the effects */
        if (ui.page == PG_FILT && ui.sub[PG_FILT] == 0)
            ui.sub[PG_FILT] = 1, ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
        else if (ui.page == PG_FX)
            ui.sub[PG_FILT] = 0, go_page(PG_FILT);
        else
            go_page(PG_FX);
        press &= ~(1u << B_FX);
    }
    if (press & 1u << B_GLO) {          /* GLO: the mixer; again, scene and global */
        go_page(ui.page == PG_MIX ? PG_GLO : PG_MIX);
        press &= ~(1u << B_GLO);
    }
    if (press & 1u << B_EDIT) {         /* EDIT: the routings; on its page a long press (mods_hold) */
        if (ui.page == PG_MODS)
            ui.hold_btn = B_EDIT, ui.hold_at = now;
        go_page(PG_MODS);
        press &= ~(1u << B_EDIT);
    }
    if (press & 1u << B_SEQ) {          /* SEQ: the note sequencer; on it, a rest in the step, then the next */
        if (ui.page == PG_STEP)
            seq_enter(-1);
        else
            go_page(PG_STEP);
        press &= ~(1u << B_SEQ);
    }
    if (ui.hold_btn >= 0) {
        if (!(b >> ui.hold_btn & 1u))
            ui.hold_btn = -1;
        else if (now - ui.hold_at >= HOLD_MS) {
            if (ui.hold_btn == B_EDIT && ui.page == PG_MODS)
                mods_hold();
            else if (ui.hold_btn == B_SEL) {
                ui.sub[PG_OSC] = ui.hold_sub;
                go_page(ui.hold_pg);
                set_scene(!ui.scene);
                app_say(ui.scene ? "SCENE B" : "SCENE A", "");
            }
            ui.hold_btn = -1;
        }
    }
    if (press & 1u << B_HOME) {         /* HOME: the preset list; again, the Perform page */
        go_page(ui.page == PG_BROWSE ? PG_PERF : PG_BROWSE);
        press &= ~(1u << B_HOME);
    }
    for (pg = 0; pg < NPG; pg++)
        if (press & 1u << PB[pg]) {
            if (ui.page == pg) {        /* the page's button again: its next oscillator, filter, envelope, LFO */
                ui.sub[pg] = (ui.sub[pg] + 1) % page_subs(pg);
                ui.dirty_main = ui.dirty_foot = ui.dirty_top = 1;
            }
            if (pg == PG_SAVE) {
                ui.save_slot = ui.patch >= (int)bank_n ? ui.patch - (int)bank_n : 0;
                if (ui.patch < (int)bank_n)
                    for (j = 0; j < SFM_USER_N; j++)
                        if (!user_name[j][0]) {
                            ui.save_slot = j;
                            break;
                        }
            }
            go_page(pg);
            break;
        }
    d = plat_enc(EN_PRESET);
    if (d) {
        if (ui.page == PG_SAVE) {
            ui.save_slot = ((ui.save_slot + d) % SFM_USER_N + SFM_USER_N) % SFM_USER_N;
            ui.dirty_main = ui.dirty_foot = 1;
        } else if (ui.page == PG_WTS) {
            ui.wt_sel = ((ui.wt_sel + d) % UWT_N + UWT_N) % UWT_N;
            ui.dirty_main = 1;
        } else if (ui.page == PG_FX && !ui.mod_on) {   /* the FX grid: up and down */
            fx_move(0, d > 0 ? 1 : -1);
        } else {
            browse(d);
        }
    }
    d = plat_enc(EN_ALGO);
    if (d) {
        if (ui.page == PG_WTS) {
            ;
        } else if (ui.mod_on && !list_page(ui.page)) {
            mod_next_src(d > 0 ? 1 : -1);
        } else if (ui.page == PG_BROWSE || ui.page == PG_PERF) {
            browse_cat(d > 0 ? 1 : -1);
        } else if (ui.page == PG_STEP) {
            ;
        } else if (ui.page == PG_FX) {  /* the FX grid: across */
            fx_move(d > 0 ? 1 : -1, 0);
        } else if (page_subs(ui.page) > 1) {
            int n = page_subs(ui.page);
            ui.sub[ui.page] = ((ui.sub[ui.page] + d) % n + n) % n;
            ui.dirty_main = ui.dirty_foot = ui.dirty_top = 1;
        }
    }
    d = plat_enc(EN_SELECT);
    if (d) {
        if (ui.page == PG_BROWSE) {
            browse(d);
        } else if (ui.page == PG_PERF) {   /* the knobs: macros 1-4 or 5-8 */
            ui.mbank ^= 1;
            ui.dirty_main = ui.dirty_foot = 1;
        } else if (ui.page == PG_MODS) {
            int *l = mod_l;
            mods_row(l, d);
            mods_overlay(0);
        } else if (ui.page == PG_STEP) {
            seq_input(0, d);
        } else if (ui.page != PG_SAVE && ui.page != PG_WTS) {
            rows_t r = page_rows(ui.page, ui.sub[ui.page]);
            ui.row[ui.page] = ((ui.row[ui.page] + d) % r.rows + r.rows) % r.rows;
            ui.dirty_main = ui.dirty_foot = 1;
        }
    }
    for (j = 0; j < 4; j++) {
        d = plat_enc(EN_K1 + j);
        if (!d)
            continue;
        if (ui.page == PG_BROWSE) {
            if (j == 0)
                browse(d);
            else
                list_edit(j);
        } else if (ui.page == PG_PERF && ui.mod_on) {   /* macro learn: this macro armed, its value kept */
            char t[24];
            ui.mod_src = MS_CTRL1 + j + 4 * ui.mbank;
            app_say(macro_name(j + 4 * ui.mbank, t), "ARMED: TURN A TARGET");
            ui.dirty_main = ui.dirty_foot = 1;
        } else if (ui.page == PG_PERF) {
            macro_edit(j, d, knob_speed(EN_K1 + j, d));
        } else if (ui.page == PG_SAVE) {
            if (j == 0) {
                ui.save_slot = ((ui.save_slot + d) % SFM_USER_N + SFM_USER_N) % SFM_USER_N;
                ui.dirty_main = ui.dirty_foot = 1;
            }
        } else if (ui.page == PG_WTS) {
            if (j == 0) {
                ui.wt_sel = ((ui.wt_sel + d) % UWT_N + UWT_N) % UWT_N;
                ui.dirty_main = 1;
            }
        } else if (ui.page == PG_MODS) {
            mods_input(j, d);
        } else if (ui.page == PG_STEP) {
            seq_input(j, d);
        } else if (lsteps()) {
            step_input(j, d);
        } else {
            rows_t r = page_rows(ui.page, ui.sub[ui.page]);
            int row = ui.row[ui.page] < r.rows ? ui.row[ui.page] : 0;
            if (ui.page == PG_MIX && j == 1 && !ui.mod_on)
                d = -d;                 /* (the mixer's mute: clockwise unmutes) */
            if (ui.mod_on)
                mod_edit(r.p[row][j], d, knob_speed(EN_K1 + j, d));
            else
                edit(r.p[row][j], d, knob_speed(EN_K1 + j, d));
        }
    }
}

/* text cut to fit w pixels */
static void text_in(int32_t x, int32_t y, const felucca_font_t *f, const char *s, int32_t w, uint16_t c)
{
    char t[40];
    int n = 0;
    while (s[n] && n < 39)
        t[n] = s[n], n++;
    t[n] = 0;
    while (n > 1 && text_w(f, t) > w)
        t[--n] = 0;
    cv_text(x, y, f, t, c);
}

/* ================================================================ pictures */
static int16_t pic[240];                /* y of each column in the picture, -1 none */
static int16_t pic2[240];               /* a second trace (filter 2), -1 none */
#define PIC_H (MAIN_H - HEAD_H - 2)   /* the whole page under its title: K1-K4's names are in the footer */

static void pic_clear(void)
{
    int x;
    for (x = 0; x < 240; x++)
        pic[x] = pic2[x] = -1;
}

static int16_t ylin(float v, float lo, float hi)
{
    float t = (v - lo) / (hi - lo);
    t = f_clamp(t, 0.0f, 1.0f);
    return (int16_t)(4.0f + (1.0f - t) * (float)(PIC_H - 8));
}

/* the oscillator: two cycles of the engine's own oscillator */
static void pic_osc(int o)
{
    static sfm_osc_t os;
    static float L[BLK], R[BLK], s[256], pv[O_N + 64];   /* (Alias's OSC MEM wave reads 64 values on) */
    static uint8_t pf[O_N], at8[256];
    static uint16_t pd[O_N];
    static sfm_wtr_t w;
    sfm_oscp_t q;
    int b, k, n = 0, at = SFM_SC(ui.scene) + S_OSC + o * O_N;
    float pitch = 65.876f;              /* 367.5 Hz: two cycles in 240 samples */
    float peakv = 0.05f;
    uint32_t g = sfm_gen();
    /* a copy of the oscillator and its table, whole: the render may load another patch meanwhile (its table then
     * gone, the oscillator's type another; reading them as they change crashed the FM-1). A load under way: later */
    if (!sfm_loaded() || sfm_parked()) {
        ui.dirty_main = 1;
        return;
    }
    if ((int)sfm_patch.v[at + O_TYPE] == OT_STRING || (int)sfm_patch.v[at + O_TYPE] == OT_TWIST) {
        /* (String's strings and Twist's Plaits live in the arena, a voice's: none here) */
        for (k = 0; k < 240; k++)
            pic[k] = -1;
        return;
    }
    for (k = 0; k < O_N; k++)
        pf[k] = sfm_patch.fl[at + k], pd[k] = sfm_patch.dt[at + k];
    for (k = 0; k < O_N + 64; k++)
        pv[k] = at + k < SFM_NP ? sfm_patch.v[at + k] : 0.0f;
    for (k = 0; k < 256; k++)
        at8[k] = sfm_alias_tab(ui.scene, o)[k];
    w = *sfm_wt(ui.scene, o);
    if (g != sfm_gen() || !sfm_loaded()) {
        ui.dirty_main = 1;
        return;
    }
    q.p = pv, q.fl = pf, q.dt = pd, q.wt = &w, q.atab = at8, q.str = 0;
    q.mem[0] = (const uint8_t *)(sfm_patch.v + SFM_SC(ui.scene)), q.mem[1] = (const uint8_t *)sfm_patch.seq[ui.scene];
    q.mem[2] = (const uint8_t *)&sfm_patch;
    osc_start(&os, q, pitch);
    for (b = 0; b < 24; b++) {          /* past the start, then kept */
        for (k = 0; k < BLK; k++)
            L[k] = R[k] = 0.0f;
        PLAT_FAR(osc_run)(&os, q, pitch, 0.0f, 0, 0, 1.0f, L, R);
        if (b >= 16)
            for (k = 0; k < BLK && n < 256; k++)
                s[n++] = L[k];
    }
    for (k = 0; k < 240; k++)
        peakv = f_max(peakv, f_abs(s[k]));
    for (k = 0; k < 240; k++)
        pic[k] = ylin(s[k] / peakv, -1.1f, 1.1f);
}

/* the filters: their responses at their cutoffs (no envelope), from a sweep of 2048 samples of impulse response */
static float ir[512] PLAT_POOL;
static void filt_resp(int f, int16_t *out)
{
    static sfm_filt_t ft;
    const float *sc = sfm_patch.v + SFM_SC(ui.scene);
    int t = (int)sc[S_FILT + f * F_N + F_TYPE], k, x;
    float cut = sc[S_FILT + f * F_N + F_CUTOFF], res = sc[S_FILT + f * F_N + F_RESO];
    if (f && sc[S_F2_OFFSET] > 0.5f)
        cut += sc[S_FILT + F_CUTOFF];
    if (f && sc[S_F2_LINKRESO] > 0.5f)
        res = sc[S_FILT + F_RESO];
    if (filt_played_type(t) == FT_NONE)
        return;
    ft.db = 0;
    filt_reset(&ft);
    filt_set(&ft, t, (int)sc[S_FILT + f * F_N + F_SUBTYPE], cut, res);
    if (ft.unit == FU_NONE || ft.unit == FU_COMB || ft.unit == FU_SNH)
        return;
    (void)PLAT_FAR(filt_tick)(&ft, 0.0f);         /* (a reset filter's saturation state is 0 until its first sample, as Surge's:
                                         * an impulse there would be lost) */
    for (k = 0; k < 512; k++)
        ir[k] = PLAT_FAR(filt_tick)(&ft, k == 0 ? 1.0f : 0.0f);
    for (x = 0; x < 240; x += 2) {      /* 20 Hz .. 20 kHz, Goertzel at each */
        float fr = 20.0f * f_exp2((float)x * (9.97f / 240.0f)), w = fr * SFM_SR_INV, c = 2.0f * f_cos_turn(w);
        float s0, s1 = 0.0f, s2 = 0.0f, mag2, db;
        for (k = 0; k < 512; k++) {
            s0 = ir[k] + c * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        mag2 = s1 * s1 + s2 * s2 - c * s1 * s2;
        db = 3.01029996f * f_log2(mag2 + 1e-12f);     /* 10 log10 */
        out[x] = ylin(db, -42.0f, 18.0f);
        if (x + 1 < 240)
            out[x + 1] = out[x];
    }
}

/* an envelope: the engine's, gated, then released */
static void pic_env(int e)
{
    static sfm_env_t ev;
    const float *lc = sfm_patch.v + SFM_SC(ui.scene) + S_ENV + e * E_N;
    const uint8_t *fl = sfm_patch.fl + SFM_SC(ui.scene) + S_ENV + e * E_N;
    const uint16_t *dt = sfm_patch.dt + SFM_SC(ui.scene) + S_ENV + e * E_N;
    float ta = f_exp2(lc[E_A]), td = f_exp2(lc[E_D]), tr = f_exp2(lc[E_R]), hold = 0.3f * (ta + td + tr) + 0.02f;
    float total = ta + td + hold + tr * 1.2f, per = total / 240.0f;
    int32_t blocks_per = (int32_t)(per * SFM_SR / (float)BLK) + 1, x, b, gate_x;
    if (blocks_per > 600)
        blocks_per = 600;
    gate_x = (int32_t)((ta + td + hold) / total * 240.0f);
    env_attack(&ev, lc);
    for (x = 0; x < 240; x++) {
        if (x == gate_x)
            env_release(&ev);
        for (b = 0; b < blocks_per; b++)
            env_run(&ev, lc, fl, dt);
        pic[x] = ylin(ev.output, 0.0f, 1.0f);
    }
}

/* an LFO: the engine's, for about two cycles (and its envelope) */
static void pic_lfo(int l)
{
    static sfm_lfo_t lf;
    const float *lc = sfm_patch.v + SFM_SC(ui.scene) + S_LFO + l * L_N;
    const uint8_t *fl = sfm_patch.fl + SFM_SC(ui.scene) + S_LFO + l * L_N;
    const uint16_t *dt = sfm_patch.dt + SFM_SC(ui.scene) + S_LFO + l * L_N;
    const sfm_seq_t *sq = &sfm_patch.seq[ui.scene][l];
    float hz = f_exp2(lc[L_RATE]), secs;
    int32_t per, x, b;
    if ((int)lc[L_SHAPE] == LT_ENVELOPE || (fl[L_RATE] & PF_DEACT))
        hz = 0.5f;
    secs = (int)lc[L_SHAPE] == LT_STEPSEQ ? 16.0f / hz : 2.0f / hz;
    if (secs > 8.0f)
        secs = 8.0f;
    per = (int32_t)(secs / 240.0f * SFM_SR / (float)BLK);
    if (per < 1)
        per = 1;
    lfo_attack(&lf, lc, fl, dt, sq);
    for (x = 0; x < 240; x++) {
        for (b = 0; b < per; b++)
            lfo_run(&lf, lc, fl, dt, sq);
        pic[x] = ylin(lf.out[0], -1.05f, 1.05f);
    }
}

static void make_pic(void)
{
    pic_clear();
    switch (ui.page) {
    case PG_OSC: pic_osc(ui.sub[PG_OSC]); break;
    case PG_FILT:
        filt_resp(ui.sub[PG_FILT], pic);
        filt_resp(!ui.sub[PG_FILT], pic2);
        break;
    case PG_ENV: pic_env(ui.sub[PG_ENV]); break;
    case PG_LFO: pic_lfo(ui.sub[PG_LFO]); break;
    default: break;
    }
}

/* ================================================================ drawing */
static void draw_top(void)
{
    char t[32], *e;
    const char *nm = sfm_patch.name[0] ? sfm_patch.name : "INIT";
    int x;
    cv_begin(240, TOP_H, S_BG);
    /* the scene buttons, as Surge's A / B */
    for (x = 0; x < 2; x++) {
        int on = ui.scene == x;
        cv_rect(2 + x * 16, 3, 15, 15, on ? S_ORANGE : S_PANEL);
        cv_text(6 + x * 16, 3, &FONT_T, x ? "B" : "A", on ? S_BLACK : S_LABEL);
    }
    if (plat_ms() < ui.msg_until) {
        cv_text(38, 1, &FONT_XS, ui.msg[0], S_ORANGE);
        cv_text(4, 20, &FONT_XS, ui.msg[1], S_TEXT);
    } else {
        cv_text(38, 3, &FONT_T, sfm_patch.category[0] ? sfm_patch.category : "PATCH", S_LABEL);
        text_in(4, 19, &FONT_S, nm, 232, S_TEXT);
        e = put(t, "");
        e = put_int(e, ui.voices);
        e = put(e, "V ");
        e = put_int(e, ui.cpu);
        put(e, plat_cpu2_on() ? "% 2C" : "%");   /* 2C: the second core renders half the voices */
        cv_text(240 - 4 - text_w(&FONT_T, t), 3, &FONT_T, t, ui.cpu > 85 ? S_ORANGE : S_LABEL);
        if (sfm_patch.limited & ~(uint16_t)LIM_FX) {   /* something the FM-1 plays differently from Surge */
            cv_rect(150, 3, 26, 14, S_ORANGE);
            cv_text(153, 3, &FONT_T, "LTD", S_BLACK);
        }
        if (sfm_patch.limited & LIM_FX)
            cv_text(124, 3, &FONT_T, "FX", S_PANEL);
    }
    cv_rect(0, TOP_H - 1, 240, 1, S_PANEL);
    cv_blit(0, 0);
}

static const char *const FXSLOT[16] = {"A INSERT 1", "A INSERT 2", "B INSERT 1", "B INSERT 2", "SEND 1", "SEND 2",
                                        "GLOBAL 1", "GLOBAL 2", "A INSERT 3", "A INSERT 4", "B INSERT 3", "B INSERT 4",
                                        "SEND 3", "SEND 4", "GLOBAL 3", "GLOBAL 4"};

static void page_title(char *t)
{
    static const char *const LN[12] = {"LFO 1", "LFO 2", "LFO 3", "LFO 4", "LFO 5", "LFO 6",
                                       "S-LFO 1", "S-LFO 2", "S-LFO 3", "S-LFO 4", "S-LFO 5", "S-LFO 6"};
    const float *sc = sfm_patch.v + SFM_SC(ui.scene);
    char *e;
    int s = ui.sub[ui.page];
    switch (ui.page) {
    case PG_BROWSE:
        e = put(t, "PRESETS: ");
        put(e, ui.cat == CAT_ALL ? "ALL" : ui.cat == CAT_FAV ? "FAVOURITES" : ui.cat == CAT_USER ? "USER"
               : ui.cat == CAT_FACT ? "FACTORY" : ui.cat == CAT_IMP ? "IMPORTED" : ui.cat < NCAT ? cat_name[ui.cat] : "");
        break;
    case PG_PERF: put(t, ui.mbank ? "PERFORM  MACROS 5-8" : "PERFORM  MACROS 1-4"); break;
    case PG_OSC: {
        int ty = (int)sc[S_OSC + s * O_N + O_TYPE];
        e = put(t, "OSC ");
        e = put_int(e, s + 1);
        e = put(e, "  ");
        put(e, ty >= 0 && ty < 12 ? N_OSC[ty] : "?");
        break;
    }
    case PG_MIX: put(t, "MIXER"); break;
    case PG_FILT: {
        int ty = (int)sc[S_FILT + s * F_N + F_TYPE];
        e = put(t, s ? "FILTER 2  " : "FILTER 1  ");
        put(e, ty >= 0 && ty < FT_NTYPES ? N_FT[ty] : "?");
        break;
    }
    case PG_ENV: put(t, s ? "FILTER EG" : "AMP EG"); break;
    case PG_LFO: {
        int sh = (int)sc[S_LFO + s * L_N + L_SHAPE];
        e = put(t, LN[s]);
        e = put(e, "  ");
        put(e, sh >= 0 && sh < 10 ? N_LFO[sh] : "?");
        break;
    }
    case PG_GLO: put(t, "SCENE / GLOBAL"); break;
    case PG_SAVE: put(t, "SAVE PATCH"); break;
    case PG_WTS: put(t, "WAVETABLES: THE STORE IS FULL"); break;
    case PG_MODS: put(put(t, ui.scene ? "SCENE B" : "SCENE A"), " MOD ROUTINGS"); break;
    case PG_STEP: put(t, "NOTE SEQUENCER"); break;
    case PG_ARP: put(t, "ARPEGGIATOR"); break;
    case PG_FX: put(put(put(t, "FX "), FXSLOT[s]), sfm_fx_played((int)sfm_patch.v[G_FX + s * FX_N]) ||
                    !(int)sfm_patch.v[G_FX + s * FX_N] ? "" : " (NOT PLAYED)"); break;
    default: t[0] = 0; break;
    }
}

/* the browser's line for patch i */
static void patch_line(int i, const char **nm, const char **ct)
{
    static char un[40];
    uint32_t len;
    const uint8_t *p = bank_patch((uint32_t)i, &len);
    if (p) {
        packed_names(p, len, nm, ct);
        return;
    }
    {
        int u = i - (int)bank_n;
        put_int(put(un, "USER "), u + 1);
        *nm = user_name[u][0] ? user_name[u] : "(EMPTY)";
        *ct = un;
    }
}

static void draw_list(int32_t oy)
{
    int pos = view_pos(), first = (pos < 0 ? 0 : pos) - 4, line;
    (void)oy;
    if (first > view_n - 9)
        first = view_n - 9;
    if (first < 0)
        first = 0;
    if (!view_n)
        cv_text(4, HEAD_H + 8, &FONT_XS, ui.cat == CAT_FAV ? "NO FAVOURITES YET: SAVE A PATCH," : "(EMPTY)", S_LABEL),
        cv_text(4, HEAD_H + 26, &FONT_XS, ui.cat == CAT_FAV ? "THEN PRESS SAVE AGAIN" : "", S_LABEL);
    for (line = 0; line < 9 && first + line < view_n; line++) {
        int i = view[first + line], y = HEAD_H + 2 + line * 16, cur = i == ui.patch, fv = is_fav(i);
        const char *nm, *ct;
        patch_line(i, &nm, &ct);
        if (cur)
            cv_rect(0, y, 240, 16, S_ORANGE);
        if (fv)
            cv_text(3, y, &FONT_XS, "*", cur ? S_BLACK : S_ORANGE);
        {
            int cw = text_w(&FONT_T, ct);
            if (cw > 100)
                cw = 100;
            text_in(fv ? 13 : 4, y, &FONT_XS, nm, (fv ? 219 : 228) - cw, cur ? S_BLACK : S_TEXT);
            text_in(236 - cw, y + 2, &FONT_T, ct, 100, cur ? S_BG : S_LABEL);
        }
    }
}

/* text in FONT_S at twice its size (the larger fonts cost 12-20 KB of flash), on its own canvas w x 34 blitted at
 * x, y; centred when ctr; text too wide for that: at its own size */
static void big_text(int32_t x, int32_t y, int32_t w, const char *s, uint16_t fg, uint16_t bg, int ctr)
{
    int32_t tw = text_w(&FONT_S, s), i, j;
    cv_begin((uint32_t)w, 34, bg);
    if (tw * 2 > w) {
        text_in(ctr && tw < w ? (w - tw) / 2 : 0, 9, &FONT_S, s, w, fg);
    } else {
        text_in(ctr ? (w / 2 - tw) / 2 : 0, 0, &FONT_S, s, w / 2, fg);
        for (j = 33; j >= 0; j--)         /* doubled in place, from the end (each pixel's source is before it) */
            for (i = w - 1; i >= 0; i--)
                cv_px[j * w + i] = cv_px[(j >> 1) * w + (i >> 1)];
    }
    cv_blit((uint32_t)x, (uint32_t)y);
}

/* the patch's name in two lines at most of big_text, cut at a space; how many lines */
static int name_lines(const char *nm, char l[2][40])
{
    int n = 0, k, sp = -1, i;
    for (i = 0; i < 2; i++)
        l[i][0] = 0;
    for (k = 0; nm[k] && k < 39; k++) {
        l[0][k] = nm[k], l[0][k + 1] = 0;
        if (nm[k] == ' ')
            sp = k;
        if (text_w(&FONT_S, l[0]) * 2 > 232) {
            int cut = sp > 0 ? sp : k;
            l[0][cut] = 0;
            for (i = 0, k = cut + (sp > 0); nm[k] && i < 39; k++, i++)
                l[1][i] = nm[k];
            l[1][i] = 0;
            return 2;
        }
        n = 1;
    }
    return n;
}

/* the Perform page under its title: the patch's category and place, the other four macros (the name: draw_main) */
static void draw_perf(void)
{
    char t[48], *e;
    int k = view_pos(), v = app_voices();
    /* under the name: who made it and the voices it may have; then its category and place; the knobs' macros are
     * the footer */
    e = put(t, sfm_patch.author[0] ? sfm_patch.author : "");
    e = put(e, sfm_patch.author[0] ? "   " : "");
    put(put_int(e, v), v == 1 ? " VOICE" : " VOICES");
    text_in(4, HEAD_H + 82, &FONT_XS, t, 232, S_TEXT);
    e = put(t, is_fav(ui.patch) ? "* " : "");
    e = put(e, ui.patch >= (int)bank_n ? "USER " : sfm_patch.category[0] ? sfm_patch.category : "FACTORY");
    if (ui.patch >= (int)bank_n)
        e = put_int(e, ui.patch - (int)bank_n + 1);
    if (k >= 0)
        put_int(put(put_int(put(e, "   "), k + 1), " / "), view_n);
    text_in(4, HEAD_H + 104, &FONT_XS, t, 232, S_LABEL);
}

#define OV_H (TOP_H + HEAD_H)           /* the value overlay's rows: the top bar and the page's title */
static int ov_on(void) { return ui.help < 0 && (int32_t)(ui.ov_until - plat_ms()) > 0; }

/* the value overlay: the parameter (or macro) turned, its full name and its value large */
static void draw_overlay(void)
{
    char nm[64], v[32], *e;
    if (ui.ov_mr > 0) {                 /* the EDIT page: "ROUTING 2/5: SOURCE", its value */
        static const char *const MN[4] = {"ROUTING", "SOURCE", "TARGET", "DEPTH"};
        char mv[4][40];
        int k;
        mods_vals(mv);
        e = put(put(put(nm, ui.scene ? "SCENE B " : "SCENE A "), "ROUTING "), mv[0]);
        if (ui.ov_mr > 1)
            put(put(e, ": "), MN[ui.ov_mr - 1]);
        for (k = 0; k < 31 && mv[ui.ov_mr - 1][k]; k++)
            v[k] = mv[ui.ov_mr - 1][k];
        v[k] = 0;
    } else if (ui.ov_mac >= 0) {
        int i = ui.ov_mac, n;
        float x = sfm_patch.macro[i];
        char m[16];
        e = put(nm, macro_name(i, m));
        if ((n = macro_targets(i, v)) > 0) {
            e = put(put(e, ": "), v);
            if (n > 1)
                put(put_int(put(e, " +"), n - 1), " MORE");
        }
        if (sfm_patch.macro_bip >> i & 1)
            e = put(v, x >= 0.0f ? "+" : ""), put(put_fix(e, x * 100.0f, 1), "%");
        else
            put(put_fix(v, x * 100.0f, 1), "%");
    } else {
        int id = entry_id(ui.ov_e);
        par_t p;
        if (id < 0 || id >= ID_WT)
            return;
        p = par_of(id);
        page_title(nm);                 /* "FILTER 1  LP 24: CUTOFF" */
        for (e = nm; *e; e++)
            ;
        put(put(e, nm[0] ? ": " : ""), p.name);
        if (ui.mod_on) {
            int k = mod_find(ui.mod_src, id);
            fmt_depth(v, &p, k < 0 ? 0.0f : sfm_patch.mod[k].depth);
        } else
            fmt_val(v, &p, *pv(id));
    }
    /* over the top bar and the page's title (neither changes while a knob turns; the page under them goes on
     * drawing): the name, then the value drawn at its size in the top rows and doubled into rows 20-53 (each source
     * pixel above its copies), the top rows cleared first */
    {
        uint16_t fg = (ui.mod_on && ui.ov_mac < 0) || ui.ov_mr == 4 ? S_MOD : S_WHITE;
        int32_t tw = text_w(&FONT_S, v), w2 = tw * 2, x0 = (240 - w2) / 2, i, j;
        cv_begin(240, OV_H, S_PANEL);
        if (w2 <= 232) {
            text_in(0, 0, &FONT_S, v, 120, fg);
            for (j = 0; j < 34; j++)
                for (i = 0; i < w2; i++)
                    cv_px[(20 + j) * 240 + x0 + i] = cv_px[(j >> 1) * 240 + (i >> 1)];
            cv_rect(0, 0, 240, 20, S_PANEL);
        } else
            text_in(tw < 232 ? (240 - tw) / 2 : 4, 28, &FONT_S, v, 232, fg);
    }
    cv_rect(0, OV_H - 2, 240, 2, ui.mod_on && ui.ov_mac < 0 ? S_MOD : S_ORANGE);
    text_in(6, 3, &FONT_XS, nm, 228, S_TEXT);
    cv_blit(0, 0);
}

/* a button held, OCT- or OCT+ pressed: what it does */
static const char *const HELP[NB][4] = {
    [B_FX] = {"EFFECTS, FILTERS", "EFFECTS (ALGO AND PRESET", "PICK THE SLOT); AGAIN", "FILTER 1; AGAIN FILTER 2."},
    [B_SEL] = {"OSCILLATORS", "OSC 1; AGAIN OSC 2, 3.", "SELECT: THE NEXT FOUR.", "HELD: SCENE A / B."},
    [B_ENV] = {"ENVELOPES", "AMP EG; AGAIN FILTER EG.", "K1-K4: THE FOUR SHOWN.", ""},
    [B_LFO] = {"LFOS", "LFO 1; AGAIN THE NEXT.", "ALGO: ANOTHER LFO.", "A STEP SEQ: PAGE 5 STEPS."},
    [B_EDIT] = {"MOD ROUTINGS", "K1/SELECT ROW  K2 SOURCE", "K3 TARGET  K4 DEPTH", "HOLD: ADD (+NEW) / REMOVE"},
    [B_GLO] = {"MIXER, GLOBAL", "THE MIXER; AGAIN SCENE", "AND GLOBAL: SCENE MODE,", "POLYPHONY, VOLUME, TEMPO."},
    [B_HOME] = {"PRESETS", "PRESET/K1: PATCH. ALGO:", "CATEGORY. HOME: PERFORM.", "USER: K3/K4 TURN TWICE."},
    [B_SAVE] = {"SAVE", "PRESET: A USER SLOT.", "SAVE: SAVE IT THERE.", "SAVE AGAIN: A FAVOURITE."},
    [B_ARP] = {"ARPEGGIATOR", "PLAYS THE KEYS HELD IN", "TURN. ITS SETTINGS ARE", "KEPT, NOT IN THE PATCH."},
    [B_SEQ] = {"NOTE SEQUENCER, 64 STEPS", "KEYS: A NOTE. SEQ AGAIN: A REST", "K1 STEP  K2 TYPE", "K3 LENGTH  K4 RATE"},
    [B_PLAY] = {"PLAY", "STARTS THE NOTE", "SEQUENCER; AGAIN STOPS.", "(SEL HELD: SCENE A / B)"},
    [B_REC] = {"MODULATION", "ARMS THE SOURCE SHOWN, K1-K4", "ITS DEPTH; ALGO ANOTHER. ON", "PERFORM: A MACRO'S KNOB."},
};

static void draw_help(void)
{
    int k;
    if (ui.help < 0 || ui.help >= NB || !HELP[ui.help][0])
        return;
    cv_begin(220, 96, S_PANEL);
    cv_rect(0, 0, 220, 2, S_ORANGE);
    cv_text(8, 6, &FONT_S, HELP[ui.help][0], S_ORANGE);
    for (k = 1; k < 4; k++)
        text_in(8, 12 + k * 18, &FONT_XS, HELP[ui.help][k], 204, S_TEXT);
    cv_blit(10, MAIN_Y + 30);
}

static void draw_save(void)
{
    int line;
    for (line = 0; line < 8; line++) {
        int s = (ui.save_slot - 3 + line + SFM_USER_N * 2) % SFM_USER_N, y = HEAD_H + 6 + line * 17;
        int cur = s == ui.save_slot;
        char t[16], *e = put(t, "USER ");
        put_int(e, s + 1);
        if (cur)
            cv_rect(0, y, 240, 17, S_ORANGE);
        cv_text(4, y, &FONT_XS, t, cur ? S_BLACK : S_LABEL);
        cv_text(70, y, &FONT_XS, user_name[s][0] ? user_name[s] : "(EMPTY)", cur ? S_BLACK : S_TEXT);
    }
}

/* the user wavetables: each one's size and the user patches that play it; the chosen one in orange */
static void draw_wts(void)
{
    int k;
    for (k = 0; k < UWT_N; k++) {
        sfm_wt_t w;
        int y = HEAD_H + 4 + k * 17, cur = k == ui.wt_sel, has = uwt_get(k, &w);
        char t[40], *e = put_int(t, k + 1);
        if (cur)
            cv_rect(0, y, 240, 17, S_ORANGE);
        cv_text(4, y, &FONT_XS, t, cur ? S_BLACK : S_LABEL);
        if (!has) {
            cv_text(24, y, &FONT_XS, "(EMPTY)", cur ? S_BLACK : S_TEXT);
            continue;
        }
        e = put_int(t, w.size);
        e = put(e, "x");
        put_int(e, w.frames);
        cv_text(24, y, &FONT_XS, t, cur ? S_BLACK : S_LABEL);
        if (uwt_user[k] < 0) {
            put(t, "NOT USED");
        } else {
            e = put(t, user_name[uwt_user[k]]);
            if (uwt_users[k] > 1)
                e = put(e, " +"), put_int(e, uwt_users[k] - 1);
        }
        text_in(90, y, &FONT_XS, t, 146, cur ? S_BLACK : S_TEXT);
    }
}

/* Surge's FX grid: a column each for scene A's inserts, scene B's, the sends, the globals, two rows a column (the
 * slots 0..7 above, 8..15 below); the slot edited in orange. ALGO moves across, PRESET up and down */
static int fx_slot(int c, int r) { return (r < 2 ? 0 : 8) + c * 2 + (r & 1); }

static void fx_move(int dc, int dr)
{
    int s = ui.sub[PG_FX], c = (s & 7) >> 1, r = (s >= 8 ? 2 : 0) + (s & 1);
    c = ((c + dc) % 4 + 4) % 4;
    r = ((r + dr) % 4 + 4) % 4;
    ui.sub[PG_FX] = fx_slot(c, r);
    ui.dirty_main = ui.dirty_foot = ui.dirty_top = 1;
}

static void draw_fx(void)
{
    static const char *const COL[4] = {"A INSERT", "B INSERT", "SEND", "GLOBAL"};
    int c, r;
    for (c = 0; c < 4; c++) {
        cv_text(4 + c * 59, HEAD_H + 4, &FONT_T, COL[c], S_LABEL);
        for (r = 0; r < 4; r++) {
            int s = fx_slot(c, r), t = (int)sfm_patch.v[G_FX + s * FX_N], y = HEAD_H + 18 + r * 28;
            int cur = s == ui.sub[PG_FX], off = !t || ((int)sfm_patch.v[G_FX_DISABLE] >> s & 1);
            uint16_t bg = cur ? S_ORANGE : off ? S_LINE : S_PANEL, fg = cur ? S_BLACK : off ? S_LABEL : S_TEXT;
            cv_rect(2 + c * 59, y, 56, 25, bg);
            text_in(5 + c * 59, y + 6, &FONT_T, t > 0 && t < NFXT ? N_FXT[t] : "-", 52, fg);
        }
    }
    cv_text(4, HEAD_H + 133, &FONT_T, "ALGO: ACROSS   PRESET: UP / DOWN", S_LABEL);
}

static void draw_arp(void)
{
    static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    char t[48], *e;
    uint8_t keys[16];
    int n = sfm_arp_held(keys, 16), cur = sfm_arp_playing(), i;
    e = put(t, sfm_arp.on ? "ON  " : "OFF  ");
    e = put(e, N_ARPM[(int)arp_v[ARP_MODE]]);
    e = put(e, "  ");
    put(e, N_ARPR[(int)arp_v[ARP_RATE]]);
    cv_text(8, HEAD_H + 4, &FONT_S, t, sfm_arp.on ? S_ORANGE : S_LABEL);
    e = put(put_int(t, (int32_t)(sfm_tempo() + 0.5f)), " BPM");   /* the tempo now, and whose */
    e = put(e, sfm_tempo_ext() ? " MIDI" : (int)arp_v[ARP_CLOCK] == ARP_MIDI ? " (NO CLOCK)" : "");
    e = put(put_int(put(e, "   "), (int32_t)arp_v[ARP_OCT]), arp_v[ARP_OCT] > 1.5f ? " OCTAVES" : " OCTAVE");
    if (arp_v[ARP_LATCH] > 0.5f)
        put(e, "   LATCH");
    cv_text(8, HEAD_H + 22, &FONT_T, t, S_TEXT);
    if (!sfm_arp.on) {
        cv_text(8, HEAD_H + 44, &FONT_T, "K1 TURNS IT ON. HOLD NOTES AND IT PLAYS", S_LABEL);
        cv_text(8, HEAD_H + 58, &FONT_T, "THEM IN TURN. ARP AGAIN: THE EFFECTS", S_LABEL);
        return;
    }
    if (!n) {
        cv_text(8, HEAD_H + 44, &FONT_T, "HOLD SOME NOTES", S_LABEL);
        return;
    }
    for (i = 0; i < n; i++) {           /* the notes it holds, the one playing in orange */
        int x = 4 + (i % 8) * 29, y = HEAD_H + 40 + (i / 8) * 24, on = cur >= 0 && cur % 12 == keys[i] % 12;
        e = put(t, NN[keys[i] % 12]);
        put_int(e, keys[i] / 12 - 1);
        cv_rect(x, y, 27, 20, on ? S_ORANGE : S_PANEL);
        cv_text(x + 3, y + 5, &FONT_T, t, on ? S_BLACK : S_TEXT);
    }
}

static void draw_mods(void)
{
    int *l = mod_l;
    int n = mods_list(l), first, line;
    if (ui.mod_cur > n)
        ui.mod_cur = n;
    first = ui.mod_cur - 4;
    if (first > n + 1 - 9)
        first = n + 1 - 9;
    if (first < 0)
        first = 0;
    for (line = 0; line < 9 && first + line <= n; line++) {
        int y = HEAD_H + 2 + line * 16, cur = first + line == ui.mod_cur;
        if (cur)
            cv_rect(0, y, 240, 16, S_MOD);
        if (first + line == n) {        /* the last row: a new routing */
            text_in(4, y + 2, &FONT_T, n ? "+ NEW  (HOLD EDIT)" : "+ NEW  (HOLD EDIT: NO ROUTINGS YET)", 232,
                    cur ? S_BLACK : S_LABEL);
            continue;
        }
        {
            const sfm_mod_t *m = &sfm_patch.mod[l[first + line]];
            uint16_t c = cur ? S_BLACK : m->muted ? S_LABEL : S_TEXT;
            char a[24], b[40], dp[16];
            par_t p = par_of(m->dst);
            src_name(a, m->src);
            dst_name(b, m->dst);
            fmt_depth(dp, &p, m->depth);
            text_in(4, y + 2, &FONT_T, a, 62, c);
            text_in(68, y + 2, &FONT_T, b, 110, c);
            text_in(180, y + 2, &FONT_T, m->muted ? "MUTED" : dp, 58, c);
        }
    }
}

/* SEQ's page: the 16 steps as bars from the middle (the loop's in orange, the step chosen in white) */
static void draw_step(void)             /* the LFO page's steps row: the LFO's 16 steps, its loop */
{
    const sfm_seq_t *q = &sfm_patch.seq[ui.scene][ui.sub[PG_LFO]];
    int k, mid = HEAD_H + 62;
    char t[40];
    cv_rect(8, mid, 224, 1, S_LINE);
    for (k = 0; k < 16; k++) {
        int x = 8 + k * 14, h = (int)(f_clamp(q->steps[k], -1.0f, 1.0f) * 56.0f);
        uint16_t c = k == ui.lstep ? S_WHITE : k >= q->loop_start && k <= q->loop_end ? S_ORANGE : S_PANEL;
        if (h >= 0)
            cv_rect(x, mid - h, 12, h + 1, c);
        else
            cv_rect(x, mid, 12, 1 - h, c);
        if (k == ui.lstep)
            cv_rect(x, mid + 60, 12, 2, S_WHITE);
    }
    put_int(put(put_int(put(t, "LOOP "), q->loop_start + 1), "-"), q->loop_end + 1);
    cv_text(8, HEAD_H + 128, &FONT_T, t, S_LABEL);
}

/* the note sequencer: two rows of eight steps, each its note (an accent orange, a rest a dash, a sustain a bar from
 * the step before); the step chosen outlined, the step playing underlined green */
static void draw_seq(void)
{
    static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    int k, len = sfm_nseq.len, now = sfm_nseq_step(), pg = ui.step_cur >> 4;
    char t[48], *e;
    for (k = 0; k < SEQ_STEPS; k++) {   /* all 64, small: kind, the 16 shown, the playing step */
        int x = 4 + k * 58 / 16 + (k >> 4) * 2, ty = sfm_nseq.type[k];
        uint16_t c = k >= len ? S_LINE : ty == SEQ_ACCENT ? S_ORANGE : ty == SEQ_NOTE ? S_TEXT
                   : ty == SEQ_TIE ? S_LABEL : S_PANEL;
        cv_rect(x, HEAD_H + 4, 3, 8, k == now ? S_MOD : c);
        if (k >> 4 == pg)
            cv_rect(x, HEAD_H + 14, 3, 1, S_WHITE);
    }
    for (k = 16 * pg; k < 16 * pg + 16; k++) {   /* the cursor's 16, large */
        int i = k & 15, x = 4 + (i & 7) * 29, y = HEAD_H + 22 + (i >> 3) * 44, ty = sfm_nseq.type[k], n = sfm_nseq.note[k];
        uint16_t bg = k >= len ? S_LINE : ty == SEQ_ACCENT ? S_ORANGE : ty == SEQ_NOTE ? S_PANEL : S_BG;
        cv_rect(x, y, 27, 32, bg);
        if (k < len && ty == SEQ_TIE)
            cv_rect(x - 2, y + 14, 29, 4, S_PANEL);
        else if (k < len && ty == SEQ_REST)
            cv_rect(x + 8, y + 15, 11, 2, S_LABEL);
        else if (k < len) {
            e = put(t, NN[n % 12]);
            put_int(e, n / 12 - 1);
            cv_text(x + 2, y + 8, &FONT_XS, t, ty == SEQ_ACCENT ? S_BLACK : S_TEXT);
        }
        if (k == ui.step_cur) {
            cv_rect(x - 1, y - 1, 29, 1, S_WHITE), cv_rect(x - 1, y + 32, 29, 1, S_WHITE);
            cv_rect(x - 1, y - 1, 1, 34, S_WHITE), cv_rect(x + 27, y - 1, 1, 34, S_WHITE);
        }
        if (k == now)
            cv_rect(x, y + 35, 27, 3, S_MOD);
    }
    e = put(t, sfm_nseq.on ? "PLAYING  " : "STOPPED  ");
    e = put_int(put(e, "STEPS "), 16 * pg + 1);
    e = put_int(put(e, "-"), 16 * pg + 16);
    put(put(e, "  RATE "), N_ARPR[sfm_nseq.rate]);
    cv_text(4, HEAD_H + 112, &FONT_XS, t, sfm_nseq.on ? S_MOD : S_LABEL);
    cv_text(4, HEAD_H + 132, &FONT_T, "KEYS: A NOTE   SEQ: A REST   PLAY: START", S_LABEL);
}

static void draw_mix(void)
{
    /* six columns: each source's level bar, its name, then M (mute), S (solo) and its route under it; the source
     * SELECT chose (K1-K4's) in a white box, its name in orange */
    static const char *const SN[MX_NSRC] = {"OSC1", "OSC2", "OSC3", "R1X2", "R2X3", "NOISE"};
    const float *sc = sfm_patch.v + SFM_SC(ui.scene);
    int s, cur = ui.row[PG_MIX] < MX_NSRC ? ui.row[PG_MIX] : 0;
    for (s = 0; s < MX_NSRC; s++) {
        const float *m = sc + S_MIX + s * MX_N;
        int x = s * 40, bh = 62, h = (int)(f_clamp(m[MX_LEVEL], 0.0f, 1.0f) * (float)(bh - 2)), y0 = HEAD_H + 7,
            r = (int)m[MX_ROUTE], mu = m[MX_MUTE] > 0.5f;
        const char *rt = r == 0 ? "F1" : r == 1 ? "BT" : "F2";
        if (s == cur) {
            int y1 = HEAD_H + 3, y2 = MAIN_H - 3;
            cv_rect(x + 1, y1, 38, 1, S_WHITE);
            cv_rect(x + 1, y2, 38, 1, S_WHITE);
            cv_rect(x + 1, y1, 1, y2 - y1 + 1, S_WHITE);
            cv_rect(x + 38, y1, 1, y2 - y1 + 1, S_WHITE);
        }
        cv_rect(x + 12, y0, 16, bh, S_PANEL);
        cv_rect(x + 12, y0 + bh - h, 16, h, mu ? S_LABEL : S_ORANGE);
        cv_text(x + (40 - text_w(&FONT_T, SN[s])) / 2, y0 + bh + 4, &FONT_T, SN[s], s == cur ? S_ORANGE : S_LABEL);
        cv_text(x + (40 - text_w(&FONT_S, "M")) / 2, y0 + bh + 18, &FONT_S, "M", mu ? S_ORANGE : S_PANEL);
        cv_text(x + (40 - text_w(&FONT_S, "S")) / 2, y0 + bh + 36, &FONT_S, "S", m[MX_SOLO] > 0.5f ? S_ORANGE : S_PANEL);
        cv_text(x + (40 - text_w(&FONT_S, rt)) / 2, y0 + bh + 54, &FONT_S, rt, S_LABEL);
    }
}

static void draw_glo(void)
{
    char t[40], *e;
    const float *sc = sfm_patch.v + SFM_SC(ui.scene);
    int sm = (int)sfm_patch.v[G_SCENEMODE];
    e = put(t, "SCENE ");
    e = put(e, ui.scene ? "B" : "A");
    e = put(e, "   ");
    put(e, N_POLY[(int)sc[S_POLYMODE] < 6 ? (int)sc[S_POLYMODE] : 0]);
    cv_text(8, HEAD_H + 4, &FONT_S, t, S_TEXT);
    e = put(t, "SCENE MODE ");
    put(e, N_SMODE[sm & 3]);
    cv_text(8, HEAD_H + 22, &FONT_T, t, S_LABEL);
    e = put(t, "PATCH BY ");
    put(e, sfm_patch.author[0] ? sfm_patch.author : "-");
    text_in(8, HEAD_H + 36, &FONT_T, t, 228, S_LABEL);
    if (sfm_patch.limited) {
        e = put(t, "FM-1 PLAYS IT WITHOUT:");
        cv_text(8, HEAD_H + 52, &FONT_T, t, S_ORANGE);
        e = t;
        *e = 0;
        if (sfm_patch.limited & LIM_FX)
            e = put(e, "FX ");
        if (sfm_patch.limited & LIM_WAVETABLE)
            e = put(e, "WAVETABLE ");
        if (sfm_patch.limited & LIM_OSC)
            e = put(e, "OSC ");
        if (sfm_patch.limited & LIM_UNISON)
            e = put(e, "UNISON>4 ");
        if (sfm_patch.limited & LIM_FILTER)
            e = put(e, "FILTER ");
        if (sfm_patch.limited & LIM_WS)
            e = put(e, "SHAPER ");
        if (sfm_patch.limited & LIM_LFO)
            e = put(e, "MSEG/FORMULA ");
        text_in(8, HEAD_H + 66, &FONT_T, t, 228, S_TEXT);
    }
}

static void draw_trace(const int16_t *tr, uint16_t c, int32_t oy)
{
    int x, py = -1;
    for (x = 0; x < 240; x++) {
        int y = tr[x];
        if (y < 0) {
            py = -1;
            continue;
        }
        y += HEAD_H;
        if (py >= 0)
            cv_line(x - 1, py, x, y, c);
        py = y;
    }
    (void)oy;
}

static void draw_main(void)
{
    char t[40];
    int half;
    page_title(t);
    if (ui.page == PG_OSC || ui.page == PG_FILT || ui.page == PG_ENV || ui.page == PG_LFO)
        make_pic();
    for (half = 0; half < 2; half++) {
        int32_t oy = half * (MAIN_H / 2);
        cv_begin(240, MAIN_H / 2, S_BG);
        cv_oy = -oy;                    /* the whole area's coordinates; this half keeps its own rows */
        cv_rect(0, 0, 240, HEAD_H, S_PANEL);
        if (ui.mod_on && !list_page(ui.page)) {
            char m[24];                 /* the armed source, in Surge's modulation green */
            int w;
            src_name(m, ui.mod_src);
            w = text_w(&FONT_XS, m);
            cv_rect(0, 0, w + 8, HEAD_H, S_MOD);
            cv_text(4, 1, &FONT_XS, m, S_BLACK);
            text_in(w + 12, 1, &FONT_XS, t, 160 - w, S_ORANGE);
        } else
            cv_text(4, 1, &FONT_XS, t, S_ORANGE);
        if (!list_page(ui.page)) {      /* SELECT: pages of four */
            rows_t r = page_rows(ui.page, ui.sub[ui.page]);
            char pg[16], *e = put(pg, "PAGE ");
            e = put_int(e, (ui.row[ui.page] < r.rows ? ui.row[ui.page] : 0) + 1);
            e = put(e, "/");
            put_int(e, r.rows);
            cv_text(236 - text_w(&FONT_XS, pg), 1, &FONT_XS, pg, S_TEXT);
        }
        switch (ui.page) {
        case PG_BROWSE: draw_list(oy); break;
        case PG_PERF: draw_perf(); break;
        case PG_SAVE: draw_save(); break;
        case PG_WTS: draw_wts(); break;
        case PG_MODS: draw_mods(); break;
        case PG_STEP: draw_seq(); break;
        case PG_FX: draw_fx(); break;
        case PG_MIX: draw_mix(); break;
        case PG_GLO: draw_glo(); break;
        case PG_ARP: draw_arp(); break;
        default:
            if (lsteps()) {
                draw_step();
                break;
            }
            cv_rect(0, HEAD_H + PIC_H / 2, 240, 1, S_LINE);
            if (ui.page == PG_FILT)
                draw_trace(pic2, S_LABEL, oy);
            draw_trace(pic, S_ORANGE, oy);
            if (ui.page == PG_FILT && pic[0] < 0)
                cv_text(70, HEAD_H + 60, &FONT_XS, "NO RESPONSE TO DRAW", S_LABEL);
            if (ui.page == PG_OSC && pic[0] < 0)
                cv_text((int)sfm_patch.v[SFM_SC(ui.scene) + S_OSC + ui.sub[PG_OSC] * O_N + O_TYPE] == OT_TWIST ? 66 : 62,
                        HEAD_H + 60, &FONT_XS,
                        (int)sfm_patch.v[SFM_SC(ui.scene) + S_OSC + ui.sub[PG_OSC] * O_N + O_TYPE] == OT_TWIST
                            ? "A TWIST: NO PICTURE" : "A STRING: NO PICTURE", S_LABEL);
            if (ui.page == PG_OSC &&
                SFM_OSC_TABLE((int)sfm_patch.v[SFM_SC(ui.scene) + S_OSC + ui.sub[PG_OSC] * O_N + O_TYPE])) {   /* its table: place, size, a patch with it */
                sfm_wt_t w;
                const char *who;
                char wl[64], *e;
                int a = wt_info(ui.scene, ui.sub[PG_OSC], &w, &who);
                if (a < 0)
                    put(wl, "NO TABLE: A SAW PLAYS");
                else {
                    e = put_int(put(put_int(put(wl, "TABLE "), a + 1), "/"), wt_count());
                    e = put_int(put(put_int(put(e, "  "), w.size), " X "), w.frames);
                    if (who[0])
                        put(put(e, "  "), who);
                }
                text_in(4, HEAD_H + 2, &FONT_XS, wl, 232, S_LABEL);
            }
            break;
        }
        cv_oy = 0;
        if (!half && ov_on())
            cv_blit_from(0, MAIN_Y, HEAD_H);   /* (the title under the value overlay) */
        else
            cv_blit(0, MAIN_Y + (uint32_t)oy);
    }
    if (ui.page == PG_PERF) {           /* the patch's name, large */
        char l[2][40];
        int n = name_lines(sfm_patch.name[0] ? sfm_patch.name : "INIT", l);
        big_text(4, MAIN_Y + HEAD_H + (n > 1 ? 8 : 24), 232, l[0], S_ORANGE, S_BG, 0);
        if (n > 1)
            big_text(4, MAIN_Y + HEAD_H + 44, 232, l[1], S_ORANGE, S_BG, 0);
    }
}

/* the footer: the focused row's four, as Surge's sliders */
static void draw_foot(void)
{
    char t[24];
    int j;
    cv_begin(240, FOOT_H, S_BG);
    cv_rect(0, 0, 240, 1, S_PANEL);
    if (ui.page == PG_PERF) {           /* the knobs' four macros: name, first target, value */
        for (j = 0; j < 4; j++) {
            int i = j + 4 * ui.mbank, x = j * 60, n;
            char m[16], tg[40];
            int bip = sfm_patch.macro_bip >> i & 1;
            float z = bip ? 0.5f : 0.0f, a = bip ? 0.5f + 0.5f * sfm_patch.macro[i] : sfm_patch.macro[i];
            if (j)
                cv_rect(x, 1, 1, FOOT_H - 1, S_LINE);
            text_in(x + 3, 2, &FONT_T, macro_name(i, m), 54, S_LABEL);
            n = macro_targets(i, tg);
            if (!n)
                put(tg, "NO TARGET");
            else if (n > 1) {
                char *e = tg;
                while (*e)
                    e++;
                put_int(put(e, " +"), n - 1);
            }
            text_in(x + 3, 15, &FONT_T, tg, 56, n ? S_ORANGE : S_PANEL);
            cv_rect(x + 3, 32, 54, 3, S_PANEL);
            {
                int x0 = x + 3 + (int)(f_min(a, z) * 54.0f), x1 = x + 3 + (int)(f_max(a, z) * 54.0f);
                cv_rect(x0, 32, x1 - x0 + 1, 3, S_ORANGE);
                cv_rect(x + 2 + (int)(a * 54.0f), 30, 3, 7, S_TEXT);
            }
        }
        cv_blit(0, FOOT_Y);
        return;
    }
    if (ui.page == PG_MODS || ui.page == PG_STEP || lsteps()) {   /* four columns: a name over its value */
        int *l = mod_l;
        char v[4][40];
        static const char *const MN[4] = {"ROUTING", "SOURCE", "TARGET", "DEPTH"};
        static const char *const SN[4] = {"STEP", "VALUE", "LOOP START", "LOOP END"};
        static const char *const QN[4] = {"STEP", "TYPE", "LENGTH", "RATE"};
        const char *const *nm = ui.page == PG_MODS ? MN : ui.page == PG_STEP ? QN : SN;
        (void)l;
        for (j = 0; j < 4; j++)
            put(v[j], "-");
        if (ui.page == PG_MODS) {
            mods_vals(v);
        } else if (ui.page == PG_STEP) {
            put_int(v[0], ui.step_cur + 1);
            put(v[1], SEQ_T[sfm_nseq.type[ui.step_cur] % SEQ_NTYPES]);
            put_int(v[2], sfm_nseq.len);
            put(v[3], N_ARPR[sfm_nseq.rate]);
        } else {
            const sfm_seq_t *q = &sfm_patch.seq[ui.scene][ui.sub[PG_LFO]];
            put_int(v[0], ui.lstep + 1);
            put_fix(v[1], q->steps[ui.lstep], 2);
            put_int(v[2], q->loop_start + 1);
            put_int(v[3], q->loop_end + 1);
        }
        for (j = 0; j < 4; j++) {
            if (j)
                cv_rect(j * 60, 1, 1, FOOT_H - 1, S_LINE);
            text_in(j * 60 + 3, 2, &FONT_T, nm[j], 54, S_LABEL);
            text_in(j * 60 + 3, 15, &FONT_T, v[j], 56, ui.page == PG_MODS && j == 3 ? S_MOD : S_TEXT);
        }
        cv_blit(0, FOOT_Y);
        return;
    }
    if (ui.page == PG_BROWSE || ui.page == PG_SAVE || ui.page == PG_MODS || ui.page == PG_WTS) {
        char *e;
        if (ui.page == PG_BROWSE) {     /* K1-K4: the preset's place, the copy; in USER, paste and delete */
            static const char *const BN[4] = {"PRESET", "COPY", "PASTE", "DELETE"};
            const char *nm, *ct;
            int k = view_pos(), cols = ui.cat == CAT_USER ? 4 : 2;
            e = put_int(t, k < 0 ? 0 : k + 1);
            e = put(e, " / ");
            put_int(e, view_n);
            for (j = 0; j < cols; j++) {
                if (j)
                    cv_rect(j * 60, 1, 1, FOOT_H - 1, S_LINE);
                text_in(j * 60 + 3, 2, &FONT_T, BN[j], 54, S_LABEL);
            }
            text_in(3, 15, &FONT_T, t, 56, S_TEXT);
            if (ui.clip >= 0)
                patch_line(ui.clip, &nm, &ct);
            text_in(63, 15, &FONT_T, ui.clip >= 0 ? nm : "-", 56, S_TEXT);
            if (cols == 4) {
                text_in(123, 15, &FONT_T, "TURN TWICE", 56, S_TEXT);
                text_in(183, 15, &FONT_T, "TURN TWICE", 56, S_TEXT);
            }
        } else if (ui.page == PG_WTS) {
            cv_text(4, 4, &FONT_XS, "SAVE: DELETE IT, KEEP THE NEW", S_TEXT);
            cv_text(4, 21, &FONT_T, "PRESET / K1: WAVETABLE  OTHER: LEAVE", S_LABEL);
        } else if (ui.page == PG_MODS) {
            cv_text(4, 4, &FONT_XS, "K1 DEPTH  K2 MUTE  K4 REMOVE", S_TEXT);
            cv_text(4, 21, &FONT_T, "SELECT: ROUTING   REC ON A PAGE: ADD", S_LABEL);
        } else {
            cv_text(4, 4, &FONT_XS, "SAVE: SAVE HERE", S_TEXT);
            cv_text(4, 21, &FONT_T, "PRESET / K1: SLOT  OTHER: LEAVE", S_LABEL);
        }
        cv_blit(0, FOOT_Y);
        return;
    }
    {
        rows_t r = page_rows(ui.page, ui.sub[ui.page]);
        int row = ui.row[ui.page] < r.rows ? ui.row[ui.page] : 0;
        for (j = 0; j < 4; j++) {
            int id = entry_id(r.p[row][j]), x = j * 60;
            par_t p;
            float v, a, z;
            if (j)
                cv_rect(x, 1, 1, FOOT_H - 1, S_LINE);
            if (id < 0)
                continue;
            p = par_of(id);
            v = *pv(id);
            text_in(x + 3, 2, &FONT_T, p.name, 50, S_LABEL);
            if (ui.mod_on) {            /* the armed source's depth here, in green */
                int k = mod_find(ui.mod_src, id);
                if (!modable(id, &p))
                    put(t, "-");
                else
                    fmt_depth(t, &p, k < 0 ? 0.0f : sfm_patch.mod[k].depth);
                text_in(x + 3, 15, &FONT_T, t, 56, S_MOD);
            } else {
                if (id >= ID_WT) {      /* TABLE: its place of how many */
                    int a = wt_place(ui.scene, id - ID_WT);
                    if (a < 0)
                        put(t, "NONE");
                    else
                        put_int(put(put_int(t, a + 1), "/"), wt_count());
                } else if (id == ID_ARP + ARP_TEMPO && sfm_tempo_ext())   /* the MIDI clock's tempo */
                    put_int(put(t, "EXT "), (int32_t)(sfm_tempo() + 0.5f));
                else
                    fmt_val(t, &p, v);
                text_in(x + 3, 15, &FONT_T, t, 56, S_TEXT);
            }
            /* the slider: its track, the value from zero (or the bottom), Surge's handle */
            cv_rect(x + 3, 32, 54, 3, S_PANEL);
            a = (v - p.lo) / (p.hi - p.lo);
            z = p.lo < 0.0f && p.hi > 0.0f && !stepped(&p) ? -p.lo / (p.hi - p.lo) : 0.0f;
            a = f_clamp(a, 0.0f, 1.0f);
            {
                int x0 = x + 3 + (int)(f_min(a, z) * 54.0f), x1 = x + 3 + (int)(f_max(a, z) * 54.0f);
                cv_rect(x0, 32, x1 - x0 + 1, 3, S_ORANGE);
                cv_rect(x + 2 + (int)(a * 54.0f), 30, 3, 7, S_TEXT);
            }
            {                           /* modulation, as Surge draws it: a green bar from the value as far as the
                                         * depths reach (with REC, the armed source's alone) */
                float up, dn, r = p.hi - p.lo;
                if (ui.mod_on) {
                    int k = mod_find(ui.mod_src, id);
                    float dd = k < 0 ? 0.0f : sfm_patch.mod[k].depth;
                    up = dd > 0.0f ? dd : 0.0f, dn = dd < 0.0f ? -dd : 0.0f;
                } else
                    mod_span(id, &up, &dn);
                if (up > 0.0f || dn > 0.0f) {
                    float lo = f_clamp(a - dn / r, 0.0f, 1.0f), hi = f_clamp(a + up / r, 0.0f, 1.0f);
                    int x0 = x + 3 + (int)(lo * 54.0f), x1 = x + 3 + (int)(hi * 54.0f);
                    cv_rect(x0, 27, x1 - x0 + 1, 2, S_MOD);
                    cv_rect(x + 53, 4, 4, 4, S_MOD);
                }
            }
        }
    }
    cv_blit(0, FOOT_Y);
}

/* ================================================================ the frame */
void app_frame(void)
{
    static uint32_t msg_was, cpu_at, arp_at;
    static int was_loaded = 1;
    int v;
    input();
    wt_poll();
    if (ui.want >= 0 && load_now(ui.want)) {
        ui.want = -1;
        ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
    }
    v = sfm_loaded();
    if (v && !was_loaded)               /* the render took the patch: draw its name, its pages */
        ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
    was_loaded = v;
    if (rx.save && sfm_loaded()) {
        int s = rx.save - 1;
        rx.save = 0;
        if (save_user(s))
            app_say("LOADED, NOT SAVED", "THE STORE IS FULL");
        else {
            ui.patch = (int)bank_n + s;
            view_sync();
            settings_save();
            app_say("SAVED TO USER", user_name[s]);
            ui.dirty_main = ui.dirty_foot = 1;
            keep_tables();
        }
    }
    if (rx.on && plat_ms() - rx.at > 3000u) {   /* a transfer that stopped */
        rx.on = 0;
        app_say("NOT LOADED", "THE TRANSFER STOPPED");
        if (!cb.on)
            rx_unpark();
    }
    if (rx.park && !rx.on && !cb.on && ui.want < 0 && sfm_parked())   /* parked for a transfer that loaded nothing */
        rx_unpark();
    if (cb.on && !rx.on && plat_ms() - cb.ms > 5000u) {   /* a bank that stopped coming: the built-in one */
        cb.on = 0;
        rx.park = 0;
        app_say("BANK NOT KEPT", "THE TRANSFER STOPPED");
        banks_changed();
    }
    v = sfm_active();
    if (v != ui.voices) {
        ui.voices = v;
        ui.dirty_top = 1;
    }
    if (ui.page == PG_ARP && sfm_arp.on && plat_ms() - arp_at > 50u) {   /* its notes, as it plays */
        int k = sfm_arp_playing();
        arp_at = plat_ms();
        if (k != ui.arp_shown)
            ui.arp_shown = k, ui.dirty_main = 1;
    }
    {                                   /* the note sequencer's playing step (its green mark), as it plays */
        static int seq_shown = -1;
        int k = ui.page == PG_STEP ? sfm_nseq_step() : -1;
        if (k != seq_shown)
            seq_shown = k, ui.dirty_main = ui.page == PG_STEP ? 1 : ui.dirty_main;
    }
    if (plat_ms() - cpu_at > 500u) {
        int c = (int)plat_cpu_pct();
        cpu_at = plat_ms();
        if (c != ui.cpu) {
            ui.cpu = c;
            ui.dirty_top = 1;
        }
    }
    if (ui.pj_at && (int32_t)(plat_ms() - ui.pj_at) >= 0 && !ui.hold)
        pj_save();                      /* the patch and octave: a record in the patch journal (app.c), no erase */
    /* the settings (the arpeggiator's) saved 3 s after the last change, once nothing sounds: a save erases a flash
     * sector (sliced, app.h FM1B_ERASE_SLICED, but it still stops the LEDs' scan for ~10 ms); a minute at most */
    if (ui.set_dirty_at && (int32_t)(plat_ms() - ui.set_dirty_at) >= 0 && !ui.hold && !ui.keys &&
        ((sfm_active() == 0 && sfm_arp_playing() < 0) || (int32_t)(plat_ms() - ui.set_dirty_at) >= 60000))
        settings_save();
    {                                   /* the value overlay and the help card: gone after their time */
        static uint32_t ov_was;
        if (ui.help >= 0 && (int32_t)(ui.help_until - plat_ms()) <= 0 && !(ui.btn >> ui.help & 1u))
            ui.help = -1, ui.dirty_main = 1;
        if (ov_was && (int32_t)(ui.ov_until - plat_ms()) <= 0)
            ov_was = 0, ui.dirty_main = ui.dirty_top = 1;
        if ((int32_t)(ui.ov_until - plat_ms()) > 0)
            ov_was = 1;
    }
    if (msg_was && plat_ms() >= msg_was) {
        msg_was = 0;
        ui.dirty_top = 1;
    }
    if (ui.msg_until > plat_ms())
        msg_was = ui.msg_until;
    {                                   /* the value overlay over the top bar: the page under it goes on drawing */
        int ov = 0;
        if (ui.dirty_top) {
            ui.dirty_top = 0;
            if (ov_on())
                ov = 1;
            else
                draw_top();
        }
        if (ui.dirty_main) {            /* under the help card the page waits (drawn, then covered, it showed
                                         * through): only the card, its page once it goes */
            ui.dirty_main = 0;
            if (ui.help >= 0)
                draw_help();
            else {
                draw_main();
                ov |= ov_on();
            }
        }
        if (ov)
            draw_overlay();
    }
    if (ui.dirty_foot) {
        ui.dirty_foot = 0;
        draw_foot();
    }
    {
        plat_leds(1u << PB[ui.page] | (ui.mod_on ? 1u << B_REC : 0u) | (sfm_nseq.on ? LED_PLAY_GREEN : 0u),
                  ui.keys);
        plat_play_red(0);
    }
}

/* ================================================================ the host simulator's checks */
#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (ui_eq(what, "patch"))
        *got = ui.patch;
    else if (ui_eq(what, "page"))
        *got = ui.page;
    else if (ui_eq(what, "scene"))
        *got = ui.scene;
    else if (ui_eq(what, "nfactory"))
        *got = (int)bank_n;
    else if (ui_eq(what, "rx_loaded"))
        *got = (int)rx.loaded;
    else if (ui_eq(what, "limited"))
        *got = sfm_patch.limited;
    else if (ui_eq(what, "voices"))
        *got = sfm_active();
    else if (what[0] == 'v' && what[1] == '_') {   /* v_N: value N of sfm_patch, x 100 */
        int id = 0, k = 2;
        while (what[k] >= '0' && what[k] <= '9')
            id = id * 10 + (what[k++] - '0');
        if (id >= SFM_NP)
            return 0;
        *got = (int)(sfm_patch.v[id] * 100.0f + (sfm_patch.v[id] < 0.0f ? -0.5f : 0.5f));
    } else if (ui_eq(what, "nmod")) {
        int i, n = 0;
        for (i = 0; i < sfm_patch.nmod; i++)
            n += sfm_patch.mod[i].dst != MOD_FREE;
        *got = n;
    } else if (ui_eq(what, "mod_on")) {
        *got = ui.mod_on;
    } else if (ui_eq(what, "bank")) {   /* the patch playing: 0 factory, 1 user */
        *got = ui.patch >= (int)bank_n;
    } else if (ui_eq(what, "cat")) {    /* the browser's category: 255 ALL, 253 FAVOURITES, 252 USER, else a number */
        *got = ui.cat;
    } else if (ui_eq(what, "fav")) {    /* favourites marked */
        int i, n = 0;
        for (i = 0; i < SFM_USER_N; i++)
            n += ui.fav[i >> 5] >> (i & 31) & 1u;
        *got = n;
    } else if (ui_eq(what, "step_seq")) {   /* the LFO page's LFO: a step sequencer */
        *got = (int)*step_shape() == LT_STEPSEQ;
    } else if (ui_eq(what, "step_val")) {   /* its step chosen, x 100 */
        float v = sfm_patch.seq[ui.scene][ui.sub[PG_LFO]].steps[ui.lstep];
        *got = (int)(v * 100.0f + (v < 0.0f ? -0.5f : 0.5f));
    } else if (ui_eq(what, "loop_end")) {
        *got = sfm_patch.seq[ui.scene][ui.sub[PG_LFO]].loop_end + 1;
    } else if (ui_eq(what, "seq_on")) {     /* the note sequencer */
        *got = sfm_nseq.on;
    } else if (ui_eq(what, "seq_step")) {   /* its step chosen (1-16) */
        *got = ui.step_cur + 1;
    } else if (ui_eq(what, "seq_type")) {   /* that step's kind: 0 rest, 1 accent, 2 sustain, 3 note */
        *got = sfm_nseq.type[ui.step_cur];
    } else if (ui_eq(what, "seq_note")) {   /* step 1's note */
        *got = sfm_nseq.note[0];
    } else if (ui_eq(what, "seq_len")) {
        *got = sfm_nseq.len;
    } else if (ui_eq(what, "scene")) {
        *got = ui.scene;
    } else if (ui_eq(what, "row")) {        /* the page's row (SELECT) */
        *got = ui.row[ui.page];
    } else if (ui_eq(what, "armed")) {      /* the source REC arms (MS_*) */
        *got = ui.mod_src;
    } else if (ui_eq(what, "mod_src")) {    /* the routing chosen: its source (MS_*), -1 none */
        int *l = mod_l;
        int n = mods_list(l);
        *got = ui.mod_cur < n ? sfm_patch.mod[l[ui.mod_cur]].src : -1;
    } else if (ui_eq(what, "mbank")) {
        *got = ui.mbank;
    } else if (what[0] == 'm' && what[1] == '_') {   /* m_N: macro N (1..8), x 1000 */
        int i = what[2] - '1';
        if (i < 0 || i > 7)
            return 0;
        *got = (int)(sfm_patch.macro[i] * 1000.0f + 0.5f);
    } else if (ui_eq(what, "help")) {
        *got = ui.help;
    } else if (ui_eq(what, "overlay")) {
        *got = (int32_t)(ui.ov_until - plat_ms()) > 0;
    } else if (ui_eq(what, "view_n")) {
        *got = view_n;
    } else if (ui_eq(what, "in_view")) {
        *got = view_pos() >= 0;
    } else if (ui_eq(what, "fx_slot")) {
        *got = ui.sub[PG_FX];
    } else if (ui_eq(what, "user_tables")) {   /* the user wavetables stored */
        sfm_wt_t w;
        int k, n = 0;
        for (k = 0; k < UWT_N; k++)
            n += uwt_get(k, &w);
        *got = n;
    } else if (ui_eq(what, "wt_place")) {   /* the OSC page's oscillator's table: its place in the list, -1 none */
        *got = wt_place(ui.scene, ui.sub[PG_OSC]);
    } else if (ui_eq(what, "wt_count")) {
        *got = wt_count();
    } else if (ui_eq(what, "user_saved")) {
        int i, n = 0;
        for (i = 0; i < SFM_USER_N; i++)
            n += user_name[i][0] != 0;
        *got = n;
    } else
        return 0;
    return 1;
}
#endif
