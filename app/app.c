/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM (app.h): Surge XT's synth engine (dsp/sfm*.c) on the M-VAVE FM-1, playing Surge patches: the factory bank,
 * 60 user patches (the store), and any .fxp sent over USB-MIDI SysEx (below).
 * The factory bank is in the image, the user patches in the store's pool.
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
 *   01 DEST          begin a patch: DEST 0 plays it; 1..60 plays it and saves it to that user slot
 *   02 SEQ DATA...   the .fxp file's next bytes (SEQ: 0..127, wrapping), 7 bytes in 8 (a byte of high bits first)
 *   03               the end: the patch loads
 *   04               who is there: the answer carries the name and version
 *   05 NL NH         a bank begins (NL + 128 NH patches, at most 320): the built-in bank plays meanwhile
 *   01 7F ... 03     each of its patches, in order (a patch to dest 0x7F: packed into the bank, not played; one
 *                    that does not load is left out)
 *   07               the bank's end: checked (CRC-32), committed; it is the factory bank from then on
 *   08               the built-in factory bank again
 *   09               the bank: its count (two 7-bit bytes) and 1 if it was sent, 0 built-in
 *   0E 0F 10         patches back to the computer ("patches back to the computer" below)
 *   11 12 13         the web editor ("the web editor" below)
 * The answers: F0 7D 53 46 7F CMD STATUS [SEQ | name...] F7, STATUS 0 ok, 1 not a Surge patch, 2 bad XML, 3 busy,
 * 4 out of order, 6 no begin. With DEST 1..60 the patch is saved once it plays; the screen says if it could not be. */
#include "dsp/sfm.h"
#include "dsp/sfm_dsp.h"
#include "dsp/sfm_fxp.h"
#include "dsp/sfm_fxw.h"
#include "dsp/sfm_aw.h"
#include "dsp/fmath.h"
#include "par.h"
#include "edit.h"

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
static const uint8_t *bank;             /* the imported bank (the librarian's, "the sent bank"), 0 none */
static uint32_t bank_len;
static uint32_t bank_n;                 /* the list's: the built-in bank's (fb_n) then the imported one's (ib_n) */
static uint32_t fb_n, ib_n;
static char user_name[SFM_USER_N][32] PLAT_POOL;  /* "" empty */
/* The browser shows one category at a time: ALL (the factory patches and the user patches saved), FAVOURITES (user
 * patches marked so), each factory category, USER (every user slot). Categories are numbered as first met; pcat holds
 * each patch's. */
#define BANK_MAX 384                    /* the built-in 64 and an imported bank's 320 */
#define NCAT 48
#define CAT_ALL 0xFFu
#define CAT_NONE 0xFEu                  /* an empty user slot */
#define CAT_FAV 0xFDu
#define CAT_USER 0xFCu
#define CAT_FACT 0xFBu                  /* the built-in bank */
#define CAT_IMP 0xFAu                   /* the imported bank */
#define CAT_SPECIAL(c) ((c) >= CAT_IMP && (c) != CAT_NONE)
static char cat_name[NCAT][24] PLAT_POOL;
static int ncat;
static uint8_t pcat[BANK_MAX + SFM_USER_N] PLAT_POOL;
static uint16_t view[BANK_MAX + SFM_USER_N] PLAT_POOL;   /* the patches the browser shows, in order */
static int view_n;
static void packed_names(const uint8_t *p, uint32_t n, const char **name, const char **cat);
static uint32_t bank_rd32(const uint8_t *p);
static uint8_t io[PLAT_STORE_MAX] PLAT_POOL;   /* a user object (two packed patches), to the store and back */
static uint8_t pk[PLAT_STORE_MAX] PLAT_POOL;   /* a packed patch */
static uint8_t ob[PLAT_STORE_MAX] PLAT_POOL;   /* a user object being made */

static uint32_t bank_rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

#include "factory_bank.h"               /* (generated: app/tools/bank2h.py, in flash) */

/* ================================================================ the sent bank
 * The web librarian's bank, in place of the built-in one, in 29 sectors of the data area (app.h):
 *   +0   the commit record, written last: "SFC1", u32 the bank's length, u32 its CRC-32, u32 ~"SFC1"
 *   +16  the bank, as factory.bin: "SFB1", u16 count, u16 0, u32 offsets[count + 1], the packed patches
 * Sent as SysEx (app_sysex 05 .. 08): its count, then each .fxp as a patch to dest 0x7F (packed here, as a user
 * patch), then its end, which checks and commits it. Erased sector by sector as the bytes reach them. */
#define CB_BASE 0xB7000u
#define CB_SECTORS 29u                  /* (37 before the user wavetables took the last 8) */
#define CB_HEAD 16u
#define CB_MAGIC 0x31434653u            /* "SFC1" */
static struct {
    int on;
    uint32_t count, got, at, erased;   /* at: the next patch's offset in the bank */
    uint32_t ms;                        /* its last message */
} cb;
#define CB_TABLES 96
/* where the patches and their tables must end (an offset in the bank): the end's tables index (8 + 16 a table) still
 * fits after them, so that a bank that fills up can still be closed (it could not: "the flash would not take it") */
#define CB_ROOM (CB_SECTORS * 4096u - CB_HEAD - 8u - 16u * CB_TABLES - 4u)
static struct {
    uint32_t crc, off;
    uint16_t size, frames, flags;
} cbt[CB_TABLES] PLAT_POOL;             /* the sent bank's tables so far (each once) */
static uint32_t ncbt;
static int bank_sent;                   /* the bank playing is the sent one */

static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu, i;
    int k;
    for (i = 0; i < n; i++) {
        c ^= p[i];
        for (k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

/* bytes into the region at off (from CB_BASE), its sectors erased as they are reached */
static int cb_write(uint32_t off, const void *src, uint32_t n)
{
    if (off + n > CB_SECTORS * 4096u)
        return -1;
    while (cb.erased < off + n) {
        if (plat_data_erase(CB_BASE + cb.erased))
            return -1;
        cb.erased += 4096u;
    }
    return plat_data_write(CB_BASE + off, src, n) ? -1 : 0;
}

static const uint8_t *cb_bank(uint32_t *len)   /* the committed sent bank, 0 none */
{
    const uint8_t *h = plat_data(CB_BASE), *p = plat_data(CB_BASE + CB_HEAD);
    uint32_t n;
    if (!h || !p || bank_rd32(h) != CB_MAGIC || bank_rd32(h + 12) != ~CB_MAGIC)
        return 0;
    n = bank_rd32(h + 4);
    if (n < 12u || n > CB_SECTORS * 4096u - CB_HEAD || crc32(p, n) != bank_rd32(h + 8))
        return 0;
    *len = n;
    return p;
}

static uint32_t bank_count(const uint8_t *p, uint32_t len)   /* a bank's patches, 0 not a bank */
{
    uint32_t n;
    if (!p || len < 12u || p[0] != 'S' || p[1] != 'F' || p[2] != 'B' || p[3] != '1')
        return 0;
    n = (uint32_t)p[4] | (uint32_t)p[5] << 8;
    return 8u + 4u * (n + 1u) > len || bank_rd32(p + 8u + 4u * n) > len ? 0 : n;
}

/* the list: the built-in bank, then the imported one (none while one comes) */
static void bank_init(void)
{
    uint32_t cl = 0;
    const uint8_t *c = cb.on ? 0 : cb_bank(&cl);
    fb_n = bank_count(factory_bank, sizeof factory_bank);
    ib_n = bank_count(c, cl);
    if (fb_n > BANK_MAX)
        fb_n = BANK_MAX;
    if (fb_n + ib_n > BANK_MAX)
        ib_n = BANK_MAX - fb_n;
    bank_sent = ib_n != 0;
    bank = ib_n ? c : 0;
    bank_len = ib_n ? cl : 0;
    bank_n = fb_n + ib_n;
}

/* ================================================================ wavetables
 * A bank's tables: their index at offset[count] ("SFW1", u16 count, u16 0, then 16 bytes each: u32 crc, u32 offset,
 * u16 size, u16 frames, u16 flags, u16 0), their samples anywhere in the bank (host/mkbank.c). A patch names its
 * tables by CRC and offset (a user patch: by CRC alone); they are found in the bank playing or the built-in one. */
static int wt_in(const uint8_t *b, uint32_t len, sfm_wt_t *w)
{
    uint32_t n, i, at, cnt;
    const uint8_t *x;
    if (!b || len < 12u)
        return 0;
    cnt = (uint32_t)b[4] | (uint32_t)b[5] << 8;
    if (8u + 4u * (cnt + 1u) > len)
        return 0;
    at = bank_rd32(b + 8u + 4u * cnt);
    if (at + 8u > len || bank_rd32(b + at) != 0x31574653u)   /* "SFW1" */
        return 0;
    n = (uint32_t)b[at + 4] | (uint32_t)b[at + 5] << 8;
    for (i = 0, x = b + at + 8u; i < n && x + 16u <= b + len; i++, x += 16) {
        uint32_t off = bank_rd32(x + 4);
        uint32_t sz = (uint32_t)x[8] | (uint32_t)x[9] << 8, fr = (uint32_t)x[10] | (uint32_t)x[11] << 8;
        if (bank_rd32(x) != w->crc || !sz || !fr || (off & 1u) || off + sz * fr * 2u > len)
            continue;
        w->size = (uint16_t)sz, w->frames = (uint16_t)fr;   /* (by its name alone: it may be shorter than it was) */
        w->src = (const int16_t *)(const void *)(b + off);
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- user wavetables
 * A table of a patch saved to a user slot that no bank has (one sent over SysEx), kept in flash: a sector each,
 * "SFT2", u32 its name (SFM_WT_ID0's CRC), u16 size, u16 frames, u16 flags, u16 0, u32 its samples' CRC, then its
 * samples (SFM_WT_MAX0 at most). Older ones are "SFT1", with no samples' CRC (their name is it) and up to
 * SFM_WT_ID0 samples. Written samples first, so that a table cut short does not check; deleted by erasing its sector. */
#define UWT_BASE 0xD4000u
#define UWT_N 8
#define UWT_MAGIC 0x31544653u           /* "SFT1" */
#define UWT_MAGIC2 0x32544653u          /* "SFT2" */

static uint32_t uwt_rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

static int uwt_get(int k, sfm_wt_t *w)  /* sector k's table, 0 when it has none */
{
    const uint8_t *h = plat_data(UWT_BASE + 4096u * (uint32_t)k);
    uint32_t sz, fr, at;
    if (!h || (bank_rd32(h) != UWT_MAGIC && bank_rd32(h) != UWT_MAGIC2))
        return 0;
    at = bank_rd32(h) == UWT_MAGIC2 ? 20u : 16u;
    sz = uwt_rd16(h + 8), fr = uwt_rd16(h + 10);
    if (sz < 4u || sz > SFM_WT_ID0 || (sz & (sz - 1u)) || !fr || sz * fr > SFM_WT_ID0 ||
        sfm_wt_crc((const int16_t *)(const void *)(h + at), sz * fr) != bank_rd32(h + (at == 20u ? 16u : 4u)))
        return 0;
    w->crc = bank_rd32(h + 4);
    w->size = (uint16_t)sz, w->frames = (uint16_t)fr, w->flags = (uint16_t)uwt_rd16(h + 12);
    w->off = SFM_WT_NONE;
    w->src = (const int16_t *)(const void *)(h + at);
    return 1;
}

static int uwt_find(sfm_wt_t *w)
{
    sfm_wt_t t;
    int k;
    for (k = 0; k < UWT_N; k++)
        if (uwt_get(k, &t) && t.crc == w->crc) {
            w->size = t.size, w->frames = t.frames, w->src = t.src;
            return 1;
        }
    return 0;
}

/* table w in flash (from: the bank its patch came from, 0 a user slot): 0 not found */
static int wt_find1(sfm_wt_t *w, const uint8_t *from, uint32_t from_len)
{
    w->src = 0;
    if (from && w->off != SFM_WT_NONE && !(w->off & 1u) && w->off + (uint32_t)w->size * w->frames * 2u <= from_len) {
        w->src = (const int16_t *)(const void *)(from + w->off);
        return 1;
    }
    return wt_in(bank, bank_len, w) || wt_in(factory_bank, sizeof factory_bank, w) || uwt_find(w);
}

/* p's tables in flash: a table not found is not played */
static void wt_resolve(sfm_patch_t *p, const uint8_t *from, uint32_t from_len)
{
    int sc, o;
    for (sc = 0; sc < 2; sc++)
        for (o = 0; o < 3; o++) {
            sfm_wt_t *w = &p->wt[sc][o];
            if (w->crc && !wt_find1(w, from, from_len)) {
                w->crc = 0;
                p->limited |= LIM_WAVETABLE;
            }
        }
}

/* ---------------------------------------------------------------- the table picker's list (ui.c wt_step)
 * Every table there is to pick, each once: the playing bank's, the built-in bank's (when a sent bank plays), then the
 * user store's. wt_walk: table want into *out (its place), or the place of the table like *like; else -1 - the count */
static const uint8_t *wt_index(const uint8_t *b, uint32_t len, uint32_t *n)
{
    uint32_t at, cnt;
    *n = 0;
    if (!b || len < 12u)
        return 0;
    cnt = (uint32_t)b[4] | (uint32_t)b[5] << 8;
    if (8u + 4u * (cnt + 1u) > len)
        return 0;
    at = bank_rd32(b + 8u + 4u * cnt);
    if (at + 8u > len || bank_rd32(b + at) != 0x31574653u)   /* "SFW1" */
        return 0;
    *n = (uint32_t)b[at + 4] | (uint32_t)b[at + 5] << 8;
    if (at + 8u + 16u * *n > len)
        *n = (len - at - 8u) / 16u;
    return b + at + 8u;
}

static int wt_walk(int want, const sfm_wt_t *like, sfm_wt_t *out)
{
    const uint8_t *src[2] = {bank, bank == factory_bank ? 0 : factory_bank};
    const uint32_t len[2] = {bank_len, sizeof factory_bank};
    sfm_wt_t t, u;
    uint32_t n, j;
    int s, k = 0;
    for (s = 0; s < 2 + UWT_N; s++) {
        const uint8_t *x = s < 2 ? wt_index(src[s], len[s], &n) : 0;
        if (s >= 2)
            n = 1;
        for (j = 0; j < n; j++) {
            if (s < 2) {
                uint32_t off = bank_rd32(x + 16u * j + 4u);
                t.crc = bank_rd32(x + 16u * j);
                t.size = (uint16_t)uwt_rd16(x + 16u * j + 8u), t.frames = (uint16_t)uwt_rd16(x + 16u * j + 10u);
                t.flags = (uint16_t)uwt_rd16(x + 16u * j + 12u), t.pad = 0;
                if (!t.crc || !t.size || !t.frames || (off & 1u) || off + (uint32_t)t.size * t.frames * 2u > len[s])
                    continue;
                t.off = SFM_WT_NONE;
                t.src = (const int16_t *)(const void *)(src[s] + off);
                u = t;
                if (s == 1 && wt_in(bank, bank_len, &u))
                    continue;           /* (the playing bank has it too) */
            } else {
                if (!uwt_get(s - 2, &t))
                    continue;
                u = t;
                if (wt_in(bank, bank_len, &u) || wt_in(factory_bank, sizeof factory_bank, &u))
                    continue;
            }
            if (k == want || (like && like->crc == t.crc)) {
                if (out)
                    *out = t;
                return k;
            }
            k++;
        }
    }
    return -1 - k;
}

static uint8_t cat_id(const char *c)
{
    int i, k;
    if (!c[0])
        c = "OTHER";
    for (i = 0; i < ncat; i++) {
        for (k = 0; c[k] && c[k] == cat_name[i][k]; k++)
            ;
        if (c[k] == cat_name[i][k])
            return (uint8_t)i;
    }
    if (ncat == NCAT)
        return (uint8_t)(NCAT - 1);
    for (k = 0; c[k] && k < 23; k++)
        cat_name[ncat][k] = c[k];
    cat_name[ncat][k] = 0;
    return (uint8_t)ncat++;
}

/* the bank list patch i is in (the built-in or the imported), its length; 0 a user slot */
static const uint8_t *bank_of(uint32_t i, uint32_t *len)
{
    *len = i < fb_n ? (uint32_t)sizeof factory_bank : i < bank_n ? bank_len : 0u;
    return i < fb_n ? factory_bank : i < bank_n ? bank : 0;
}

/* the bank patch i's packed bytes (the built-in bank's, then the imported one's) */
static const uint8_t *bank_patch(uint32_t i, uint32_t *n)
{
    uint32_t a, b, len;
    const uint8_t *k = bank_of(i, &len);
    if (!k)
        return 0;
    i -= i < fb_n ? 0u : fb_n;
    a = bank_rd32(k + 8u + 4u * i);
    b = bank_rd32(k + 12u + 4u * i);
    *n = b - a;
    return k + a;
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

/* A user object: "SFU2", u16 the first patch's length, u16 the second's (0: empty), then the two packed patches.
 * User slot s is object OBJ_USER0 + s / 2, half s % 2. */
#define USER_MAGIC 0x32554653u          /* "SFU2" */

int app_pool_empty(const uint8_t *p, uint32_t n)
{
    return n < 8u || bank_rd32(p) != USER_MAGIC || (p[4] | p[5] | p[6] | p[7]) == 0;
}

/* object o into io: its length, 0 none (or not SurgeFM's) */
static uint32_t user_obj(int o)
{
    int r = plat_store_load(OBJ_USER0 + (uint32_t)o, io, sizeof io);
    uint32_t a, b;
    if (r < 8 || bank_rd32(io) != USER_MAGIC)
        return 0;
    a = (uint32_t)io[4] | (uint32_t)io[5] << 8;
    b = (uint32_t)io[6] | (uint32_t)io[7] << 8;
    return 8u + a + b <= (uint32_t)r ? (uint32_t)r : 0u;
}

/* slot s's packed patch, inside io after user_obj: its bytes, 0 empty */
static const uint8_t *user_half(int s, uint32_t *n)
{
    uint32_t a = (uint32_t)io[4] | (uint32_t)io[5] << 8, b = (uint32_t)io[6] | (uint32_t)io[7] << 8;
    *n = s & 1 ? b : a;
    return *n ? io + 8u + (s & 1 ? a : 0u) : 0;
}

static void user_names(void)
{
    int o, h;
    for (o = 0; o < SFM_USER_OBJS; o++) {
        int ok = user_obj(o) != 0;
        for (h = 0; h < 2; h++) {
            int s = o * 2 + h, k;
            uint32_t n = 0;
            const uint8_t *p = ok ? user_half(s, &n) : 0;
            user_name[s][0] = 0;
            pcat[bank_n + (uint32_t)s] = CAT_NONE;
            if (!p || n < 8u || p[0] != 'S' || p[1] != 'F' || p[2] != 'P' || p[3] != '1')
                continue;
            {
                const char *nm, *ct;
                packed_names(p, n, &nm, &ct);
                pcat[bank_n + (uint32_t)s] = cat_id(ct);
            }
            for (k = 0; k < 31 && 6u + (uint32_t)k < n && p[6 + k]; k++)
                user_name[s][k] = (char)p[6 + k];
            user_name[s][k] = 0;
            if (!k)
                user_name[s][0] = '-', user_name[s][1] = 0;
        }
    }
}

/* ================================================================ the state */
enum { PG_BROWSE, PG_OSC, PG_MIX, PG_FILT, PG_ENV, PG_LFO, PG_GLO, PG_SAVE, PG_MODS, PG_FX, PG_ARP, PG_WTS, PG_PERF,
       PG_STEP, NPG };

static struct {
    int page, sub[NPG], row[NPG];
    int scene;                          /* edited (and, in Single mode, played) */
    int oct;
    int patch;                          /* the browser's: 0 .. bank_n - 1 factory, then the user slots */
    uint8_t cat;                        /* the browser's category (cat_name), CAT_ALL, CAT_FAV, CAT_USER */
    int mbank;                          /* the Perform page's knobs: macros 1-4 (0) or 5-8 (1) */
    uint32_t fav[2];                    /* bit u: user slot u is a favourite (kept in the settings) */
    int fav_slot;                       /* the slot just saved: SAVE again marks it, until fav_until */
    uint32_t fav_until;
    int ov_e, ov_mac;                   /* the value overlay: a page entry (or -1) or a macro (or -1) */
    int ov_mr;                          /* (or the EDIT page's column turned, 1-4; 0 none) */
    uint32_t ov_until;
    int help;                           /* the help card's button (B_*), -1 none */
    uint32_t help_until;
    uint32_t enc_at[NE];                /* each knob's last detent (its speed sets the step) */
    int hold_btn;                       /* EDIT or SEQ pressed on its own page: held HOLD_MS, its long press; -1 */
    uint32_t hold_at;
    int step_cur, lstep;                /* the note sequencer's step chosen; the LFO page's steps row's */
    int hold_pg, hold_sub;              /* SEL pressed: the page and oscillator before (SEL held: back, scene A/B) */
    int mod_on;                         /* REC: K1-K4 set the armed source's depth, not the value */
    int mod_src;                        /* the armed source (MS_*) */
    int mod_cur;                        /* the routing list's line */
    int want;                           /* a patch to load when the stage is free, -1 none */
    int save_slot;
    int wt_sel;                         /* the user wavetable chosen on the full store's page */
    uint32_t keys, btn;
    uint8_t key_note[NKEYS];
    uint32_t key_up[NKEYS];             /* a key let go: its note's off waits KEY_HOLD ms (0: none waits) */
    uint8_t dirty_top, dirty_main, dirty_foot;
    char msg[2][24];
    uint32_t msg_until;
    int voices, cpu, arp_shown;
    uint32_t set_dirty_at;              /* the settings to save at this time (0: saved) */
    uint32_t pj_at;                     /* the patch journal's record to write at this time (0: written) */
    int hold;                           /* a backup streams: no saving */
    int clip;                           /* the browser's copied patch (K2), -1 none */
    int arm_k, arm_i;                   /* a paste (K3) or delete (K4) waiting for its second turn, on patch arm_i */
    uint32_t arm_ms, arm_last;          /* (when it was armed; the knob's last step, a turn's steps not a second turn) */
} ui;

static struct {
    int on, dest, seq, err, save;
    int park, tables;                   /* the render was parked for this transfer's tables; they have the arena */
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

/* ================================================================ debugging (docs/TESTING.md section 3)
 * The log: a ring of recent lines (patch loads, overloads, the second core, SysEx transfers, the user wavetable
 * store), read over USB-MIDI two ways: fm1-base's readout (APP_LOG, F0 7D 4C 47 F7: every line, "<s> <text>"), and
 * SurgeFM's own SysEx 0A (the lines after a sequence number: web/debug.html polls it without clearing the platform's
 * maxima, as the readout does). The CPU: each block's render time (the first core, waiting for the second included)
 * and the second core's time in its jobs, in % of the block; their peaks for the live readout (SysEx 0B) and for the
 * debug stats' 7 bytes (APP_STATS, fm1.toml debug_stats). Main loop, but the CPU's counters (audio interrupt). */
#define DLOG_N 24u
#define DLOG_W 34u                      /* a line's characters: with SysEx 0A's 5 bytes of sequence and time, 39 */
typedef struct {
    uint16_t seq;
    uint32_t ds;                        /* plat_ms / 100 */
    char t[DLOG_W + 1u];
} dlog_t;
static dlog_t dlog[DLOG_N] PLAT_POOL;
static uint16_t dlog_seq;               /* the newest line's sequence number (1 up; 0: none yet) */

static struct {
    volatile uint8_t c0, c0_pk, c1_pk, v_pk, st_c0, st_c1, st_v;   /* % of the block; voices (live and stats peaks) */
    volatile uint32_t over, shed;       /* overloads, voices shed (app_overload) */
    uint32_t over_seen, over_ms, st_n;
    volatile uint8_t over_pk;           /* the worst block among the overloads not yet logged */
    volatile uint8_t loaded_blk;        /* the last block loaded a patch or parked (app_overload sheds nothing) */
    int load_i, load_wait, load_park, cpu2_was, gave_was;
    uint32_t load_ms, cpu2_stk;
} dbg;

/* a line into the ring: the format's %d and %x take a, b, c, d4 in turn, %s takes str, %% is % */
static void dlog_put(const char *f, int32_t a, int32_t b, int32_t c, int32_t d4, const char *str)
{
    dlog_t *l = &dlog[++dlog_seq % DLOG_N];
    char *e = l->t, *end = l->t + DLOG_W;
    int32_t v[4] = {a, b, c, d4};
    int k = 0;
    if (!dlog_seq)
        l = &dlog[++dlog_seq % DLOG_N], e = l->t, end = l->t + DLOG_W;   /* (0 means none) */
    for (; *f && e < end; f++) {
        if (*f != '%' || !f[1]) {
            *e++ = *f;
            continue;
        }
        f++;
        if (*f == '%')
            *e++ = '%';
        else if (*f == 's') {
            const char *q = str ? str : "";
            while (*q && e < end)
                *e++ = *q++;
        } else if (k < 4) {
            uint32_t x = (uint32_t)v[k++], d, base = *f == 'x' ? 16u : 10u;
            char dg[11];
            int n = 0;
            if (base == 10u && v[k - 1] < 0) {
                *e++ = '-';
                x = (uint32_t)-v[k - 1];
            }
            do {
                d = x % base;
                dg[n++] = (char)(d < 10u ? '0' + d : 'A' + d - 10u);
                x /= base;
            } while (x && n < 11);
            while (n && e < end)
                *e++ = dg[--n];
        }
    }
    *e = 0;
    l->seq = dlog_seq;
    l->ds = plat_ms() / 100u;
}

#ifdef APP_LOG
void app_log(void (*line)(const char *t))
{
    uint32_t i;
    for (i = DLOG_N - 1u; i < DLOG_N; i--) {   /* the oldest first */
        const dlog_t *l = &dlog[(uint16_t)(dlog_seq - i) % DLOG_N];
        char b[41], *e = b;
        uint32_t s = l->ds / 10u, d = 100000u;
        const char *q = l->t;
        if (!l->seq || l->seq != (uint16_t)(dlog_seq - i) || dlog_seq < i + 1u)
            continue;
        while (d > s && d > 1u)
            d /= 10u;
        for (; d; d /= 10u)
            *e++ = (char)('0' + s / d % 10u);
        *e++ = ' ';
        while (*q && e < b + 40)
            *e++ = *q++;
        *e = 0;
        line(b);
    }
}
#endif

/* the block's CPU, from app_render (audio interrupt): render ticks and the second core's, n frames */
#define BLKTICKS (32u * (PLAT_TICKS_PER_US * 1000000u / 44100u))   /* a 32-sample block, in clock ticks */

static struct {                        /* app_overload's: the load's average (% x 256), slow blocks running, blocks since a voice was let go */
    uint32_t avg, run, gap;
} ov;

/* The voices the CPU allows (sfm_voice_cap), so that a chord never runs the render late (a block late: the audio runs
 * dry, a click): the patch's load with no voice (base) and a voice's (per), both measured as it plays, % x 256.
 * With the second core, the first renders half the voices (rounded up), the second the rest and the effects (sfm.c
 * fx_job): each core's base is learnt apart (the first's own time, without its wait for the second), per is a voice's
 * on the first core, and the voices are as many as both cores take within the budget. New notes get as many voices as fit in VC_BUDGET %, the oldest given up (faded) past that. A voice's cost is
 * learnt faster upward than downward; a new patch starts from a guess (sfm_voice_guess). */
#define VC_BUDGET 85u
static struct {
    uint32_t base, base2, per, idle;    /* idle: blocks with no voice since the patch loaded; base2 the second core's */
    int cap, logged;
} vc = {0, 0, 8u * 256u, 0, SFM_VOICES, -1};

static void vc_reset(void)              /* a new patch: its costs to learn again, a voice's guessed from what it plays */
{
    uint32_t g = sfm_voice_guess();
    vc.base = vc.base2 = 0, vc.per = g < 256u ? 256u : g, vc.idle = 0;
}

static void vc_learn(uint32_t pct, uint32_t pct2, int v, int two)
{
    uint32_t p = (pct > 200u ? 200u : pct) * 256u, p2 = (pct2 > 200u ? 200u : pct2) * 256u;
    int cap;
    if (v == 0) {
        vc.base = vc.idle ? vc.base - (vc.base >> 2) + (p >> 2) : p;
        vc.base2 = vc.idle ? vc.base2 - (vc.base2 >> 2) + (p2 >> 2) : p2;
        vc.idle += vc.idle < 1000u;
    } else if (vc.idle) {
        uint32_t c = p > vc.base ? (p - vc.base) / (uint32_t)(two ? (v + 1) / 2 : v) : 0u;
        if (c > vc.per)                 /* (up over some 16 blocks, 90 ms: a note's first block, which costs more, */
            vc.per += (c - vc.per) >> 4;    /* does not count for much; down over some 64) */
        else
            vc.per -= (vc.per - c) >> 6;
        if (vc.per < 256u)
            vc.per = 256u;          /* (1 %: a voice costs something) */
    }
    if (!two)
        cap = vc.base >= VC_BUDGET * 256u ? 1 : (int)((VC_BUDGET * 256u - vc.base) / vc.per);
    else {                              /* the first core takes (v + 1) / 2 voices, the second v / 2 and the effects */
        int k1 = vc.base >= VC_BUDGET * 256u ? 0 : (int)((VC_BUDGET * 256u - vc.base) / vc.per),
            k2 = vc.base2 >= VC_BUDGET * 256u ? 0 : (int)((VC_BUDGET * 256u - vc.base2) / vc.per);
        cap = 2 * k1 < 2 * k2 + 1 ? 2 * k1 : 2 * k2 + 1;
    }
    cap = cap < 1 ? 1 : cap > (int)SFM_VOICES ? (int)SFM_VOICES : cap;
    if (cap != vc.cap) {
        vc.cap = cap;
        sfm_voice_cap(cap);
        if (ui.page == PG_PERF)
            ui.dirty_main = 1;          /* (its voices line) */
    }
}

/* the voices a chord may have now (the Perform page): one in a mono mode, else the CPU's and the patch's limit */
static int app_voices(void)
{
    int pl = (int)sfm_patch.v[G_POLYLIMIT];
    if ((int)sfm_patch.v[SFM_SC(ui.scene) + S_POLYMODE] != PM_POLY)
        return 1;
    return pl >= 1 && pl < vc.cap ? pl : vc.cap;
}

static void dbg_cpu(uint32_t t0, uint32_t t1, uint32_t wait, uint32_t n)
{
    uint32_t b = n * (PLAT_TICKS_PER_US * 1000000u / 44100u), p0, p1;
    uint8_t v = (uint8_t)sfm_active();
    if (!b)
        return;
    p0 = t0 * 100u / b, p1 = t1 * 100u / b;
    if (dbg.loaded_blk)
        vc_reset();
    else
        vc_learn((t0 > wait ? t0 - wait : 0u) * 100u / b, p1, v, plat_cpu2_on());
    ov.avg = ov.avg - (ov.avg >> 3) + (p0 > 255u ? 255u : p0) * 32u;   /* (% x 256, over about 8 blocks) */
    if (p0 < 90u)
        ov.run = 0;
    ov.gap += ov.gap < 1000u;
    p0 = p0 > 255u ? 255u : p0, p1 = p1 > 255u ? 255u : p1;
    dbg.c0 = (uint8_t)p0;
    if (p0 > dbg.c0_pk) dbg.c0_pk = (uint8_t)p0;
    if (p1 > dbg.c1_pk) dbg.c1_pk = (uint8_t)p1;
    if (v > dbg.v_pk) dbg.v_pk = v;
    if (p0 > dbg.st_c0) dbg.st_c0 = (uint8_t)p0;
    if (p1 > dbg.st_c1) dbg.st_c1 = (uint8_t)p1;
    if (v > dbg.st_v) dbg.st_v = v;
}

#ifdef APP_STATS
/* the debug stats' 7 bytes (APP_STATS_LAYOUT): the peaks of the last 5 minutes (the snapshot's period): CPU % on each
 * core, voices; the voices shed since the start; the patch playing and its LIMITED flags (LIM_OSC .. LIM_MPE) */
void app_stats(uint8_t out[PLAT_STATS_APP])
{
    uint32_t sh = dbg.shed;
    out[0] = dbg.st_c0, out[1] = dbg.st_c1, out[2] = dbg.st_v;
    out[3] = (uint8_t)(sh < 255u ? sh : 255u);
    out[4] = (uint8_t)ui.patch, out[5] = (uint8_t)((uint32_t)ui.patch >> 8);
    out[6] = (uint8_t)sfm_patch.limited;
    if (++dbg.st_n >= 300u)             /* (once a second) */
        dbg.st_n = 0, dbg.st_c0 = dbg.st_c1 = dbg.st_v = 0;
}
int app_stats_quiet(void) { return sfm_active() == 0 && sfm_arp_playing() < 0; }
#endif

/* a patch load begins (i: the patch, -1 from SysEx): app_loop logs it when the render has it */
static void dbg_load(int i)
{
    dbg.load_i = i;
    dbg.load_wait = 1;
    dbg.load_park = 0;
    dbg.load_ms = plat_ms();
}

/* the main loop's part: a load done, overloads, the second core's state */
static void dbg_poll(void)
{
    uint32_t now = plat_ms();
    static uint32_t fx_at, xr_seen;
    if (vc.cap != vc.logged) {          /* the voices the CPU allows */
        vc.logged = vc.cap;
        if (plat_cpu2_on())             /* (the bases: the first core's, the second's with the effects) */
            dlog_put("voices %d: base %d %d%%, voice %d%%", vc.cap, (int32_t)(vc.base >> 8), (int32_t)(vc.base2 >> 8),
                     (int32_t)(vc.per >> 8), 0);
        else
            dlog_put("voices %d: base %d%%, a voice %d%%", vc.cap, (int32_t)(vc.base >> 8), (int32_t)(vc.per >> 8), 0, 0);
    }
    if (plat_xruns() != xr_seen) {      /* the audio ran dry: a block came too late (a click) */
        dlog_put("xrun x%d cpu pk %d%% v%d", (int32_t)(plat_xruns() - xr_seen), dbg.c0_pk, sfm_active(), 0, 0);
        xr_seen = plat_xruns();
    }
    if (now - fx_at >= 3000u) {         /* each effect's longest block in the last 3 s, % of a block */
        uint32_t b = BLKTICKS;
        int s, ty;
        fx_at = now;
        for (s = 0; s < 16; s++) {
            uint32_t t = sfm_fx_ticks(s, &ty);
            if (ty && t)                /* (with no note too: a chain's own cost) */
                dlog_put("fx slot %d type %d %d%%", s, ty, (int32_t)(t * 100u / b), 0, 0);
        }
        {                               /* a block's parts (tenths of a %): the scenes, the first core's voices, its
                                           wait for the second, the effects, the output */
            uint32_t q[5];
            for (s = 0; s < 5; s++)
                q[s] = sfm_block_part(s) * 1000u / b;
            dlog_put("blk scn %d v %d w %d fx %d", (int32_t)q[0], (int32_t)q[1], (int32_t)q[2], (int32_t)q[3], 0);
            dlog_put("blk out %d", (int32_t)q[4], 0, 0, 0, 0);
        }
        if (sfm_active()) {             /* a voice's parts (tenths of a %) */
            uint32_t q[9];
            for (s = 0; s < 9; s++)
                q[s] = sfm_voice_part(s) * 1000u / b;
            dlog_put("voice copy %d pitch %d env %d lfo %d", (int32_t)q[0], (int32_t)q[1], (int32_t)q[2], (int32_t)q[3], 0);
            dlog_put("voice osc %d mix %d fset %d", (int32_t)q[4], (int32_t)q[5], (int32_t)q[6], 0, 0);
            dlog_put("voice gain %d fblk %d", (int32_t)q[7], (int32_t)q[8], 0, 0, 0);
        }
        if (sfm_str_n && sfm_active()) {   /* String's parts: its setup a block (flash), its loop; its longest setup
                                              (a note's start); tenths of a % */
            uint32_t n = sfm_str_n, u = sfm_str_tk[0] / n * 1000u / b, l = sfm_str_tk[1] / n * 1000u / b;
            dlog_put("string set %d loop %d start %d", (int32_t)u, (int32_t)l, (int32_t)(sfm_str_pk * 1000u / b), 0, 0);
        }
        sfm_str_tk[0] = sfm_str_tk[1] = sfm_str_n = sfm_str_pk = 0;
        if (sfm_win_n && sfm_active()) {   /* Window's parts, an oscillator's block on average (hundredths of a %) */
            uint32_t n = sfm_win_n;
            dlog_put("window set %d loop %d filt %d", (int32_t)(sfm_win_tk[0] / n * 10000u / b),
                     (int32_t)(sfm_win_tk[1] / n * 10000u / b), (int32_t)(sfm_win_tk[2] / n * 10000u / b), 0, 0);
        }
        sfm_win_tk[0] = sfm_win_tk[1] = sfm_win_tk[2] = sfm_win_n = 0;
        if (sfm_tw_n && sfm_active())   /* Twist: an oscillator's block, on average and the longest (a note's start);
                                           tenths of a % */
            dlog_put("twist avg %d max %d", (int32_t)(sfm_tw_tk / sfm_tw_n * 1000u / b), (int32_t)(sfm_tw_pk * 1000u / b),
                     0, 0, 0);
        sfm_tw_tk = sfm_tw_n = sfm_tw_pk = 0;
        for (s = -2; s < OT_N; s++) {   /* an oscillator of each type played, and a voice without them (x10: tenths) */
            uint32_t t = sfm_osc_ticks(s);
            if (t && sfm_active())
                dlog_put(s == -2 ? "voice rest avg %d.%d%%" : s < 0 ? "voice rest %d.%d%%" : "osc type %d %d.%d%%", s < 0 ? (int32_t)(t * 100u / b) : s,
                         s < 0 ? (int32_t)(t * 1000u / b % 10u) : (int32_t)(t * 100u / b),
                         (int32_t)(t * 1000u / b % 10u), 0, 0);
        }
    }
    if (dbg.load_wait) {
        if (sfm_parked())
            dbg.load_park = 1;
        if (sfm_loaded()) {
            uint32_t tb, all;
            int sc, o, nt = 0;
            for (sc = 0; sc < 2; sc++)
                for (o = 0; o < 3; o++)
                    nt += sfm_patch.wt[sc][o].crc != 0u;
            sfm_arena_use(&tb, &all);
            dbg.load_wait = 0;
            (void)all;
            dlog_put("load %d %s", dbg.load_i, 0, 0, 0, sfm_patch.name);
            dlog_put(dbg.load_park ? " lim %x wt %d %dK %dms parked" : " lim %x wt %d %dK %dms",
                     (int32_t)sfm_patch.limited, nt, (int32_t)((tb + 1023u) / 1024u), (int32_t)(now - dbg.load_ms), 0);
        }
    }
    if (dbg.over != dbg.over_seen && now - dbg.over_ms >= 1000u) {
        dlog_put("overload x%d cpu %d%% v%d shed %d", (int32_t)(dbg.over - dbg.over_seen), dbg.over_pk,
                 sfm_active(), (int32_t)dbg.shed, 0);
        dbg.over_seen = dbg.over;
        dbg.over_ms = now;
        dbg.over_pk = 0;
    }
    {
        int on = plat_cpu2_on(), g = plat_cpu2_gave_up();
        uint32_t stk = plat_cpu2_stack();
        if (on != dbg.cpu2_was || g != dbg.gave_was) {
            static const char *const why[6] = {"", "misread a job", "a job late", "barred", "faulted", "no answer"};
            dlog_put(on ? "cpu2 on stk %d" : "cpu2 off: %s stk %d", (int32_t)stk, 0, 0, 0,
                     why[g >= 0 && g < 6 ? g : 0]);
            dbg.cpu2_was = on, dbg.gave_was = g;
        }
        if (stk >= dbg.cpu2_stk + 256u) {   /* its deepest stack, each 256 bytes deeper */
            dbg.cpu2_stk = stk;
            dlog_put("cpu2 stack %d of %d", (int32_t)stk, 4096, 0, 0, 0);
        }
    }
}

/* a deliberate crash for testing the crash history and its names (SysEx 0C "CRASH"): a call to address 0, outside
 * the PC limit (felucca-bsp fm1_guard.h): pc 0, rets inside this function */
__attribute__((noinline)) static void dbg_test_crash(void)
{
    void (*volatile f)(void) = 0;
    dlog_put("test crash", 0, 0, 0, 0, 0);
    f();
}

/* ================================================================ settings */
typedef struct {
    uint32_t magic;                     /* "SFS2" ("SFS1": the first four alone) */
    int16_t patch, scene, oct, pad;
    int16_t arp[ARP_N];                 /* the arpeggiator's settings (ui.c arp_v) */
    uint32_t fav[2];                    /* the favourite user slots ("SFS3"; "SFS2" has none) */
    uint8_t seq_note[16], seq_type[16]; /* the note sequencer ("SFS4"; "SFS3" has none) */
    int8_t seq_len, seq_rate, pad2[2];
    uint8_t seq_note2[SEQ_STEPS - 16], seq_type2[SEQ_STEPS - 16];   /* its steps 17-64 ("SFS5") */
} settings_t;
#define SET_MAGIC1 0x31534653u
#define SET_MAGIC2 0x32534653u
#define SET_MAGIC3 0x33534653u
#define SET_MAGIC4 0x34534653u
#define SET_MAGIC 0x35534653u
#define SET_SIZE4 ((int)__builtin_offsetof(settings_t, seq_note2))
#define SET_SIZE2 ((int)__builtin_offsetof(settings_t, fav))
#define SET_SIZE3 ((int)__builtin_offsetof(settings_t, seq_note))
#define SET_SIZE1 12

static void settings_touch(void) { ui.set_dirty_at = plat_ms() + 3000u; }
static void pj_save(void);

static void settings_save(void)
{
    settings_t s;
    s.magic = SET_MAGIC;
    s.patch = (int16_t)ui.patch;
    s.scene = (int16_t)ui.scene;
    s.oct = (int16_t)ui.oct;
    s.pad = 0;
    for (int i = 0; i < ARP_N; i++)
        s.arp[i] = (int16_t)(arp_v[i] * (i == ARP_GATE ? 100.0f : 1.0f) + 0.5f);
    s.fav[0] = ui.fav[0], s.fav[1] = ui.fav[1];
    for (int i = 0; i < SEQ_STEPS; i++)
        *(i < 16 ? &s.seq_note[i] : &s.seq_note2[i - 16]) = sfm_nseq.note[i],
        *(i < 16 ? &s.seq_type[i] : &s.seq_type2[i - 16]) = sfm_nseq.type[i];
    s.seq_len = sfm_nseq.len, s.seq_rate = sfm_nseq.rate, s.pad2[0] = s.pad2[1] = 0;
    {
        uint32_t t0 = plat_ms(), h0 = plat_flash_held();
        int r = plat_store_save(OBJ_SETTINGS, &s, sizeof s);
        dlog_put("settings saved %dms r%d held %d", (int32_t)(plat_ms() - t0), r, (int32_t)(plat_flash_held() - h0), 0, 0);
    }
    ui.set_dirty_at = 0;
    pj_save();                          /* (the journal's newest record wins at boot: the same patch there) */
}

/* The patch journal: the patch chosen, the octave and the scene, appended as 8-byte records to the data area's free
 * sector 0xDE000 (above the panel's pair at 0xDC000, below PLAT_DATA_HI). A record is a page program of 8 bytes, a
 * window of microseconds; a store save erases a sector (felucca-bsp's sliced erase still stops the key and LED scan
 * for ~10 ms: the LEDs blinked 3 s after each preset change). The sector is erased only when it is full (512 changes)
 * or holds something else, and then only when nothing sounds. At boot the newest record wins over the settings'
 * patch and octave. A record: 'S', patch (16 bits), octave + 3 | scene << 3, three zeros, a check */
#define PJ_BASE 0xDE000u
#define PJ_N 512
static int pj_next = -1;                /* the next free record; -1 not scanned yet; PJ_N: full or foreign, erase first */

static uint8_t pj_check(const uint8_t *r) { return (uint8_t)(r[0] + r[1] + r[2] + r[3] + r[4] + r[5] + r[6]) ^ 0xA5u; }

/* the newest record (1, its fields in *patch, *oct, *scene), or 0 none; pj_next set */
static int pj_scan(int *patch, int *oct, int *scene)
{
    const uint8_t *p = plat_data(PJ_BASE);
    int k, got = 0;
    pj_next = PJ_N;
    if (!p)
        return 0;
    for (k = 0; k < PJ_N; k++) {
        const uint8_t *r = p + 8 * k;
        uint32_t j, ff = 1;
        for (j = 0; j < 8u; j++)
            ff &= r[j] == 0xFFu;
        if (ff) {
            pj_next = k;
            break;
        }
        if (r[0] != 'S' || r[7] != pj_check(r))
            return pj_next = PJ_N, 0;    /* (another firmware's bytes: erased before the first record) */
        *patch = r[1] | r[2] << 8, *oct = (r[3] & 7) - 3, *scene = r[3] >> 3 & 1;
        got = 1;
    }
    return got;
}

static void pj_touch(void) { ui.pj_at = plat_ms() + 1500u; }

static void pj_save(void)
{
    uint8_t r[8];
    int a, b, c;
    if (pj_next < 0)
        (void)pj_scan(&a, &b, &c);
    if (pj_next >= PJ_N) {              /* full: erased once nothing sounds */
        uint32_t t0 = plat_ms();
        if (sfm_active() || sfm_arp_playing() >= 0)
            return;
        if (plat_data_erase(PJ_BASE)) {
            ui.pj_at = 0;
            return;
        }
        pj_next = 0;
        dlog_put("patch journal erased %dms", (int32_t)(plat_ms() - t0), 0, 0, 0, 0);
    }
    r[0] = 'S', r[1] = (uint8_t)ui.patch, r[2] = (uint8_t)((uint32_t)ui.patch >> 8);
    r[3] = (uint8_t)((ui.oct + 3) | (ui.scene & 1) << 3), r[4] = r[5] = r[6] = 0;
    r[7] = pj_check(r);
    if (plat_data_write(PJ_BASE + 8u * (uint32_t)pj_next, r, 8))
        pj_next = PJ_N;                 /* (a bad record: erased and written again next time) */
    else
        pj_next++;
    ui.pj_at = 0;
}

/* ================================================================ loading */
static int load_now(int i)
{
    const uint8_t *p = 0;
    uint32_t n = 0;
    if (!sfm_loaded() || rx.on || cb.on)
        return 0;                       /* the stage is busy, or a bank comes: later */
    if (i < (int)bank_n) {
        p = bank_patch((uint32_t)i, &n);
    } else {
        int u = i - (int)bank_n;
        p = user_name[u][0] && user_obj(u / 2) ? user_half(u, &n) : 0;
        if (!p || sfm_patch_unpack(&stage, p, n)) {
            app_say("EMPTY", "NOTHING SAVED THERE YET");   /* the patch playing stays */
            return 1;
        }
        n = 0;
    }
    if (n && sfm_patch_unpack(&stage, p, n))
        sfm_patch_init(&stage);
    {
        uint32_t fl;
        const uint8_t *from = bank_of((uint32_t)i, &fl);
        wt_resolve(&stage, from, fl);
    }
    ui.scene = (int)stage.v[G_SCENE_ACTIVE] == 1;
    dbg_load(i);
    sfm_load(&stage);
    return 1;
}

static void choose(int i)
{
    int n = npatches();
    ui.patch = ((i % n) + n) % n;
    ui.want = ui.patch;
    ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
    pj_touch();                         /* (the journal, not the settings: no erase) */
}

static int is_fav(int i)                 /* patch i (of the whole list) a favourite */
{
    int u = i - (int)bank_n;
    return u >= 0 && u < SFM_USER_N && user_name[u][0] && (ui.fav[u >> 5] >> (u & 31) & 1u);
}

/* the browser's list for ui.cat */
static void view_build(void)
{
    int n = npatches(), i;
    view_n = 0;
    for (i = 0; i < n; i++) {
        int user = i >= (int)bank_n, keep;
        if (ui.cat == CAT_ALL)
            keep = !user || user_name[i - (int)bank_n][0];
        else if (ui.cat == CAT_FACT)
            keep = i < (int)fb_n;
        else if (ui.cat == CAT_IMP)
            keep = i >= (int)fb_n && !user;
        else if (ui.cat == CAT_FAV)
            keep = is_fav(i);
        else if (ui.cat == CAT_USER)
            keep = user;
        else
            keep = pcat[i] == ui.cat && (!user || user_name[i - (int)bank_n][0]);
        if (keep)
            view[view_n++] = (uint16_t)i;
    }
    ui.dirty_main = ui.dirty_foot = ui.dirty_top = 1;
}

static int view_pos(void)                /* ui.patch's place in the list, -1 not in it */
{
    int k;
    for (k = 0; k < view_n; k++)
        if (view[k] == ui.patch)
            return k;
    return -1;
}

/* the category after ui.patch was set elsewhere (boot, a save, a program change): the one shown if the patch is in
 * it, else its own (a user patch: USER) */
static void view_sync(void)
{
    if (!CAT_SPECIAL(ui.cat) && ui.cat >= NCAT)
        ui.cat = CAT_ALL;
    view_build();
    if (view_pos() < 0) {
        ui.cat = ui.patch >= (int)bank_n ? CAT_USER : pcat[ui.patch] < NCAT ? pcat[ui.patch] : CAT_ALL;
        view_build();
    }
}

/* PRESET (and SELECT, K1 on the browser): the next patch in the list */
static void browse(int d)
{
    int k = view_pos();
    if (!view_n)
        return;
    k = k < 0 ? (d > 0 ? d - 1 : d) : k + d;
    choose(view[((k % view_n) + view_n) % view_n]);
}

/* the categories in order: ALL, FACTORY, IMPORTED (with an imported bank), USER, FAVOURITES, then the sounds'
 * (the banks' and the user patches', as first met); their number */
static int bank_cats(uint8_t *out)
{
    int i, k, n = 0, s;
    out[n++] = CAT_ALL;
    out[n++] = CAT_FACT;
    if (ib_n)
        out[n++] = CAT_IMP;
    out[n++] = CAT_USER;
    out[n++] = CAT_FAV;
    s = n;
    for (i = 0; i < npatches(); i++) {
        if (pcat[i] >= NCAT || (i >= (int)bank_n && !user_name[i - (int)bank_n][0]))
            continue;
        for (k = s; k < n && out[k] != pcat[i]; k++)
            ;
        if (k == n && n < NCAT + 5)
            out[n++] = pcat[i];
    }
    return n;
}

/* ALGO on the browser: the next category, playing its first patch unless the patch playing is in it */
static void browse_cat(int d)
{
    uint8_t c[NCAT + 5];
    int n = bank_cats(c), k;
    for (k = 0; k < n && c[k] != ui.cat; k++)
        ;
    if (k == n)
        k = 0;
    ui.cat = c[(((k + d) % n) + n) % n];
    view_build();
    if (view_n && view_pos() < 0) {
        for (k = 0; k < view_n && view[k] >= bank_n && !user_name[view[k] - bank_n][0]; k++)
            ;                           /* (USER: its first saved slot) */
        if (k < view_n)
            choose(view[k]);
    }
}

static struct {                         /* a patch being sent to the computer (SysEx 0F, 10) */
    int on, which, idx;
    uint32_t next;                      /* the chunk the writer is at */
    uint32_t len, gen;                  /* the playing patch's (which 2): its packed bytes, in pk; its load */
} ex;

/* user slot slot's patch made pp (n packed bytes; n = 0 empties it), the other slot of its object kept: 0 done, -2 the
 * two do not fit an object, -1 the flash refused */
static int user_put(int slot, uint8_t *pp, uint32_t n)
{
    if (slot < 0 || slot >= SFM_USER_N || ui.hold)
        return -1;
    {
        uint32_t len[2], on = 0, k, at;
        const uint8_t *other = user_obj(slot / 2) ? user_half(slot ^ 1, &on) : 0;
        const uint8_t *src[2];
        if (!other)
            on = 0;
        if (8u + n + on > sizeof ob) {  /* too big together: both without their creators (the other copied to ob's end) */
            uint8_t *o2 = ob + sizeof ob - on;
            for (k = 0; k < on; k++)
                o2[k] = other[k];
            n = n ? sfm_patch_no_author(pp, n) : 0;
            on = on ? sfm_patch_no_author(o2, on) : 0;
            other = o2;
        }
        if ((pp && !n) || 8u + n + on > sizeof ob) {
            dlog_put("save %d: %d B beside %d B, too big", slot, (int32_t)n, (int32_t)on, 0, 0);
            return -2;                  /* the two together do not fit an object */
        }
        len[slot & 1] = n, src[slot & 1] = pp;
        len[(slot & 1) ^ 1] = on, src[(slot & 1) ^ 1] = other;
        ob[0] = 'S', ob[1] = 'F', ob[2] = 'U', ob[3] = '2';
        ob[4] = (uint8_t)len[0], ob[5] = (uint8_t)(len[0] >> 8), ob[6] = (uint8_t)len[1], ob[7] = (uint8_t)(len[1] >> 8);
        for (at = 8, k = 0; k < len[0]; k++)
            ob[at++] = src[0][k];
        for (k = 0; k < len[1]; k++)
            ob[at++] = src[1][k];
        if (plat_store_save(OBJ_USER0 + (uint32_t)(slot / 2), ob, at))
            return -1;
    }
    user_names();
    return 0;
}

/* the playing patch packed into pk, its tables by CRC alone: found in whichever bank has them; 0 too big */
static uint32_t pack_playing(void)
{
    uint32_t off[6], k, n;
    ex.on = 0;                          /* (a patch being sent from pk: over) */
    for (k = 0; k < 6u; k++)
        off[k] = sfm_patch.wt[k / 3u][k % 3u].off, sfm_patch.wt[k / 3u][k % 3u].off = SFM_WT_NONE;
    n = sfm_patch_pack(&sfm_patch, pk, sizeof pk);
    for (k = 0; k < 6u; k++)
        sfm_patch.wt[k / 3u][k % 3u].off = off[k];
    return n;
}

/* patch from (any in the list) copied into user slot slot: 0 done, 1 nothing there, else user_put's */
static int user_paste(int from, int slot)
{
    const uint8_t *p = 0;
    uint32_t n = 0, k;
    if (from < 0 || from >= npatches())
        return 1;
    if (from < (int)bank_n)
        p = bank_patch((uint32_t)from, &n);
    else if (user_name[from - (int)bank_n][0] && user_obj((from - (int)bank_n) / 2))
        p = user_half(from - (int)bank_n, &n);   /* (in io, which user_put reads again: copied first) */
    if (!p || n < 8u || n > sizeof pk)
        return 1;
    ex.on = 0;
    for (k = 0; k < n; k++)
        pk[k] = p[k];
    return user_put(slot, pk, n);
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
    n = pack_playing();
    if (!n)
        return -1;
    return user_put(slot, pk, n);
}

/* The playing patch's tables that no bank has and the user store has not: into the store. 0 all kept; 1 the store is
 * full (uwt_pend: the table waiting); -1 the flash refused */
static int uwt_pend = -1;               /* scene * 3 + oscillator */
static int uwt_keep(void)
{
    int i, k;
    uwt_pend = -1;
    for (i = 0; i < 6; i++) {
        sfm_wt_t w = sfm_patch.wt[i / 3][i % 3], t;
        const sfm_wtr_t *r = sfm_wt(i / 3, i % 3);
        uint8_t h[20];
        uint32_t n, c;
        if (!w.crc || wt_in(bank, bank_len, &w) || wt_in(factory_bank, sizeof factory_bank, &w) || uwt_find(&w))
            continue;
        if (!r->t || r->size != w.size || r->frames != w.frames)
            continue;                   /* (not playing: nothing to keep) */
        for (k = 0; k < UWT_N && uwt_get(k, &t); k++)
            ;
        if (k == UWT_N) {
            uwt_pend = i;
            dlog_put("uwt full", 0, 0, 0, 0, 0);
            return 1;
        }
        n = (uint32_t)w.size * w.frames * 2u;
        c = sfm_wt_crc(r->t, n / 2u);
        h[0] = 'S', h[1] = 'F', h[2] = 'T', h[3] = '2';
        h[4] = (uint8_t)w.crc, h[5] = (uint8_t)(w.crc >> 8), h[6] = (uint8_t)(w.crc >> 16), h[7] = (uint8_t)(w.crc >> 24);
        h[8] = (uint8_t)w.size, h[9] = (uint8_t)(w.size >> 8), h[10] = (uint8_t)w.frames, h[11] = (uint8_t)(w.frames >> 8);
        h[12] = (uint8_t)w.flags, h[13] = (uint8_t)(w.flags >> 8), h[14] = h[15] = 0;
        h[16] = (uint8_t)c, h[17] = (uint8_t)(c >> 8), h[18] = (uint8_t)(c >> 16), h[19] = (uint8_t)(c >> 24);
        if (plat_data_erase(UWT_BASE + 4096u * (uint32_t)k) ||
            plat_data_write(UWT_BASE + 4096u * (uint32_t)k + 20u, r->t, n) ||
            plat_data_write(UWT_BASE + 4096u * (uint32_t)k, h, 20)) {
            dlog_put("uwt write %d failed", k, 0, 0, 0, 0);
            return -1;
        }
        dlog_put("uwt write %d crc %x %dx%d", k, (int32_t)w.crc, w.size, w.frames, 0);
    }
    return 0;
}

static void uwt_delete(int k)
{
    dlog_put("uwt delete %d", k, 0, 0, 0, 0);
    (void)plat_data_erase(UWT_BASE + 4096u * (uint32_t)k);
}

/* which user patches use each stored table: the first's slot (-1 none) and how many */
static int uwt_user[UWT_N], uwt_users[UWT_N];
static void uwt_usage(void)
{
    int k, s, i;
    sfm_wt_t t[UWT_N];
    for (k = 0; k < UWT_N; k++)
        uwt_user[k] = -1, uwt_users[k] = 0, t[k].crc = uwt_get(k, &t[k]) ? t[k].crc : 0;
    for (s = 0; s < SFM_USER_N; s++) {
        uint32_t n, c[6];
        const uint8_t *p = user_name[s][0] && user_obj(s / 2) ? user_half(s, &n) : 0;
        if (!p || !sfm_patch_wt_crcs(p, n, c))
            continue;
        for (k = 0; k < UWT_N; k++)
            for (i = 0; i < 6; i++)
                if (t[k].crc && c[i] == t[k].crc) {
                    if (uwt_user[k] < 0)
                        uwt_user[k] = s;
                    uwt_users[k]++;
                    break;
                }
    }
}

/* ================================================================ SysEx */
static void sx_answer(uint8_t cmd, uint8_t status, const uint8_t *extra, uint32_t n)
{
    uint8_t f[96];
    uint32_t k = 0, i;
    f[k++] = 0xF0, f[k++] = 0x7D, f[k++] = 0x53, f[k++] = 0x46, f[k++] = 0x7F, f[k++] = cmd, f[k++] = status;
    for (i = 0; i < n && k < sizeof f - 1u; i++)
        f[k++] = extra[i] & 0x7Fu;
    f[k++] = 0xF7;
    (void)plat_sysex_send(f, k);
    if (cmd != 2 && cmd != 4 && cmd != 9 && cmd < 0x0A)   /* (not the chunks, nor the questions) */
        dlog_put("sysex %x status %d", cmd, status, 0, 0, 0);
}

static void banks_changed(void);

/* a patch coming with wavetables: the render parked, then the arena for them (each shrunk to SFM_WT_MAX0 samples) */
static void rx_tables(void)
{
    uint32_t bytes;
    void *a;
    if (rx.tables || !sfm_fxp_has_tables(&fxp))
        return;
    if (!sfm_parked()) {
        sfm_park();
        rx.park = 1;
        return;
    }
    a = sfm_arena(&bytes);
    if (!a)
        return;
    rx.park = 1;
    sfm_fxp_tables(&fxp, (int16_t *)a, (bytes < SFM_WT_RAM ? bytes : SFM_WT_RAM) / 2u, SFM_WT_MAX0);
    rx.tables = 1;
}

/* the patch playing again after a transfer that parked the render and loaded nothing */
static void rx_unpark(void)
{
    if (rx.park && sfm_loaded())
        ui.want = ui.patch;
    rx.park = 0;
}

/* a sent bank's patch: its tables into the bank first (each once), their offsets into it */
static int cb_tables(sfm_patch_t *p)
{
    int sc, o;
    uint32_t k;
    for (sc = 0; sc < 2; sc++)
        for (o = 0; o < 3; o++) {
            sfm_wt_t *w = &p->wt[sc][o];
            uint32_t bytes = (uint32_t)w->size * w->frames * 2u;
            if (!w->crc || !w->src)
                continue;
            for (k = 0; k < ncbt && cbt[k].crc != w->crc; k++)
                ;
            if (k == ncbt) {
                uint32_t at = (cb.at + 3u) & ~3u;
                if (ncbt == CB_TABLES || at + bytes > CB_ROOM || cb_write(CB_HEAD + at, w->src, bytes))
                    return -1;
                cbt[k].crc = w->crc, cbt[k].off = at;
                cbt[k].size = w->size, cbt[k].frames = w->frames, cbt[k].flags = w->flags;
                ncbt++;
                cb.at = at + ((bytes + 3u) & ~3u);
            }
            w->off = cbt[k].off;
            w->src = 0;
        }
    return 0;
}

/* ---------------------------------------------------------------- patches back to the computer (0E, 0F, 10)
 * 0E which idx: a patch's name and category (which: 0 the bank playing, 1 the user slots); 0F which idx: that patch
 * as a Surge .fxp (sfm_fxw), its size; 10 k: its k-th 512 bytes, 7 in 8 (the librarian keeps them). 0F 2: the patch
 * playing, edits included (the web editor) */
#define EX_CHUNK 512u
static sfm_fxw_t fxw;

/* "the bank" of SysEx 09, 0E, 0F (the librarian's): the imported one when there is one, else the built-in */
static uint32_t ex_bank_n(void) { return ib_n ? ib_n : fb_n; }
static uint32_t ex_at(int idx) { return (uint32_t)idx + (ib_n ? fb_n : 0u); }

static const uint8_t *ex_packed(int which, int idx, uint32_t *n)   /* patch idx's packed bytes, 0 none */
{
    *n = 0;
    if (which == 2) {
        *n = ex.len;
        return sfm_loaded() && sfm_gen() == ex.gen ? pk : 0;
    }
    if (which == 0)
        return idx >= 0 && (uint32_t)idx < ex_bank_n() ? bank_patch(ex_at(idx), n) : 0;
    if (idx < 0 || idx >= SFM_USER_N || !user_obj(idx / 2))
        return 0;
    return user_half(idx, n);
}

static int ex_begin(int which, int idx)
{
    uint32_t n;
    const uint8_t *p;
    int o;
    ex.on = 0;
    if (which == 2) {
        if (!sfm_loaded() || sfm_parked() || rx.on || cb.on)
            return -1;
        ex.gen = sfm_gen(), ex.len = pack_playing();
    }
    p = ex_packed(which, idx, &n);
    if (!p || sfm_fxw_begin(&fxw, p, n))
        return -1;
    for (o = 0; o < 6; o++) {
        sfm_wt_t *w = &fxw.wt[o / 3][o % 3];
        uint32_t fl = 0;
        const uint8_t *from = which == 0 ? bank_of(ex_at(idx), &fl) : 0;
        if (w->crc && !wt_find1(w, from, fl)) {
            const sfm_wtr_t *r = sfm_wt(o / 3, o % 3);
            if (which == 2 && r->t && r->size == w->size && r->frames == w->frames)
                w->src = r->t;          /* (one sent and not saved: as it plays) */
            else
                w->crc = 0;             /* (not found: the .fxp goes without it) */
        }
    }
    sfm_fxw_size(&fxw);
    ex.on = 1, ex.which = which, ex.idx = idx, ex.next = 0;
    return 0;
}

static void ex_chunk(uint32_t k)
{
    uint8_t d[EX_CHUNK], f[16];
    uint32_t n, i, nf = 0, len;
    const uint8_t *pk;
    if (!ex.on || k * EX_CHUNK >= fxw.total) {
        sx_answer(0x10, 3, 0, 0);
        return;
    }
    pk = ex_packed(ex.which, ex.idx, &len);   /* (a user slot's bytes are read again: io is shared) */
    if (!pk) {
        sx_answer(0x10, 3, 0, 0);
        return;
    }
    fxw.pk = pk;
    if (k != ex.next) {                 /* (asked again, or out of order: from the start) */
        sfm_fxw_size(&fxw);
        for (ex.next = 0; ex.next < k; ex.next++)
            sfm_fxw_read(&fxw, d, EX_CHUNK);
    }
    n = sfm_fxw_read(&fxw, d, EX_CHUNK);
    ex.next = k + 1u;
    if (plat_sysex_begin())
        return;
    f[nf++] = 0xF0, f[nf++] = 0x7D, f[nf++] = 0x53, f[nf++] = 0x46, f[nf++] = 0x7F, f[nf++] = 0x10, f[nf++] = 0;
    f[nf++] = (uint8_t)(k & 0x7Fu), f[nf++] = (uint8_t)(k >> 7 & 0x7Fu);
    plat_sysex_put(f, nf);
    for (i = 0; i < n; i += 7) {        /* 7 bytes in 8: the first holds their high bits */
        uint32_t j, m = n - i < 7u ? n - i : 7u;
        nf = 0;
        f[nf++] = 0;
        for (j = 0; j < m; j++)
            f[0] |= (uint8_t)((d[i + j] >> 7) << j), f[nf++] = d[i + j] & 0x7Fu;
        plat_sysex_put(f, nf);
    }
    f[0] = 0xF7;
    plat_sysex_put(f, 1);
    plat_sysex_end();
}

/* ---------------------------------------------------------------- the web editor (web/editor.html)
 *   11                  the patch playing: GEN (its load, 7 bits), its number (two), its user slot + 1 (0: none), voices,
 *                       CPU %, the scene shown, the values' sum (ed_hash: 28 bits in four); 3: one is loading
 *   12 GEN ID(2) E(8)   one edit (edit.h ed_set): the value's 32 bits, flags, deform type (2), 7 in 8; ED_WT +
 *                       scene * 3 + oscillator: its next (1) or previous (-1) wavetable
 *   13 GEN SLOT NAME 0 CATEGORY 0   the patch playing saved to user slot SLOT (0..59) under that name
 * 4: another patch plays than the one GEN names (the page reads it again); 8: saved, but the wavetable store is full */
#define ED_WT 0x1C10
static void par_after(int id);
static void wt_step(int sc, int o, int d);
static int save_done(int slot);

static void ed_sysex(const uint8_t *p, uint32_t n)
{
    uint8_t c = p[3];
    if (!sfm_loaded() || sfm_parked() || rx.on || cb.on) {
        sx_answer(c, 3, 0, 0);
        return;
    }
    if (c == 0x11) {
        uint32_t h = ed_hash(), pt = (uint32_t)ui.patch;
        uint8_t a[11];
        a[0] = (uint8_t)sfm_gen(), a[1] = (uint8_t)pt, a[2] = (uint8_t)(pt >> 7);
        a[3] = pt >= bank_n ? (uint8_t)(pt - bank_n + 1u) : 0;
        a[4] = (uint8_t)sfm_active(), a[5] = dbg.c0, a[6] = (uint8_t)ui.scene;
        a[7] = (uint8_t)h, a[8] = (uint8_t)(h >> 7), a[9] = (uint8_t)(h >> 14), a[10] = (uint8_t)(h >> 21);
        sx_answer(c, 0, a, sizeof a);
        return;
    }
    if (n < 7u || p[4] != (sfm_gen() & 0x7Fu)) {
        sx_answer(c, n < 7u ? 2 : 4, 0, 0);
        return;
    }
    if (c == 0x12) {
        int id = p[5] | p[6] << 7, k, st = 2;
        uint8_t b[7];
        if (n == 15u) {
            uint32_t v;
            for (k = 0; k < 7; k++)
                b[k] = (uint8_t)(p[8 + k] | (p[7] >> k & 1u) << 7);
            v = bank_rd32(b);
            if (id >= ED_WT && id < ED_WT + 6)
                wt_step((id - ED_WT) / 3, (id - ED_WT) % 3, v >> 31 ? -1 : 1), st = 0;
            else
                st = ed_set(id, v, b[4], b[5] | b[6] << 8);
            if (!st && id < SFM_NP)
                par_after(id);
            ui.dirty_main = ui.dirty_foot = 1;
        }
        sx_answer(c, (uint8_t)st, 0, 0);
        return;
    }
    {                                   /* 13 */
        uint32_t i = 6, k;
        int slot = p[5];
        if (slot >= SFM_USER_N || ui.hold) {
            sx_answer(c, 2, 0, 0);
            return;
        }
        for (k = 0; i < n && p[i] && k < sizeof sfm_patch.name - 1u; k++)
            sfm_patch.name[k] = (char)p[i++];
        sfm_patch.name[k] = 0;
        for (i++, k = 0; i < n && p[i] && k < sizeof sfm_patch.category - 1u; k++)
            sfm_patch.category[k] = (char)p[i++];
        sfm_patch.category[k] = 0;
        sx_answer(c, (uint8_t)save_done(slot), 0, 0);
    }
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
        ex.on = 0;
        rx.dest = n > 4u ? p[4] : 0;
        rx.tables = 0;
        if (rx.dest != 0x7F)
            rx.park = 0;
        rx.seq = 0;
        rx.err = 0;
        rx.bytes = 0;
        rx.at = plat_ms();
        sfm_fxp_begin(&fxp, &stage);
        if (rx.dest != 0x7F)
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
            rx_tables();
        }
        cb.ms = plat_ms();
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
            else if (sfm_needs_input(&stage))
                st = 7;                 /* 7: it plays an audio input, and the FM-1 has none */
        }
        if (st) {
            app_say("NOT LOADED", st == 1 ? "NOT A SURGE PATCH" : st == 7 ? "NEEDS AN INPUT" : "BAD PATCH");
            sx_answer(3, st, 0, 0);
            if (rx.dest != 0x7F)
                rx_unpark();
            return 1;
        }
        if (rx.dest == 0x7F) {          /* the next patch of a bank being sent */
            uint32_t n = cb.on && cb.got < cb.count && !cb_tables(&stage) ? sfm_patch_pack(&stage, pk, sizeof pk) : 0u;
            uint8_t o[4];
            uint32_t off = 8u + 4u * cb.got;
            o[0] = (uint8_t)cb.at, o[1] = (uint8_t)(cb.at >> 8), o[2] = (uint8_t)(cb.at >> 16), o[3] = (uint8_t)(cb.at >> 24);
            if (!n || cb.at + n > CB_ROOM || cb_write(CB_HEAD + cb.at, pk, n) || cb_write(CB_HEAD + off, o, 4)) {
                sx_answer(3, 5, 0, 0);  /* 5: the bank is full, or not begun */
                return 1;
            }
            cb.at += n;
            cb.got++;
            {
                char t[24], *e = t;
                uint32_t v = cb.got, d = 1000;
                while (d > v && d > 1)
                    d /= 10;
                for (; d; d /= 10)
                    *e++ = (char)('0' + v / d % 10);
                *e = 0;
                app_say("BANK: PATCH", t);
            }
            sx_answer(3, 0, (const uint8_t *)stage.name, 31);
            return 1;
        }
        ui.scene = (int)stage.v[G_SCENE_ACTIVE] == 1;
        dbg_load(-1);
        sfm_load(&stage);               /* (its tables in the arena, where the render builds them) */
        rx.park = 0;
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
    case 0x05: {                        /* a bank begins: its count (two 7-bit bytes) */
        uint8_t h[8];
        uint32_t count = n > 5u ? (uint32_t)p[4] | (uint32_t)p[5] << 7 : 0u;
        if (rx.on || !sfm_loaded() || count < 1u || count > BANK_MAX) {
            sx_answer(5, count < 1u || count > BANK_MAX ? 2 : 3, 0, 0);
            return 1;
        }
        cb.on = 1, cb.count = count, cb.got = 0, cb.erased = 0;
        cb.at = 8u + 4u * (count + 1u);
        cb.ms = plat_ms();
        ncbt = 0;
        sfm_park();                     /* silent while it comes: its patches' tables are received into the arena */
        rx.park = 1;
        banks_changed();                /* the built-in bank meanwhile: the sent one's sectors are about to go */
        h[0] = 'S', h[1] = 'F', h[2] = 'B', h[3] = '1';   /* the count at the end: the patches that loaded */
        if (cb_write(CB_HEAD, h, 4)) {
            cb.on = 0;
            sx_answer(5, 6, 0, 0);
            return 1;
        }
        app_say("RECEIVING", "A BANK");
        sx_answer(5, 0, 0, 0);
        return 1;
    }
    case 0x07: {                        /* the bank's end: checked, committed, played */
        uint8_t o[4], r[16];
        uint32_t len, c;
        const uint8_t *b = plat_data(CB_BASE + CB_HEAD);
        if (!cb.on || !cb.got || !b) {
            cb.on = 0;
            sx_answer(7, 4, 0, 0);
            return 1;
        }
        if (ncbt) {                     /* the tables' index, at offset[count] */
            uint8_t e[16];
            uint32_t k, at = (cb.at + 3u) & ~3u;
            e[0] = 'S', e[1] = 'F', e[2] = 'W', e[3] = '1', e[4] = (uint8_t)ncbt, e[5] = (uint8_t)(ncbt >> 8), e[6] = e[7] = 0;
            if (cb_write(CB_HEAD + at, e, 8)) {
                cb.on = 0;
                sx_answer(7, 6, 0, 0);
                return 1;
            }
            cb.at = at;
            for (k = 0; k < ncbt; k++) {
                uint32_t c = cbt[k].crc, f = cbt[k].off;
                e[0] = (uint8_t)c, e[1] = (uint8_t)(c >> 8), e[2] = (uint8_t)(c >> 16), e[3] = (uint8_t)(c >> 24);
                e[4] = (uint8_t)f, e[5] = (uint8_t)(f >> 8), e[6] = (uint8_t)(f >> 16), e[7] = (uint8_t)(f >> 24);
                e[8] = (uint8_t)cbt[k].size, e[9] = (uint8_t)(cbt[k].size >> 8);
                e[10] = (uint8_t)cbt[k].frames, e[11] = (uint8_t)(cbt[k].frames >> 8);
                e[12] = (uint8_t)cbt[k].flags, e[13] = (uint8_t)(cbt[k].flags >> 8), e[14] = e[15] = 0;
                if (cb_write(CB_HEAD + at + 8u + 16u * k, e, 16)) {
                    cb.on = 0;
                    sx_answer(7, 6, 0, 0);
                    return 1;
                }
            }
        }
        o[0] = (uint8_t)cb.at, o[1] = (uint8_t)(cb.at >> 8), o[2] = (uint8_t)(cb.at >> 16), o[3] = (uint8_t)(cb.at >> 24);
        if (ncbt)
            cb.at += 8u + 16u * ncbt;
        if (cb_write(CB_HEAD + 8u + 4u * cb.got, o, 4)) {
            cb.on = 0;
            sx_answer(7, 6, 0, 0);
            return 1;
        }
        o[0] = (uint8_t)cb.got, o[1] = (uint8_t)(cb.got >> 8), o[2] = o[3] = 0;
        if (cb_write(CB_HEAD + 4u, o, 4)) {
            cb.on = 0;
            sx_answer(7, 6, 0, 0);
            return 1;
        }
        len = cb.at;
        c = crc32(b, len);
        r[0] = 'S', r[1] = 'F', r[2] = 'C', r[3] = '1';
        r[4] = (uint8_t)len, r[5] = (uint8_t)(len >> 8), r[6] = (uint8_t)(len >> 16), r[7] = (uint8_t)(len >> 24);
        r[8] = (uint8_t)c, r[9] = (uint8_t)(c >> 8), r[10] = (uint8_t)(c >> 16), r[11] = (uint8_t)(c >> 24);
        r[12] = (uint8_t)~r[0], r[13] = (uint8_t)~r[1], r[14] = (uint8_t)~r[2], r[15] = (uint8_t)~r[3];
        cb.on = 0;
        if (cb_write(0, r, 16)) {
            sx_answer(7, 6, 0, 0);
            return 1;
        }
        banks_changed();
        app_say(bank_sent ? "PATCHES IMPORTED" : "BANK NOT KEPT", bank_sent ? "CATEGORY: IMPORTED" : "IT DID NOT CHECK");
        sx_answer(7, bank_sent ? 0 : 6, 0, 0);
        return 1;
    }
    case 0x08:                          /* the built-in bank again */
        if (rx.on || cb.on) {
            sx_answer(8, 3, 0, 0);
            return 1;
        }
        (void)plat_data_erase(CB_BASE);
        banks_changed();
        app_say("IMPORTED PATCHES", "REMOVED");
        sx_answer(8, 0, 0, 0);
        return 1;
    case 0x09: {                        /* the bank: count (two 7-bit bytes), 1 sent / 0 built-in */
        uint8_t a[3];
        a[0] = (uint8_t)(ex_bank_n() & 0x7F), a[1] = (uint8_t)(ex_bank_n() >> 7), a[2] = (uint8_t)bank_sent;
        sx_answer(9, 0, a, 3);
        return 1;
    }
    case 0x0E: {                        /* a patch's name: which, idx (two 7-bit bytes) */
        int which = n > 4u ? p[4] : 0, idx = n > 6u ? (int)(p[5] | p[6] << 7) : 0;
        uint32_t len, cnt = which ? SFM_USER_N : ex_bank_n();
        const uint8_t *pk = ex_packed(which, idx, &len);
        uint8_t a[4 + 32 + 24];
        uint32_t k = 4, i;
        a[0] = (uint8_t)(cnt & 0x7Fu), a[1] = (uint8_t)(cnt >> 7), a[2] = (uint8_t)(idx & 0x7F), a[3] = (uint8_t)(idx >> 7 & 0x7F);
        if (pk && len >= 8u) {
            const char *nm, *ct;
            packed_names(pk, len, &nm, &ct);
            for (i = 0; nm[i] && i < 31u; i++)
                a[k++] = (uint8_t)nm[i];
            a[k++] = 0;
            for (i = 0; ct[i] && i < 23u; i++)
                a[k++] = (uint8_t)ct[i];
            a[k++] = 0;
        }
        sx_answer(0x0E, (uint32_t)idx < cnt ? 0 : 3, a, k);
        return 1;
    }
    case 0x0F: {                        /* a patch as an .fxp: which, idx; its size (four 7-bit bytes) */
        int which = n > 4u ? p[4] : 0, idx = n > 6u ? (int)(p[5] | p[6] << 7) : 0;
        uint8_t a[4];
        if (ex_begin(which, idx)) {
            sx_answer(0x0F, 3, 0, 0);
            return 1;
        }
        a[0] = (uint8_t)(fxw.total & 0x7Fu), a[1] = (uint8_t)(fxw.total >> 7 & 0x7Fu);
        a[2] = (uint8_t)(fxw.total >> 14 & 0x7Fu), a[3] = (uint8_t)(fxw.total >> 21 & 0x7Fu);
        sx_answer(0x0F, 0, a, 4);
        return 1;
    }
    case 0x10:                          /* its next 512 bytes: k (two 7-bit bytes) */
        ex_chunk(n > 5u ? (uint32_t)(p[4] | p[5] << 7) : 0u);
        return 1;
    case 0x0A: {                        /* the log: from 0 the lines after sequence (two 7-bit bytes), 1 all */
        uint32_t last = n > 6u ? ((uint32_t)p[5] | (uint32_t)p[6] << 7) : 0u, i, sent = 0;
        int all = n > 4u && p[4] == 1u;
        for (i = DLOG_N - 1u; i < DLOG_N && sent < 8u; i--) {   /* the oldest first, 8 at most a question */
            const dlog_t *l = &dlog[(uint16_t)(dlog_seq - i) % DLOG_N];
            uint32_t d = ((uint32_t)l->seq - last) & 0x3FFFu;
            uint8_t a[5 + DLOG_W];
            uint32_t k;
            if (!l->seq || l->seq != (uint16_t)(dlog_seq - i) || (!all && (d == 0u || d > 0x2000u)))
                continue;
            a[0] = (uint8_t)(l->seq & 0x7F), a[1] = (uint8_t)(l->seq >> 7 & 0x7F);
            a[2] = (uint8_t)(l->ds & 0x7F), a[3] = (uint8_t)(l->ds >> 7 & 0x7F), a[4] = (uint8_t)(l->ds >> 14 & 0x7F);
            for (k = 0; k < DLOG_W && l->t[k]; k++)
                a[5 + k] = (uint8_t)l->t[k];
            sx_answer(0x0A, 0, a, 5 + k);
            last = l->seq, all = 0, sent++;
        }
        {                               /* the end: 1 more waits; the newest sequence */
            uint8_t a[2] = {(uint8_t)(dlog_seq & 0x7F), (uint8_t)(dlog_seq >> 7 & 0x7F)};
            sx_answer(0x0A, ((dlog_seq - last) & 0x3FFFu) != 0u && sent == 8u ? 2 : 1, a, 2);
        }
        return 1;
    }
    case 0x0B: {                        /* the live readout; its peaks start again */
        uint32_t tb, all, sh = dbg.shed, lim = sfm_patch.limited, pt = (uint32_t)ui.patch;
        uint8_t a[16];
        sfm_arena_use(&tb, &all);
        a[0] = dbg.c0 > 127u ? 127u : dbg.c0;
        a[1] = dbg.c0_pk > 127u ? 127u : dbg.c0_pk;
        a[2] = dbg.c1_pk > 127u ? 127u : dbg.c1_pk;
        a[3] = (uint8_t)sfm_active();
        a[4] = dbg.v_pk;
        a[5] = (uint8_t)(sh & 0x7F), a[6] = (uint8_t)(sh >> 7 & 0x7F);
        a[7] = (uint8_t)(pt & 0x7F), a[8] = (uint8_t)(pt >> 7 & 0x7F);
        a[9] = (uint8_t)(lim & 0x7F), a[10] = (uint8_t)(lim >> 7 & 0x7F);
        a[11] = (uint8_t)((plat_cpu2_on() ? 1 : 0) | (sfm_parked() ? 2 : 0) | (plat_cpu2_gave_up() & 7) << 2);
        a[12] = (uint8_t)((tb + 1023u) / 1024u);
        a[13] = (uint8_t)(plat_cpu2_stack() / 64u);
        a[14] = (uint8_t)(dlog_seq & 0x7F), a[15] = (uint8_t)(dlog_seq >> 7 & 0x7F);
        dbg.c0_pk = dbg.c1_pk = dbg.v_pk = 0;
        sx_answer(0x0B, 0, a, sizeof a);
        return 1;
    }
    case 0x0D:                          /* USB audio at full level (1) or after MASTER (0): fm1_capture's recordings */
        plat_usb_audio_full(n > 4u && p[4] == 1u);
        sx_answer(0x0D, 0, 0, 0);
        return 1;
    case 0x0C:                          /* a deliberate crash: 0C "CRASH" (the crash history's test) */
        if (n == 9u && p[4] == 'C' && p[5] == 'R' && p[6] == 'A' && p[7] == 'S' && p[8] == 'H') {
            sx_answer(0x0C, 0, 0, 0);
            dbg_test_crash();
        } else
            sx_answer(0x0C, 2, 0, 0);
        return 1;
    case 0x11: case 0x12: case 0x13:
        ed_sysex(p, n);
        return 1;
    default:
        return 0;
    }
}

/* ================================================================ the contract */
static uint8_t arena[SFM_ARENA_BYTES] __attribute__((aligned(8))) PLAT_POOL;   /* comb lines and effects */

/* the bank (built-in or sent) and every patch's category */
static void banks_init(void)
{
    uint32_t i;
    bank_init();
    ncat = 0;
    for (i = 0; i < bank_n; i++) {      /* each factory patch's category */
        const char *nm, *ct;
        uint32_t len;
        const uint8_t *p = bank_patch(i, &len);
        packed_names(p, len, &nm, &ct);
        pcat[i] = cat_id(ct);
    }
}

void app_init(void)
{
    sfm_init(arena, sizeof arena);
    sfm_set_clock(plat_ticks24);        /* the second core's jobs timed, for the CPU readout */
    if (plat_cpu2_set(1) == 0)          /* the second core: half the voices (fm1.toml cpu2; one core after a failure) */
        sfm_set_cpu2(plat_cpu2_run, plat_cpu2_wait);
    plat_stats_enable(1);               /* the debug stats' snapshots, every 5 minutes (fm1.toml debug_stats) */
    dbg.cpu2_was = -1;                  /* (its state logged at the first pass) */
    dlog_put("boot " APP_NAME " " APP_VERSION_STR, 0, 0, 0, 0, 0);
    banks_init();
    ui.want = -1;
}

/* the bank changed (sent, or the built-in again): the browser at its first patch */
static void banks_changed(void)         /* a bank imported (its first patch, IMPORTED) or removed (the first) */
{
    banks_init();
    user_names();
    ui.patch = ib_n ? (int)fb_n : 0;
    ui.cat = ib_n ? CAT_IMP : CAT_ALL;
    view_sync();
    choose(ui.patch);
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t t0 = plat_ticks24(), g = sfm_gen();
    sfm_render(lr, n, (float)master_q12 * (1.0f / 4096.0f) * 8300000.0f);
    dbg.loaded_blk = sfm_gen() != g;
    dbg_cpu(plat_ticks24() - t0, sfm_cpu2_ticks(), sfm_cpu1_wait(), n);
}

void app_loop(void)
{
    sfm_poll();                         /* a patch's wavetables, built while the render waits */
    dbg_poll();
}

void app_panic(void) { sfm_all_off(); }

void app_overload(void)
{
    dbg.over++;
    if (dbg.c0 > dbg.over_pk)
        dbg.over_pk = dbg.c0;
    if (dbg.loaded_blk)                 /* a patch loaded in this block (silent, faded out): no voice to blame */
        return;
    /* a voice let go (a click) only when the load stays high, as FractalScope does (its contract.c): the average over
     * 95 %, or 8 slow blocks running, or one block at 100 % or more (the audio ran dry); 8 blocks at least between two.
     * A block between 90 and 100 % still plays in time. sfm_voice_cap keeps most chords from getting here. */
    if (++ov.run >= 8u || ov.avg > 95u * 256u || dbg.c0 >= 100u) {   /* (100 %: the audio runs dry: at once) */
        if (ov.gap < 8u)
            return;
        ov.run = 0, ov.gap = 0;
        dbg.shed++;
        sfm_shed();
    }
}

void app_ui_init(void)
{
    settings_t s;
    int i;
    for (i = 0; i < NPG; i++)
        ui.sub[i] = ui.row[i] = 0;
    ui.page = PG_PERF;                  /* the Perform page at power-on */
    ui.patch = 0;
    ui.help = ui.ov_e = ui.ov_mac = ui.fav_slot = ui.hold_btn = -1;
    user_names();
    i = plat_store_load(OBJ_SETTINGS, &s, sizeof s);
    ui.fav[0] = ui.fav[1] = 0;
    ui.clip = -1;
    if ((i == (int)sizeof s && s.magic == SET_MAGIC) || (i == SET_SIZE4 && s.magic == SET_MAGIC4) ||
        (i == SET_SIZE3 && s.magic == SET_MAGIC3) ||
        (i == SET_SIZE2 && s.magic == SET_MAGIC2) || (i == SET_SIZE1 && s.magic == SET_MAGIC1)) {
        ui.patch = s.patch;
        ui.oct = s.oct < -3 ? -3 : s.oct > 3 ? 3 : s.oct;
        if (s.magic == SET_MAGIC || s.magic == SET_MAGIC4 || s.magic == SET_MAGIC3)
            ui.fav[0] = s.fav[0], ui.fav[1] = s.fav[1] & ((1u << (SFM_USER_N - 32)) - 1u);
        if (s.magic == SET_MAGIC || s.magic == SET_MAGIC4) {
            for (int k = 0; k < (s.magic == SET_MAGIC ? SEQ_STEPS : 16); k++)
                sfm_nseq.note[k] = (k < 16 ? s.seq_note[k] : s.seq_note2[k - 16]) & 127u,
                sfm_nseq.type[k] = (k < 16 ? s.seq_type[k] : s.seq_type2[k - 16]) % SEQ_NTYPES;
            sfm_nseq.len = (int8_t)(s.seq_len < 1 ? 1 : s.seq_len > SEQ_STEPS ? SEQ_STEPS : s.seq_len);
            sfm_nseq.rate = (int8_t)(s.seq_rate < 0 || s.seq_rate >= ARP_NRATES ? 5 : s.seq_rate);
        }
        if (s.magic != SET_MAGIC1)
            for (int k = 0; k < ARP_N; k++) {
                par_t p = par_arp(k);
                arp_v[k] = f_clamp((float)s.arp[k] * (k == ARP_GATE ? 0.01f : 1.0f), p.lo, p.hi);
            }
    }
    arp_apply();
    {                                   /* the patch journal's newest record wins over the settings' */
        int pt, oc, sc;
        if (pj_scan(&pt, &oc, &sc))
            ui.patch = pt, ui.oct = oc < -3 ? -3 : oc > 3 ? 3 : oc;
    }
    if (ui.patch < 0 || ui.patch >= npatches())
        ui.patch = 0;
    ui.want = ui.patch;
    ui.cat = CAT_ALL;
    view_sync();
    ui.set_dirty_at = 0;
    ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
}

int app_backup_playing(void) { return 0; }
void app_backup_flush(void)
{
    if (ui.pj_at)
        pj_save();
    if (ui.set_dirty_at)
        settings_save();
}
void app_backup_hold(int on) { ui.hold = on; }
void app_backup_restored(void)
{
    user_names();
    if (ui.patch >= npatches())
        ui.patch = 0;
    view_sync();
    ui.dirty_top = ui.dirty_main = ui.dirty_foot = 1;
}

#include "ui.c"
