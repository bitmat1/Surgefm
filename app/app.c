/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM (app.h): Surge XT's synth engine (dsp/sfm*.c) on the M-VAVE FM-1, playing Surge patches: the factory bank
 * (the resource region), 16 user patches (the store), and any .fxp sent over USB-MIDI SysEx (below).
 * Part of fm1-base's unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c is in scope.
 *
 * The panel (docs: README.md):
 *   HOME  PATCH browser        PRESET knob: the next patch, anywhere; ALGO: the next category
 *   SEL   OSC 1 / 2 / 3        each press the next oscillator
 *   EDIT  MIXER
 *   FX    FILTER 1 / 2         with the filter block: configuration, feedback, waveshaper, low cut
 *   ENV   AMP EG / FILTER EG
 *   LFO   LFO 1-6, S-LFO 1-6   each press the next (ALGO turns them too)
 *   GLO   SCENE and GLOBAL
 *   SAVE  to a user slot       PRESET or K1 picks the slot, SAVE again saves, any other button leaves
 *   PLAY  scene A / B          green A, red B (the scene that plays in Single mode, and the one edited)
 *   SELECT turns the row of four that K1-K4 edit; OCT- / OCT+ move the keys.
 *
 * SysEx (USB-MIDI; 7D: non-commercial; 53 46: "SF"), each frame F0 7D 53 46 CMD ... F7:
 *   01 DEST          begin a patch: DEST 0 plays it; 1..16 plays it and saves it to that user slot
 *   02 SEQ DATA...   the .fxp file's next bytes (SEQ: 0..127, wrapping), 7 bytes in 8 (a byte of high bits first)
 *   03               the end: the patch loads
 *   04               who is there: the answer carries the name and version
 * The answers: F0 7D 53 46 7F CMD STATUS [SEQ | name...] F7, STATUS 0 ok, 1 not a Surge patch, 2 bad XML, 3 busy,
 * 4 out of order, 6 no begin. With DEST 1..16 the patch is saved once it plays; the screen says if it could not be. */
#include "dsp/sfm.h"
#include "dsp/sfm_dsp.h"
#include "dsp/sfm_fxp.h"
#include "dsp/fmath.h"
#include "par.h"

#define TOP_H 38
#define MAIN_Y 38
#define MAIN_H 164
#define FOOT_Y 202
#define FOOT_H 38
#define HEAD_H 18

/* Surge XT's colours (its default skin's: resources/data/skins/default.surge-skin) */
#define S_BG RGB(0x15, 0x15, 0x15)       /* the dark skin's button background */
#define S_PANEL RGB(0x39, 0x3B, 0x45)    /* effect grid, bypassed */
#define S_LINE RGB(0x26, 0x27, 0x2D)
#define S_LABEL RGB(0x97, 0x97, 0x97)    /* effect grid, unselected */
#define S_TEXT RGB(0xCD, 0xCE, 0xD4)     /* dialog background */
#define S_ORANGE RGB(0xFF, 0x90, 0x00)   /* the oscillator's and the LFO's waveform */
#define S_ORANGE2 RGB(0xFF, 0xA0, 0x10)  /* oscillator name background */
#define S_MOD RGB(0xAD, 0xFF, 0x6B)      /* a slider's modulation */
#define S_BLACK RGB(0, 0, 0)
#define S_WHITE RGB(255, 255, 255)

/* ================================================================ the patches */
static sfm_patch_t stage PLAT_POOL;     /* the patch the render copies next (sfm_load): unchanged until it has */
static sfm_fxp_t fxp PLAT_POOL;
static const uint8_t *bank;             /* the factory bank (resource region), 0 without one */
static uint32_t bank_n;
static char user_name[SFM_USER_N][32];  /* "" empty */
static uint8_t io[PLAT_STORE_MAX] PLAT_POOL;   /* a packed patch, to the store and back */

static uint32_t bank_rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void bank_init(void)
{
    uint32_t len = 0;
    const uint8_t *p = plat_res(&len);
    bank = 0;
    bank_n = 0;
    if (!p || len < 12u || p[0] != 'S' || p[1] != 'F' || p[2] != 'B' || p[3] != '1')
        return;
    bank_n = (uint32_t)p[4] | (uint32_t)p[5] << 8;
    if (8u + 4u * (bank_n + 1u) > len || bank_rd32(p + 8u + 4u * bank_n) > len) {
        bank_n = 0;
        return;
    }
    bank = p;
}

/* the factory patch i's packed bytes */
static const uint8_t *bank_patch(uint32_t i, uint32_t *n)
{
    uint32_t a, b;
    if (!bank || i >= bank_n)
        return 0;
    a = bank_rd32(bank + 8u + 4u * i);
    b = bank_rd32(bank + 12u + 4u * i);
    *n = b - a;
    return bank + a;
}

/* a packed patch's name and category, read in place */
static void packed_names(const uint8_t *p, uint32_t n, const char **name, const char **cat)
{
    static char nm[32], ct[24];
    uint32_t i = 6, k;
    nm[0] = ct[0] = 0;
    for (k = 0; i < n && p[i] && k < 31u; i++)
        nm[k++] = (char)p[i];
    nm[k] = 0;
    while (i < n && p[i])
        i++;
    for (i++, k = 0; i < n && p[i] && k < 23u; i++)
        ct[k++] = (char)p[i];
    ct[k] = 0;
    *name = nm;
    *cat = ct;
}

static void user_names(void)
{
    int i;
    for (i = 0; i < SFM_USER_N; i++) {
        uint8_t h[38];
        int n = plat_store_head(OBJ_USER0 + (uint32_t)i, h, sizeof h), k;
        user_name[i][0] = 0;
        if (n == (int)sizeof h && h[0] == 'S' && h[1] == 'F' && h[2] == 'P' && h[3] == '1') {
            for (k = 0; k < 31 && h[6 + k]; k++)
                user_name[i][k] = (char)h[6 + k];
            user_name[i][k] = 0;
            if (!k)
                user_name[i][0] = '?', user_name[i][1] = 0;
        }
    }
}

/* ================================================================ the state */
enum { PG_BROWSE, PG_OSC, PG_MIX, PG_FILT, PG_ENV, PG_LFO, PG_GLO, PG_SAVE, NPG };

static struct {
    int page, sub[NPG], row[NPG];
    int scene;                          /* edited (and, in Single mode, played) */
    int oct;
    int patch;                          /* the browser's: 0 .. bank_n - 1 factory, then the user slots */
    int want;                           /* a patch to load when the stage is free, -1 none */
    int save_slot;
    uint32_t keys, btn;
    uint8_t key_note[NKEYS];
    uint8_t dirty_top, dirty_main, dirty_foot;
    char msg[2][24];
    uint32_t msg_until;
    int voices, cpu;
    uint32_t set_dirty_at;              /* the settings to save at this time (0: saved) */
    int hold;                           /* a backup streams: no saving */
} ui;

static struct {
    int on, dest, seq, err, save;
    uint32_t at, bytes, loaded;
} rx;

static int npatches(void) { return (int)bank_n + SFM_USER_N; }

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

/* ================================================================ settings */
typedef struct {
    uint32_t magic;                     /* "SFS1" */
    int16_t patch, scene, oct, pad;
} settings_t;
#define SET_MAGIC 0x31534653u

static void settings_touch(void) { ui.set_dirty_at = plat_ms() + 3000u; }

static void settings_save(void)
{
    settings_t s;
    s.magic = SET_MAGIC;
    s.patch = (int16_t)ui.patch;
    s.scene = (int16_t)ui.scene;
    s.oct = (int16_t)ui.oct;
    s.pad = 0;
    (void)plat_store_save(OBJ_SETTINGS, &s, sizeof s);
    ui.set_dirty_at = 0;
}

/* ================================================================ loading */
static int load_now(int i)
{
    const uint8_t *p = 0;
    uint32_t n = 0;
    if (!sfm_loaded() || rx.on)
        return 0;                       /* the stage is busy: later */
    if (i < (int)bank_n) {
        p = bank_patch((uint32_t)i, &n);
    } else {
        int r = plat_store_load(OBJ_USER0 + (uint32_t)(i - (int)bank_n), io, sizeof io);
        if (r > 0)
            p = io, n = (uint32_t)r;
    }
    if (!p || sfm_patch_unpack(&stage, p, n)) {
        sfm_patch_init(&stage);
    }
    ui.scene = (int)stage.v[G_SCENE_ACTIVE] == 1;
    sfm_load(&stage);
    return 1;
}

static void choose(int i)
{
    int n = npatches();
    ui.patch = ((i % n) + n) % n;
    ui.want = ui.patch;
    ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
    settings_touch();
}

static int save_user(int slot)
{
    uint32_t n;
    if (slot < 0 || slot >= SFM_USER_N || ui.hold)
        return -1;
    if (!sfm_patch.name[0]) {
        const char *u = "USER ";
        int k = 0;
        while (u[k])
            sfm_patch.name[k] = u[k], k++;
        if (slot >= 9)
            sfm_patch.name[k++] = (char)('0' + (slot + 1) / 10);
        sfm_patch.name[k++] = (char)('0' + (slot + 1) % 10);
        sfm_patch.name[k] = 0;
    }
    n = sfm_patch_pack(&sfm_patch, io, sizeof io);
    if (!n || plat_store_save(OBJ_USER0 + (uint32_t)slot, io, n))
        return -1;
    user_names();
    return 0;
}

/* ================================================================ SysEx */
static void sx_answer(uint8_t cmd, uint8_t status, const uint8_t *extra, uint32_t n)
{
    uint8_t f[48];
    uint32_t k = 0, i;
    f[k++] = 0xF0, f[k++] = 0x7D, f[k++] = 0x53, f[k++] = 0x46, f[k++] = 0x7F, f[k++] = cmd, f[k++] = status;
    for (i = 0; i < n && k < sizeof f - 1u; i++)
        f[k++] = extra[i] & 0x7Fu;
    f[k++] = 0xF7;
    (void)plat_sysex_send(f, k);
}

int app_sysex(const uint8_t *p, uint32_t n)
{
    if (n < 4u || p[0] != 0x7Du || p[1] != 0x53u || p[2] != 0x46u)
        return 0;
    switch (p[3]) {
    case 0x01:
        if (!sfm_loaded()) {
            sx_answer(1, 3, 0, 0);
            return 1;
        }
        rx.on = 1;
        rx.dest = n > 4u ? p[4] : 0;
        rx.seq = 0;
        rx.err = 0;
        rx.bytes = 0;
        rx.at = plat_ms();
        sfm_fxp_begin(&fxp, &stage);
        app_say("RECEIVING", "SURGE PATCH");
        sx_answer(1, 0, 0, 0);
        return 1;
    case 0x02: {
        uint8_t buf[640];
        uint32_t i = 5, k = 0;
        if (!rx.on) {
            sx_answer(2, 6, 0, 0);
            return 1;
        }
        if (n < 5u || p[4] != (uint8_t)(rx.seq & 0x7F)) {
            rx.err = 4;
            sx_answer(2, 4, &p[4], 1);
            return 1;
        }
        while (i < n) {                 /* 7 bytes in 8: the first holds their high bits */
            uint8_t hi = p[i++];
            int j;
            for (j = 0; j < 7 && i < n; j++)
                buf[k++] = (uint8_t)(p[i++] | ((hi >> j & 1u) << 7));
        }
        if (!rx.err) {
            int r = sfm_fxp_feed(&fxp, buf, k);
            if (r < 0)
                rx.err = r == FXP_ERR_HEADER ? 1 : 2;
        }
        rx.bytes += k;
        rx.at = plat_ms();
        sx_answer(2, (uint8_t)rx.err, &p[4], 1);
        rx.seq++;
        return 1;
    }
    case 0x03: {
        int r;
        uint8_t st = (uint8_t)rx.err;
        if (!rx.on) {
            sx_answer(3, 6, 0, 0);
            return 1;
        }
        rx.on = 0;
        if (!st) {
            r = sfm_fxp_end(&fxp);
            if (r != FXP_DONE)
                st = r == FXP_ERR_HEADER ? 1 : 2;
        }
        if (st) {
            app_say("NOT LOADED", st == 1 ? "NOT A SURGE PATCH" : "BAD PATCH");
            sx_answer(3, st, 0, 0);
            return 1;
        }
        ui.scene = (int)stage.v[G_SCENE_ACTIVE] == 1;
        sfm_load(&stage);
        rx.loaded++;
        rx.save = rx.dest >= 1 && rx.dest <= SFM_USER_N ? rx.dest : 0;   /* saved once the render has it */
        app_say("LOADED", stage.name);
        ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
        sx_answer(3, st, (const uint8_t *)stage.name, 31);
        return 1;
    }
    case 0x04: {
        static const uint8_t who[] = "SURGEFM " APP_VERSION_STR;
        sx_answer(4, 0, who, sizeof who - 1u);
        return 1;
    }
    default:
        return 0;
    }
}

/* ================================================================ the contract */
static float comb_pool[SFM_COMB_FLOATS] PLAT_POOL;

void app_init(void)
{
    sfm_init(comb_pool);
    bank_init();
    ui.want = -1;
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    sfm_render(lr, n, (float)master_q12 * (1.0f / 4096.0f) * 8300000.0f);
}

void app_panic(void) { sfm_all_off(); }

void app_overload(void) { sfm_shed(); }

void app_ui_init(void)
{
    settings_t s;
    int i;
    for (i = 0; i < NPG; i++)
        ui.sub[i] = ui.row[i] = 0;
    ui.page = PG_BROWSE;
    ui.patch = 0;
    user_names();
    if (plat_store_load(OBJ_SETTINGS, &s, sizeof s) == (int)sizeof s && s.magic == SET_MAGIC) {
        ui.patch = s.patch;
        ui.oct = s.oct < -3 ? -3 : s.oct > 3 ? 3 : s.oct;
    }
    if (ui.patch < 0 || ui.patch >= npatches())
        ui.patch = 0;
    ui.want = ui.patch;
    ui.set_dirty_at = 0;
    ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
}

int app_backup_playing(void) { return 0; }
void app_backup_flush(void)
{
    if (ui.set_dirty_at)
        settings_save();
}
void app_backup_hold(int on) { ui.hold = on; }
void app_backup_restored(void)
{
    user_names();
    ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
}

#include "ui.c"
