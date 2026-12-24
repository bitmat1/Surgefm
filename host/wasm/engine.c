/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's engine for the web librarian's previews (web/engine.js): app/dsp as the FM-1 runs it, on one core, with a
 * patch fed as a .fxp. Built to WebAssembly by build.sh; the same calls natively in native.c: test.sh compares the two
 * sample for sample. No imports, no libc: compiler_rt gives memcpy and memset.
 * The web editor (web/editor.html) keeps the patch it edits here too, in an instance of its own: sfm_patch, with the
 * FM-1's own names, ranges, texts, edits (app/par.h, app/edit.h) and pictures (app/pics.h): e_edit and what follows. */
#include "sfm.h"
#include "sfm_dsp.h"
#include "sfm_fxp.h"
#include "sfm_fxw.h"
#include "sfm_aw.h"
#include "fmath.h"
#define PLAT_POOL
#define PLAT_FAR(fn) (fn)
#define MAIN_H 164
#define HEAD_H 18
#include "../../app/par.h"
#include "../../app/edit.h"
#include "../../app/pics.h"
static int wt_count(void) { return 0; }

#ifdef __wasm__
#define EXPORT(n) __attribute__((export_name(#n)))
#else
#define EXPORT(n)
#endif
#define CHUNK 65536u
#define FRAMES 1024u

static uint8_t arena[SFM_ARENA_BYTES] __attribute__((aligned(16)));
static int16_t tables[SFM_WT_RAM / 2];
static sfm_patch_t pa;
static sfm_fxp_t fx;
static uint8_t chunk[CHUNK];
static int32_t lr[2 * FRAMES];
static float out[2][FRAMES];

EXPORT(e_init) void e_init(void)
{
    sfm_init(arena, sizeof arena);
    sfm_voice_cap(SFM_VOICES);          /* (the FM-1 may allow fewer: its CPU) */
    sfm_arp.clock = ARP_AUTO;
}
EXPORT(e_chunk) uint8_t *e_chunk(void) { return chunk; }
EXPORT(e_left) float *e_left(void) { return out[0]; }
EXPORT(e_right) float *e_right(void) { return out[1]; }

/* a patch: begin, feed (e_chunk's first n bytes) as often as needed, end: 0 loading, 1 not a patch, 2 it needs an
 * audio input. The sound playing fades out; notes sent after it wait for the patch (sfm.c "parked") */
EXPORT(e_begin) void e_begin(void)
{
    int i;
    for (i = 0; i < 2000 && (!sfm_loaded() || sfm_parked()); i++)   /* (the last one's still read from pa, tables) */
        sfm_render(lr, 32, 0.0f), sfm_poll();
    sfm_fxp_begin(&fx, &pa);
    sfm_fxp_tables(&fx, tables, sizeof tables / 2u, SFM_WT_MAX0);
}
EXPORT(e_feed) void e_feed(uint32_t n) { sfm_fxp_feed(&fx, chunk, n < CHUNK ? n : CHUNK); }
EXPORT(e_end) int e_end(void)
{
    if (sfm_fxp_end(&fx) != FXP_DONE)
        return 1;
    if (sfm_needs_input(&pa))
        return 2;
    sfm_all_off();
    sfm_load(&pa);
    return 0;
}

/* a MIDI message (status, two data bytes) */
EXPORT(e_midi) void e_midi(int st, int a, int b)
{
    int ch = st & 15;
    a &= 127, b &= 127;
    switch (st >> 4) {
    case 8: sfm_note_off(ch, a, b); break;
    case 9:
        if (b)
            sfm_note_on(ch, a, b);
        else
            sfm_note_off(ch, a, 0);
        break;
    case 11: sfm_cc(ch, a, b); break;
    case 13: sfm_aftertouch(ch, a); break;
    case 14: sfm_pitchbend(ch, a | b << 7); break;
    case 15:
        if (st == 0xF8 || (st >= 0xFA && st <= 0xFC))
            sfm_clock(st == 0xF8 ? 0 : st == 0xFA ? 1 : st == 0xFC ? 2 : 3);
        break;
    default: break;
    }
}
EXPORT(e_off) void e_off(void) { sfm_all_off(); }
EXPORT(e_voices) int e_voices(void) { return sfm_active(); }

/* n frames (a multiple of 32, FRAMES at most) into e_left, e_right */
EXPORT(e_render) void e_render(uint32_t n)
{
    uint32_t i;
    n = n < FRAMES ? n : FRAMES;
    sfm_render(lr, n, 8388607.0f);
    sfm_poll();
    for (i = 0; i < n; i++) {
        out[0][i] = (float)lr[2 * i] * (1.0f / 8388608.0f);
        out[1][i] = (float)lr[2 * i + 1] * (1.0f / 8388608.0f);
    }
}

/* ================================================================ the web editor's patch */
/* the numbers its page is laid out by (web/editor.html K, in this order) */
static const int32_t consts[] = {
    SFM_NP, G_N, S_N, G_FX, FX_N, G_VOLUME, G_SCENE_ACTIVE, G_SCENEMODE, G_SPLITKEY, G_FX_DISABLE, G_POLYLIMIT,
    G_FX_BYPASS, S_OCTAVE, S_PITCH, S_PORTA, S_OSC, O_N, S_POLYMODE, S_FM_SWITCH, S_FM_DEPTH, S_DRIFT, S_NOISECOL,
    S_KTRKROOT, S_VOLUME, S_PAN, S_PAN2, S_SEND1, S_MIX, MX_N, S_LEVEL_PFG, S_PBRANGE_UP, S_PBRANGE_DN, S_VCA_LEVEL,
    S_VCA_VELSENSE, S_FEEDBACK, S_FB_CONFIG, S_F_BALANCE, S_LOWCUT, S_WS_TYPE, S_WS_DRIVE, S_FILT, F_N, S_F2_OFFSET,
    S_F2_LINKRESO, S_ENV, E_N, S_LFO, L_N, MS_CTRL1, MS_AMPEG, MS_FILTEREG, MS_LFO1, MS_SLFO1, MS_N, ED_MOD, ED_SEQ,
    ED_MACRO, PF_EXT, PF_DEACT, PF_TSYNC, PIC_H, O_KEYTRACK, O_RETRIGGER};
static char text[64];
static float info[9];
static int32_t mo[7];
static sfm_fxw_t fxw;
static uint8_t packed[16384];

EXPORT(e_consts) const int32_t *e_consts(void) { return consts; }
/* after e_end: the patch in sfm_patch (the render takes it a block at a time, faded) */
EXPORT(e_settle) int e_settle(void)
{
    int i;
    for (i = 0; i < 2000 && (!sfm_loaded() || sfm_parked()); i++)
        sfm_render(lr, 32, 0.0f), sfm_poll();
    return sfm_loaded();
}
/* parameter id: lowest, highest, format (FM_*), choices, steps?, takes modulation?, value, flags, deform type */
EXPORT(e_info) const float *e_info(int id)
{
    par_t p = par_of(id);
    info[0] = p.lo, info[1] = p.hi, info[2] = p.fmt, info[3] = p.n, info[4] = (float)stepped(&p);
    info[5] = (float)(modable(id, &p) || (id < G_N && !stepped(&p))), info[6] = sfm_patch.v[id];
    info[7] = sfm_patch.fl[id], info[8] = sfm_patch.dt[id];
    return info;
}
/* its start value: Surge's Init Saw's, or for an effect's parameters the type's own (an oscillator's: the page has them) */
EXPORT(e_def) float e_def(int id)
{
    int t = G_FX + (id - G_FX) / FX_N * FX_N, k;
    float v[FX_N], d;
    uint8_t fl[FX_N];
    uint16_t dt[FX_N];
    if (id <= G_FX || id >= G_N || id == t)
        return sfm_patch_defaults()->v[id];
    for (k = 0; k < FX_N; k++)
        v[k] = sfm_patch.v[t + k], fl[k] = sfm_patch.fl[t + k], dt[k] = sfm_patch.dt[t + k];
    if ((int)v[0] == FXT_AIRWIN)
        aw_defaults(t, (int)v[1]);
    else
        fx_defaults(t, (int)v[0]);
    d = sfm_patch.v[id];
    for (k = 0; k < FX_N; k++)
        sfm_patch.v[t + k] = v[k], sfm_patch.fl[t + k] = fl[k], sfm_patch.dt[t + k] = dt[k];
    return d;
}
/* Surge's Init Saw in place of the patch */
EXPORT(e_new) void e_new(void)
{
    e_settle();
    sfm_patch_init(&pa);
    sfm_load(&pa);
    e_settle();
}
EXPORT(e_name) const char *e_name(int id) { return par_of(id).name; }
EXPORT(e_text) const char *e_text(int id, float v)
{
    par_t p = par_of(id);
    text[0] = 0;
    fmt_val(text, &p, v);
    return text;
}
EXPORT(e_hidden) int e_hidden(int id, float v) { return hidden(id, v); }
EXPORT(e_depth) const char *e_depth(int id, float v)
{
    par_t p = par_of(id);
    fmt_depth(text, &p, v);
    return text;
}
EXPORT(e_src) const char *e_src(int s) { src_name(text, s); return text; }
EXPORT(e_dst) const char *e_dst(int id) { dst_name(text, id); return text; }
EXPORT(e_snap) float e_snap(float v) { return ts_value(ts_index(v)); }   /* a tempo-synced value: the note at or below */
/* one edit, as the FM-1 makes it (edit.h) */
EXPORT(e_edit) int e_edit(int id, uint32_t bits, int fl, int dt) { return ed_set(id, bits, fl, dt); }
EXPORT(e_hash) uint32_t e_hash(void) { return ed_hash(); }
/* routing i of nmod: target, source, its output, its scene, muted, the depth's bits; target -1: none there */
EXPORT(e_nmod) int e_nmod(void) { return sfm_patch.nmod; }
EXPORT(e_mod) const int32_t *e_mod(int i)
{
    const sfm_mod_t *m = &sfm_patch.mod[i];
    union { float f; int32_t i; } x;
    x.f = m->depth;
    mo[0] = m->dst < SFM_NP ? m->dst : -1, mo[1] = m->src, mo[2] = m->src_index, mo[3] = m->src_scene;
    mo[4] = m->muted, mo[5] = x.i;
    return mo;
}
EXPORT(e_seq) const sfm_seq_t *e_seq(int sc, int l) { return &sfm_patch.seq[sc & 1][l % 12]; }
EXPORT(e_macro) const float *e_macro(void) { return sfm_patch.macro; }
EXPORT(e_bip) int e_bip(void) { return sfm_patch.macro_bip; }
EXPORT(e_label) const char *e_label(int i) { return sfm_patch.macro_label[i & 7]; }
EXPORT(e_str) char *e_str(int i) { return i == 0 ? sfm_patch.name : i == 1 ? sfm_patch.category : sfm_patch.author; }
EXPORT(e_wt) const int32_t *e_wt(int sc, int o)
{
    const sfm_wt_t *w = &sfm_patch.wt[sc & 1][o % 3];
    mo[0] = (int32_t)w->crc, mo[1] = w->size, mo[2] = w->frames;
    return mo;
}
EXPORT(e_limited) int e_limited(void) { sfm_patch_limits(&sfm_patch); return sfm_patch.limited; }
/* a picture: 0 oscillator i, 1 filter i, 2 envelope i, 3 LFO i of scene sc: 240 rows */
EXPORT(e_pic) const int16_t *e_pic(int kind, int sc, int i)
{
    int x;
    sfm_render(lr, 32, 0.0f);           /* (what the edits touched, built) */
    for (x = 0; x < 240; x++)
        pic[x] = -1;
    if (kind == 0)
        (void)pic_osc(sc, i);
    else if (kind == 1)
        filt_resp(sc, i, pic);
    else if (kind == 2)
        pic_env(sc, i);
    else
        pic_lfo(sc, i);
    return pic;
}
/* the patch as a Surge .fxp: its size (0: it cannot be), then its bytes into e_chunk */
EXPORT(e_fxp) uint32_t e_fxp(void)
{
    uint32_t n = sfm_patch_pack(&sfm_patch, packed, sizeof packed);
    int o;
    if (!n || sfm_fxw_begin(&fxw, packed, n))
        return 0;
    for (o = 0; o < 6; o++) {
        sfm_wt_t *w = &fxw.wt[o / 3][o % 3];
        if (w->crc && !(w->src = sfm_patch.wt[o / 3][o % 3].src))
            w->crc = 0;
    }
    return sfm_fxw_size(&fxw);
}
EXPORT(e_fxp_read) uint32_t e_fxp_read(uint32_t n) { return sfm_fxw_read(&fxw, chunk, n < CHUNK ? n : CHUNK); }
