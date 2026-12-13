/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's pages, controls and drawing (part of app.c's unity build), in Surge XT's colours and words. */

/* ================================================================ pages: rows of four parameters */
#define GLB(i) (0x4000 | (i))           /* a global parameter (else a scene's, by its number in the scene) */
#define NONE_ (-1)
#define MAXROWS 5

typedef struct {
    int16_t p[MAXROWS][4];
    uint8_t rows;
} rows_t;

static int page_subs(int pg)
{
    switch (pg) {
    case PG_OSC: return 3;
    case PG_FILT: return 2;
    case PG_ENV: return 2;
    case PG_LFO: return 12;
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
        break;
    }
    case PG_MIX: {
        static const int8_t s4[4] = {MX_O1, MX_O2, MX_O3, MX_NOISE};
        for (j = 0; j < 4; j++) {
            r.p[0][j] = (int16_t)(S_MIX + s4[j] * MX_N + MX_LEVEL);
            r.p[2][j] = (int16_t)(S_MIX + s4[j] * MX_N + MX_MUTE);
            r.p[3][j] = (int16_t)(S_MIX + s4[j] * MX_N + MX_ROUTE);
        }
        r.p[1][0] = S_MIX + MX_RING12 * MX_N + MX_LEVEL, r.p[1][1] = S_MIX + MX_RING23 * MX_N + MX_LEVEL;
        r.p[1][2] = S_LEVEL_PFG, r.p[1][3] = S_NOISECOL;
        r.p[4][0] = S_MIX + MX_RING12 * MX_N + MX_MUTE, r.p[4][1] = S_MIX + MX_RING23 * MX_N + MX_MUTE;
        r.p[4][2] = S_MIX + MX_RING12 * MX_N + MX_ROUTE, r.p[4][3] = S_MIX + MX_RING23 * MX_N + MX_ROUTE;
        r.rows = 5;
        break;
    }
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
        static const int8_t l[4][4] = {{L_SHAPE, L_RATE, L_MAG, L_DEFORM}, {L_PHASE, L_TRIG, L_UNI, -1},
                                       {L_DELAY, L_ATTACK, L_HOLD, L_DECAY}, {L_SUSTAIN, L_RELEASE, -1, -1}};
        for (i = 0; i < 4; i++)
            for (j = 0; j < 4; j++)
                r.p[i][j] = l[i][j] < 0 ? NONE_ : (int16_t)(b + l[i][j]);
        r.rows = 4;
        break;
    }
    case PG_GLO:
        r.p[0][0] = S_POLYMODE, r.p[0][1] = S_PORTA, r.p[0][2] = S_OCTAVE, r.p[0][3] = S_PITCH;
        r.p[1][0] = S_VOLUME, r.p[1][1] = S_PAN, r.p[1][2] = S_PAN2, r.p[1][3] = S_DRIFT;
        r.p[2][0] = S_FM_SWITCH, r.p[2][1] = S_FM_DEPTH, r.p[2][2] = S_PBRANGE_UP, r.p[2][3] = S_PBRANGE_DN;
        r.p[3][0] = GLB(G_VOLUME), r.p[3][1] = GLB(G_SCENEMODE), r.p[3][2] = GLB(G_SPLITKEY);
        r.p[3][3] = GLB(G_POLYLIMIT);
        r.p[4][0] = S_KTRKROOT;
        r.rows = 5;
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
    return SFM_SC(ui.scene) + e;
}

static int modulated(int id)
{
    int i;
    for (i = 0; i < sfm_patch.nmod; i++)
        if (sfm_patch.mod[i].dst == id && !sfm_patch.mod[i].muted)
            return 1;
    return 0;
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

static void edit(int e, int32_t d)
{
    int id = entry_id(e);
    par_t p;
    float v, step;
    if (id < 0)
        return;
    p = par_of(id);
    v = sfm_patch.v[id];
    if (stepped(&p)) {
        step = 1.0f;
        v = (float)(int)(v + (v < 0.0f ? -0.5f : 0.5f));
    } else {
        step = (p.hi - p.lo) * (1.0f / 200.0f);
        if (d > 1 || d < -1)
            step *= 4.0f;               /* a quick turn crosses the range faster */
    }
    v = f_clamp(v + (float)d * step, p.lo, p.hi);
    if (v != sfm_patch.v[id]) {
        sfm_patch.v[id] = v;            /* one float: the render reads it at its next block */
        if (structural(id))
            sfm_touch();
        if (id == G_SCENE_ACTIVE)
            ui.scene = (int)v == 1;
        ui.dirty_main = ui.dirty_foot = 1;
    }
}

/* ================================================================ input */
static void note(int on, int k)
{
    if (on) {
        int n = 53 + k + 12 * ui.oct;
        n = n < 0 ? 0 : n > 127 ? 127 : n;
        ui.key_note[k] = (uint8_t)n;
        sfm_note_on(0, n, 100);
    } else {
        sfm_note_off(0, ui.key_note[k], 64);
    }
}

static void key_input(void)
{
    uint32_t k = plat_keys(), ch = k ^ ui.keys, i, pkt;
    int port;
    for (i = 0; i < NKEYS; i++)
        if (ch >> i & 1u)
            note((int)(k >> i & 1u), (int)i);
    ui.keys = k;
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
        case 0xB0u:
            sfm_cc((int)c, (int)d1, (int)d2);
            break;
        case 0xD0u:
            sfm_aftertouch((int)c, (int)d1);
            break;
        case 0xE0u:
            sfm_pitchbend((int)c, (int)(d1 | d2 << 7));
            break;
        default:
            break;
        }
    }
}

void app_input_only(void) { key_input(); }

static void go_page(int pg)
{
    if (pg != ui.page) {
        ui.page = pg;
        ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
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

static void input(void)
{
    static const uint8_t PB[NPG] = {B_HOME, B_SEL, B_EDIT, B_FX, B_ENV, B_LFO, B_GLO, B_SAVE};
    uint32_t b = plat_buttons(), press = b & ~ui.btn;
    int32_t d;
    int j, pg;
    key_input();
    ui.btn = b;
    if (press & 1u << B_OCTDN && ui.oct > -3)
        ui.oct--, ui.dirty_top = 1, settings_touch();
    if (press & 1u << B_OCTUP && ui.oct < 3)
        ui.oct++, ui.dirty_top = 1, settings_touch();
    if (press & 1u << B_PLAY)
        set_scene(!ui.scene);
    if (ui.page == PG_SAVE && press & 1u << B_SAVE) {
        app_say(save_user(ui.save_slot) ? "NOT SAVED" : "SAVED", sfm_patch.name);
        if (!user_name[ui.save_slot][0])
            app_say("NOT SAVED", "THE STORE IS FULL");
        else
            ui.patch = (int)bank_n + ui.save_slot, settings_save();
        go_page(PG_BROWSE);
        press = 0;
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
        } else {
            choose(ui.patch + d);
        }
    }
    d = plat_enc(EN_ALGO);
    if (d) {
        if (ui.page == PG_BROWSE) {     /* the first patch of the next (or this, back) category */
            const char *nm, *ct;
            char cur[24];
            int i = ui.patch, n = npatches(), k, step = d > 0 ? 1 : -1;
            uint32_t len;
            const uint8_t *p = bank_patch((uint32_t)i, &len);
            cur[0] = 0;
            if (p) {
                packed_names(p, len, &nm, &ct);
                for (k = 0; ct[k] && k < 23; k++)
                    cur[k] = ct[k];
                cur[k] = 0;
            }
            for (k = 0; k < n; k++) {
                i += step;
                if (i < 0 || i >= (int)bank_n)
                    break;
                p = bank_patch((uint32_t)i, &len);
                packed_names(p, len, &nm, &ct);
                if (!ui_eq(ct, cur))
                    break;
            }
            if (step < 0 && i >= 0 && i < (int)bank_n) {   /* back: that category's first */
                p = bank_patch((uint32_t)i, &len);
                packed_names(p, len, &nm, &ct);
                for (k = 0; ct[k] && k < 23; k++)
                    cur[k] = ct[k];
                cur[k] = 0;
                while (i > 0) {
                    p = bank_patch((uint32_t)(i - 1), &len);
                    packed_names(p, len, &nm, &ct);
                    if (!ui_eq(ct, cur))
                        break;
                    i--;
                }
            }
            choose(i < 0 ? npatches() - 1 : i >= npatches() ? 0 : i);
        } else if (page_subs(ui.page) > 1) {
            int n = page_subs(ui.page);
            ui.sub[ui.page] = ((ui.sub[ui.page] + d) % n + n) % n;
            ui.dirty_main = ui.dirty_foot = ui.dirty_top = 1;
        }
    }
    d = plat_enc(EN_SELECT);
    if (d) {
        if (ui.page == PG_BROWSE) {
            choose(ui.patch + d);
        } else if (ui.page != PG_SAVE) {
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
                choose(ui.patch + d);
        } else if (ui.page == PG_SAVE) {
            if (j == 0) {
                ui.save_slot = ((ui.save_slot + d) % SFM_USER_N + SFM_USER_N) % SFM_USER_N;
                ui.dirty_main = ui.dirty_foot = 1;
            }
        } else {
            rows_t r = page_rows(ui.page, ui.sub[ui.page]);
            int row = ui.row[ui.page] < r.rows ? ui.row[ui.page] : 0;
            edit(r.p[row][j], d);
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
#define PIC_H 92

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
    static float L[BLK], R[BLK], s[256];
    sfm_oscp_t q;
    int b, k, n = 0;
    float pitch = 65.876f;              /* 367.5 Hz: two cycles in 240 samples */
    float peakv = 0.05f;
    q.p = sfm_patch.v + SFM_SC(ui.scene) + S_OSC + o * O_N;
    q.fl = sfm_patch.fl + SFM_SC(ui.scene) + S_OSC + o * O_N;
    q.dt = sfm_patch.dt + SFM_SC(ui.scene) + S_OSC + o * O_N;
    osc_start(&os, q, pitch);
    for (b = 0; b < 24; b++) {          /* past the start, then kept */
        for (k = 0; k < BLK; k++)
            L[k] = R[k] = 0.0f;
        osc_run(&os, q, pitch, 0.0f, 0, 0, 1.0f, L, R);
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
    for (k = 0; k < 512; k++)
        ir[k] = filt_tick(&ft, k == 0 ? 1.0f : 0.0f);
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
        put(e, "%");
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

static void page_title(char *t)
{
    static const char *const LN[12] = {"LFO 1", "LFO 2", "LFO 3", "LFO 4", "LFO 5", "LFO 6",
                                       "S-LFO 1", "S-LFO 2", "S-LFO 3", "S-LFO 4", "S-LFO 5", "S-LFO 6"};
    const float *sc = sfm_patch.v + SFM_SC(ui.scene);
    char *e;
    int s = ui.sub[ui.page];
    switch (ui.page) {
    case PG_BROWSE: put(t, "PATCH BROWSER"); break;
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
    int n = npatches(), first = ui.patch - 4, line;
    (void)oy;
    if (first < 0)
        first = 0;
    if (first > n - 9)
        first = n - 9 < 0 ? 0 : n - 9;
    for (line = 0; line < 9 && first + line < n; line++) {
        int i = first + line, y = HEAD_H + 2 + line * 16, cur = i == ui.patch;
        const char *nm, *ct;
        patch_line(i, &nm, &ct);
        if (cur)
            cv_rect(0, y, 240, 16, S_ORANGE);
        {
            int cw = text_w(&FONT_T, ct);
            if (cw > 100)
                cw = 100;
            text_in(4, y, &FONT_XS, nm, 228 - cw, cur ? S_BLACK : S_TEXT);
            text_in(236 - cw, y + 2, &FONT_T, ct, 100, cur ? S_BG : S_LABEL);
        }
    }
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

static void draw_mix(void)
{
    static const char *const SN[MX_NSRC] = {"OSC1", "OSC2", "OSC3", "R1X2", "R2X3", "NOISE"};
    const float *sc = sfm_patch.v + SFM_SC(ui.scene);
    int s;
    for (s = 0; s < MX_NSRC; s++) {
        const float *m = sc + S_MIX + s * MX_N;
        int x = 4 + s * 39, h = (int)(m[MX_LEVEL] * 50.0f), y0 = HEAD_H + 5, r = (int)m[MX_ROUTE];
        cv_rect(x + 12, y0, 12, 52, S_PANEL);
        cv_rect(x + 12, y0 + 52 - h, 12, h, m[MX_MUTE] > 0.5f ? S_LABEL : S_ORANGE);
        cv_text(x + 2, y0 + 55, &FONT_T, SN[s], S_LABEL);
        cv_text(x + 2, y0 + 72, &FONT_T, "M", m[MX_MUTE] > 0.5f ? S_ORANGE : S_PANEL);
        cv_text(x + 12, y0 + 72, &FONT_T, "S", m[MX_SOLO] > 0.5f ? S_ORANGE : S_PANEL);
        cv_text(x + 21, y0 + 72, &FONT_T, r == 0 ? "F1" : r == 1 ? "BT" : "F2", S_LABEL);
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

/* the rows of the page, in the main area's lower part */
static void draw_rows(void)
{
    rows_t r = page_rows(ui.page, ui.sub[ui.page]);
    int i, cur = ui.row[ui.page] < r.rows ? ui.row[ui.page] : 0, y0 = HEAD_H + PIC_H + 2;
    int first = cur > 2 ? cur - 2 : 0;
    for (i = first; i < r.rows && i < first + 3; i++) {
        int y = y0 + (i - first) * 18, j;
        if (i == cur)
            cv_rect(0, y, 3, 16, S_ORANGE);
        for (j = 0; j < 4; j++) {
            int id = entry_id(r.p[i][j]);
            par_t p;
            if (id < 0)
                continue;
            p = par_of(id);
            text_in(6 + j * 59, y + 2, &FONT_T, p.name, 56, i == cur ? S_TEXT : S_LABEL);
        }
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
        cv_text(4, 1, &FONT_XS, t, S_ORANGE);
        switch (ui.page) {
        case PG_BROWSE: draw_list(oy); break;
        case PG_SAVE: draw_save(); break;
        case PG_MIX: draw_mix(); break;
        case PG_GLO: draw_glo(); break;
        default:
            cv_rect(0, HEAD_H + PIC_H / 2, 240, 1, S_LINE);
            if (ui.page == PG_FILT)
                draw_trace(pic2, S_LABEL, oy);
            draw_trace(pic, S_ORANGE, oy);
            if (ui.page == PG_FILT && pic[0] < 0)
                cv_text(70, HEAD_H + 36, &FONT_XS, "NO RESPONSE TO DRAW", S_LABEL);
            draw_rows();
            break;
        }
        if (ui.page == PG_MIX || ui.page == PG_GLO)
            draw_rows();
        cv_oy = 0;
        cv_blit(0, MAIN_Y + (uint32_t)oy);
    }
}

/* the footer: the focused row's four, as Surge's sliders */
static void draw_foot(void)
{
    char t[24];
    int j;
    cv_begin(240, FOOT_H, S_BG);
    cv_rect(0, 0, 240, 1, S_PANEL);
    if (ui.page == PG_BROWSE || ui.page == PG_SAVE) {
        char *e;
        if (ui.page == PG_BROWSE) {
            e = put(t, ui.patch < (int)bank_n ? "FACTORY " : "USER ");
            e = put_int(e, ui.patch < (int)bank_n ? ui.patch + 1 : ui.patch - (int)bank_n + 1);
            e = put(e, "/");
            put_int(e, ui.patch < (int)bank_n ? (int)bank_n : SFM_USER_N);
            cv_text(4, 4, &FONT_XS, t, S_TEXT);
            cv_text(4, 21, &FONT_T, "PRESET: PATCH   ALGO: CATEGORY", S_LABEL);
            if (!bank)
                cv_text(150, 4, &FONT_T, "NO FACTORY BANK", S_ORANGE);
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
            v = sfm_patch.v[id];
            text_in(x + 3, 2, &FONT_T, p.name, 50, S_LABEL);
            fmt_val(t, &p, v);
            text_in(x + 3, 15, &FONT_T, t, 56, S_TEXT);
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
            if (modulated(id))
                cv_rect(x + 53, 4, 4, 4, S_MOD);
        }
    }
    cv_blit(0, FOOT_Y);
}

/* ================================================================ the frame */
void app_frame(void)
{
    static uint32_t msg_was, cpu_at;
    int v;
    input();
    if (ui.want >= 0 && load_now(ui.want)) {
        ui.want = -1;
        ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
    }
    if (rx.save && sfm_loaded()) {
        int s = rx.save - 1;
        rx.save = 0;
        if (save_user(s))
            app_say("LOADED, NOT SAVED", "THE STORE IS FULL");
        else {
            ui.patch = (int)bank_n + s;
            settings_save();
            app_say("SAVED TO USER", user_name[s]);
            ui.dirty_main = ui.dirty_foot = 1;
        }
    }
    if (rx.on && plat_ms() - rx.at > 3000u) {   /* a transfer that stopped */
        rx.on = 0;
        app_say("NOT LOADED", "THE TRANSFER STOPPED");
    }
    v = sfm_active();
    if (v != ui.voices) {
        ui.voices = v;
        ui.dirty_top = 1;
    }
    if (plat_ms() - cpu_at > 500u) {
        int c = (int)plat_cpu_pct();
        cpu_at = plat_ms();
        if (c != ui.cpu) {
            ui.cpu = c;
            ui.dirty_top = 1;
        }
    }
    if (ui.set_dirty_at && (int32_t)(plat_ms() - ui.set_dirty_at) >= 0 && !ui.hold && !ui.keys)
        settings_save();
    if (msg_was && plat_ms() >= msg_was) {
        msg_was = 0;
        ui.dirty_top = 1;
    }
    if (ui.msg_until > plat_ms())
        msg_was = ui.msg_until;
    if (ui.dirty_top) {
        ui.dirty_top = 0;
        draw_top();
    }
    if (ui.dirty_main) {
        ui.dirty_main = 0;
        draw_main();
    }
    if (ui.dirty_foot) {
        ui.dirty_foot = 0;
        draw_foot();
    }
    {
        static const uint8_t PB[NPG] = {B_HOME, B_SEL, B_EDIT, B_FX, B_ENV, B_LFO, B_GLO, B_SAVE};
        plat_leds(1u << PB[ui.page] | (ui.scene ? 1u << B_PLAY : LED_PLAY_GREEN), ui.keys);
        plat_play_red(ui.scene);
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
