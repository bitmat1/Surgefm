/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM (app.h): one synth, 8 voices of Surge XT's Modern oscillator, an SVF filter and two ADSRs (dsp/sfm.c).
 * Part of fm1-base's unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c is in scope.
 *
 * Pages (K1-K4 edit the four values in the footer; SELECT steps through the pages):
 *   SEL  OSC        SAW, PULSE, TRI, WIDTH
 *   FX   FILTER     CUTOFF, RESO, TYPE, F.ENV
 *   ENV  AMP ENV    A, D, S, R   (press ENV again: FILTER ENV)
 *   GLO  GLOBAL     SYNC, DRIVE, KEYTRK, VEL
 * OCT- / OCT+ move the keys by an octave; HOME stops every note. Notes come in on any MIDI channel too. */
#include "dsp/sfm.h"
#include "dsp/fmath.h"

#define TOP_H 38
#define MAIN_Y 38
#define MAIN_H 164
#define FOOT_Y 202
#define FOOT_H 38

#define S_BLACK RGB(0, 0, 0)
#define S_WHITE RGB(255, 255, 255)
#define S_GRAY RGB(110, 110, 110)
#define S_DIM RGB(40, 40, 40)
#define S_ORANGE RGB(255, 144, 0)
#define S_BLUE RGB(80, 170, 255)

/* ================================================================ parameters */
enum { F_NUM, F_PCT, F_HZ, F_TIME, F_TYPE, F_SEMI };
enum { P_SAW, P_PULSE, P_TRI, P_WIDTH,
       P_CUT, P_RES, P_FTYPE, P_FENV,
       P_A, P_D, P_S, P_R,
       P_FA, P_FD, P_FS, P_FR,
       P_SYNC, P_DRIVE, P_KTRK, P_VEL, NP };

typedef struct {
    const char *name;
    int16_t lo, hi, def;
    uint8_t fmt;
} par_t;

/* times are tenths of log2(seconds), as Surge's envelopes store them: -80 = 3.9 ms .. 50 = 32 s */
static const par_t PAR[NP] = {
    {"SAW", -100, 100, 100, F_PCT},  {"PULSE", -100, 100, 0, F_PCT}, {"TRI", -100, 100, 0, F_PCT},
    {"WIDTH", 1, 99, 50, F_PCT},
    {"CUTOFF", -60, 70, 30, F_HZ},   {"RESO", 0, 100, 30, F_PCT},    {"TYPE", 0, SFM_NFT - 1, 0, F_TYPE},
    {"F.ENV", -96, 96, 24, F_SEMI},
    {"ATTACK", -80, 50, -80, F_TIME}, {"DECAY", -80, 50, -20, F_TIME}, {"SUSTAIN", 0, 100, 70, F_PCT},
    {"RELEASE", -80, 50, -20, F_TIME},
    {"ATTACK", -80, 50, -80, F_TIME}, {"DECAY", -80, 50, -15, F_TIME}, {"SUSTAIN", 0, 100, 20, F_PCT},
    {"RELEASE", -80, 50, -15, F_TIME},
    {"SYNC", 0, 60, 0, F_SEMI},      {"DRIVE", 0, 100, 0, F_PCT},     {"KEYTRK", 0, 100, 50, F_PCT},
    {"VEL", 0, 100, 50, F_PCT},
};
static int16_t val[NP];

static const char *const FTYPE[SFM_NFT] = {"LP 12", "BP 12", "HP 12", "NOTCH"};

/* ================================================================ pages */
typedef struct {
    const char *name;
    uint8_t p[4];
    uint8_t button;                     /* the B_* that opens it */
} page_t;
enum { PG_OSC, PG_FILT, PG_AEG, PG_FEG, PG_GLO, NPG };
static const page_t PG[NPG] = {
    {"OSC  MODERN", {P_SAW, P_PULSE, P_TRI, P_WIDTH}, B_SEL},
    {"FILTER", {P_CUT, P_RES, P_FTYPE, P_FENV}, B_FX},
    {"AMP ENV", {P_A, P_D, P_S, P_R}, B_ENV},
    {"FILTER ENV", {P_FA, P_FD, P_FS, P_FR}, B_ENV},
    {"GLOBAL", {P_SYNC, P_DRIVE, P_KTRK, P_VEL}, B_GLO},
};

static struct {
    int page;
    int oct;                            /* -3..3 */
    uint32_t keys, btn;                 /* held last time */
    uint8_t key_note[27];               /* the note each held key started (an octave change mid-hold) */
    uint8_t dirty_top, dirty_main, dirty_foot;
    char msg[2][24];
    uint32_t msg_until;
    int voices;
} ui;

/* the values to the engine (main loop; single floats the render reads) */
static void apply(void)
{
    sfm_p.saw = (float)val[P_SAW] * 0.01f;
    sfm_p.pulse = (float)val[P_PULSE] * 0.01f;
    sfm_p.tri = (float)val[P_TRI] * 0.01f;
    sfm_p.width = (float)val[P_WIDTH] * 0.01f;
    sfm_p.cutoff = (float)val[P_CUT];
    sfm_p.reso = (float)val[P_RES] * 0.01f;
    sfm_p.ftype = val[P_FTYPE];
    sfm_p.fenv = (float)val[P_FENV];
    sfm_p.aeg.a = (float)val[P_A] * 0.1f;
    sfm_p.aeg.d = (float)val[P_D] * 0.1f;
    sfm_p.aeg.s = (float)val[P_S] * 0.01f;
    sfm_p.aeg.r = (float)val[P_R] * 0.1f;
    sfm_p.feg.a = (float)val[P_FA] * 0.1f;
    sfm_p.feg.d = (float)val[P_FD] * 0.1f;
    sfm_p.feg.s = (float)val[P_FS] * 0.01f;
    sfm_p.feg.r = (float)val[P_FR] * 0.1f;
    sfm_p.sync = (float)val[P_SYNC];
    sfm_p.drive = 1.0f + (float)val[P_DRIVE] * 0.07f;
    sfm_p.ktrack = (float)val[P_KTRK] * 0.01f;
    sfm_p.vel_amp = (float)val[P_VEL] * 0.01f;
    sfm_p.volume = 0.8f;
}

/* ================================================================ text */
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

static void fmt_val(char *d, int p)
{
    int32_t v = val[p];
    switch (PAR[p].fmt) {
    case F_PCT:
        d = put_int(d, v);
        put(d, "%");
        break;
    case F_SEMI:
        if (v > 0)
            *d++ = '+';
        d = put_int(d, v);
        put(d, " ST");
        break;
    case F_TYPE:
        put(d, FTYPE[v]);
        break;
    case F_HZ: {
        int32_t hz = (int32_t)(440.0f * f_exp2((float)v * (1.0f / 12.0f)) + 0.5f);
        if (hz >= 10000) {
            d = put_int(d, hz / 1000);
            put(d, "K");
        } else {
            d = put_int(d, hz);
            put(d, "HZ");
        }
        break;
    }
    case F_TIME: {
        int32_t ms = (int32_t)(1000.0f * f_exp2((float)v * 0.1f) + 0.5f);
        if (ms >= 1000) {
            d = put_int(d, ms / 1000);
            *d++ = '.';
            d = put_int(d, (ms % 1000) / 100);
            put(d, "S");
        } else {
            d = put_int(d, ms);
            put(d, "MS");
        }
        break;
    }
    default:
        put_int(d, v);
        break;
    }
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < sizeof ui.msg[0] - 1u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < sizeof ui.msg[1] - 1u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1500u;
    ui.dirty_top = 1;
}

/* ================================================================ the contract */
void app_init(void)
{
    int i;
    for (i = 0; i < NP; i++)
        val[i] = PAR[i].def;
    sfm_init();
    apply();
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    sfm_render(lr, n, (float)master_q12 * (1.0f / 4096.0f) * 8300000.0f);
}

void app_panic(void) { sfm_all_off(); }

void app_ui_init(void)
{
    ui.page = PG_OSC;
    ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
}

/* ================================================================ input */
static void key_input(void)
{
    uint32_t k = plat_keys(), ch = k ^ ui.keys, i;
    uint32_t pkt;
    int port;
    for (i = 0; i < 27u; i++)
        if (ch >> i & 1u) {
            if (k >> i & 1u) {
                int note = 53 + (int)i + 12 * ui.oct;
                note = note < 0 ? 0 : note > 127 ? 127 : note;
                ui.key_note[i] = (uint8_t)note;
                sfm_note_on(note, 100);
            } else {
                sfm_note_off(ui.key_note[i]);
            }
        }
    ui.keys = k;
    while (plat_midi_in(&pkt, &port)) {          /* USB-MIDI packets: CIN, status, data1, data2 */
        uint32_t st = pkt >> 8 & 0xF0u, d1 = pkt >> 16 & 0x7Fu, d2 = pkt >> 24 & 0x7Fu;
        if (st == 0x90u && d2)
            sfm_note_on((int)d1, (int)d2);
        else if (st == 0x80u || st == 0x90u)
            sfm_note_off((int)d1);
        else if (st == 0xB0u && (d1 == 123u || d1 == 120u))
            sfm_all_off();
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

static void input(void)
{
    uint32_t b = plat_buttons(), press = b & ~ui.btn;
    int32_t d;
    int j, pg;
    key_input();
    ui.btn = b;
    if (press & 1u << B_OCTDN && ui.oct > -3) {
        ui.oct--;
        ui.dirty_top = 1;
    }
    if (press & 1u << B_OCTUP && ui.oct < 3) {
        ui.oct++;
        ui.dirty_top = 1;
    }
    if (press & 1u << B_HOME)
        sfm_all_off();
    for (pg = 0; pg < NPG; pg++)        /* a page's button: that page, or the next one sharing the button */
        if (press & 1u << PG[pg].button) {
            int nx = pg;
            if (PG[ui.page].button == PG[pg].button) {
                nx = ui.page + 1;
                if (nx >= NPG || PG[nx].button != PG[pg].button)
                    nx = pg;
            }
            go_page(nx);
            break;
        }
    d = plat_enc(EN_SELECT);
    if (d)
        go_page(((ui.page + d) % NPG + NPG) % NPG);
    for (j = 0; j < 4; j++) {
        int p = PG[ui.page].p[j];
        int32_t span = PAR[p].hi - PAR[p].lo, v;
        d = plat_enc(EN_K1 + j);
        if (!d)
            continue;
        if (span > 100 && (d > 1 || d < -1))
            d *= 2;                     /* a quick turn crosses a wide range faster */
        v = clamp(val[p] + d, PAR[p].lo, PAR[p].hi);
        if (v != val[p]) {
            val[p] = (int16_t)v;
            apply();
            ui.dirty_main = ui.dirty_foot = 1;
        }
    }
    (void)plat_enc(EN_ALGO);            /* not used yet */
    (void)plat_enc(EN_PRESET);
}

/* ================================================================ drawing */
static void draw_top(void)
{
    char t[32], *e;
    cv_begin(240, TOP_H, S_BLACK);
    if (plat_ms() < ui.msg_until) {
        cv_text(4, 2, &FONT_S, ui.msg[0], S_ORANGE);
        cv_text(4, 19, &FONT_XS, ui.msg[1], S_WHITE);
    } else {
        cv_text(4, 2, &FONT_S, "SURGEFM", S_ORANGE);
        cv_text(4, 19, &FONT_XS, PG[ui.page].name, S_WHITE);
        e = put(t, "OCT ");
        if (ui.oct > 0)
            *e++ = '+';
        e = put_int(e, ui.oct);
        e = put(e, "  V");
        put_int(e, ui.voices);
        cv_text(150, 2, &FONT_XS, t, S_GRAY);
    }
    cv_rect(0, TOP_H - 1, 240, 1, S_DIM);
    cv_blit(0, 0);
}

/* one cycle of the oscillator's mix, drawn without its anti-aliasing (what the DPW smooths) */
static float osc_shape(float p)
{
    float saw = (p - 0.5f) * 2.0f, po = p + (1.0f - (float)val[P_WIDTH] * 0.01f), sq, tp, tri;
    if (po >= 1.0f)
        po -= 1.0f;
    sq = (po - 0.5f) * 2.0f - saw;
    tp = saw + 0.5f;
    if (tp > 1.0f)
        tp -= 2.0f;
    tri = 1.0f - 2.0f * (tp < 0.0f ? -tp : tp);
    return 0.5f * ((float)val[P_SAW] * 0.01f * saw + (float)val[P_PULSE] * 0.01f * sq +
                   (float)val[P_TRI] * 0.01f * tri);
}

/* the SVF's response at f (Hz), the analogue prototype: 1 / (s^2 + k s + 1), s = j f / fc */
static float filt_mag(float f)
{
    float fc = 440.0f * f_exp2((float)val[P_CUT] * (1.0f / 12.0f));
    float x = f / fc, k = 2.0f - 1.96f * (float)val[P_RES] * 0.01f, re = 1.0f - x * x, im = k * x, den;
    den = f_sqrt(re * re + im * im);
    if (den < 1e-6f)
        den = 1e-6f;
    switch (val[P_FTYPE]) {
    case SFM_FT_BP:
        return im / den;
    case SFM_FT_HP:
        return x * x / den;
    case SFM_FT_NOTCH:
        return f_abs(re) / den;
    default:
        return 1.0f / den;
    }
}

/* y (0 at the top) of point x of the page's picture, in the main area's coordinates; -1: none */
static int32_t pic_y(int x)
{
    const int h = MAIN_H - 20, mid = MAIN_H / 2;
    switch (ui.page) {
    case PG_OSC: {
        float s = osc_shape((float)x * (1.0f / 240.0f));
        return mid - (int32_t)(s * (float)(h / 2));
    }
    case PG_FILT: {
        float f = 20.0f * f_exp2((float)x * (10.0f / 240.0f));      /* 20 Hz .. 20 kHz */
        float db = 20.0f * 0.30103f * f_log2(filt_mag(f) + 1e-6f);   /* -48 .. +24 dB over the height */
        int32_t y = 10 + (int32_t)((24.0f - db) * (float)h / 72.0f);
        return y < 10 ? 10 : y > MAIN_H - 10 ? MAIN_H - 10 : y;
    }
    case PG_AEG:
    case PG_FEG: {
        int base = ui.page == PG_AEG ? P_A : P_FA;
        float a = f_exp2((float)val[base] * 0.1f), dd = f_exp2((float)val[base + 1] * 0.1f);
        float s = (float)val[base + 2] * 0.01f, r = f_exp2((float)val[base + 3] * 0.1f);
        float hold = 0.25f * (a + dd + r) + 0.05f, total = a + dd + hold + r, t = (float)x * total / 240.0f, lv;
        if (t < a)
            lv = t / a;
        else if (t < a + dd)
            lv = 1.0f + (s - 1.0f) * (1.0f - f_exp2(-5.0f * (t - a) / dd));
        else if (t < a + dd + hold)
            lv = s + (1.0f - s) * f_exp2(-5.0f);
        else
            lv = s * f_exp2(-5.0f * (t - a - dd - hold) / r);
        return MAIN_H - 10 - (int32_t)(lv * (float)h);
    }
    default:
        return -1;
    }
}

static void draw_main(void)
{
    int half, x;
    for (half = 0; half < 2; half++) {
        int32_t oy = half * (MAIN_H / 2), py = -1;
        cv_begin(240, MAIN_H / 2, S_BLACK);
        cv_oy = -oy;                    /* draw in the whole area's coordinates; this half keeps its own rows */
        if (ui.page == PG_GLO) {
            cv_text(8, 10, &FONT_S, "SYNC: Surge's Modern osc", S_GRAY);
            cv_text(8, 30, &FONT_S, "hard sync, semitones", S_GRAY);
            cv_text(8, 60, &FONT_S, "DRIVE: output soft clip", S_GRAY);
            cv_text(8, 90, &FONT_S, "KEYTRK: cutoff follows", S_GRAY);
            cv_text(8, 110, &FONT_S, "the note", S_GRAY);
            cv_text(8, 140, &FONT_S, "VEL: velocity to loudness", S_GRAY);
        } else {
            cv_rect(0, MAIN_H / 2, 240, 1, S_DIM);
            for (x = 0; x < 240; x++) {
                int32_t y = pic_y(x);
                if (py >= 0)
                    cv_line(x - 1, py, x, y, S_ORANGE);
                py = y;
            }
        }
        cv_oy = 0;
        cv_blit(0, MAIN_Y + (uint32_t)oy);
    }
}

static void draw_foot(void)
{
    int j;
    char t[16];
    cv_begin(240, FOOT_H, S_BLACK);
    for (j = 0; j < 4; j++) {
        int p = PG[ui.page].p[j];
        cv_rect(j * 60, 0, 1, FOOT_H, S_DIM);
        cv_text(j * 60 + 4, 2, &FONT_XS, PAR[p].name, S_BLUE);
        fmt_val(t, p);
        cv_text(j * 60 + 4, 19, &FONT_XS, t, S_WHITE);
    }
    cv_blit(0, FOOT_Y);
}

void app_frame(void)
{
    static uint32_t msg_was;
    int v;
    input();
    v = sfm_active();
    if (v != ui.voices) {
        ui.voices = v;
        ui.dirty_top = 1;
    }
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
    plat_leds(1u << PG[ui.page].button, ui.keys);
}
