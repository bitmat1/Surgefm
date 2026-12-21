/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's engine core (sfm.h): Surge XT's voice (src/common/dsp/SurgeVoice.cpp: pitch, the oscillator mixer, ring
 * modulation, noise, routes, levels, pan), its filter block (QuadFilterChain.cpp: the eight configurations, one voice
 * at a time instead of four in SIMD), its modulation routing (SurgeSynthesizer / SurgeVoice: scene-level sources into
 * the scene's values, voice-level sources into each voice's copy), its play modes and portamento, and its scene low
 * cut, at Surge's 32-sample block. Surge XT is Copyright 2018-2024 its authors (and 2004-2018 Claes Johanson, Vember
 * Audio), GPL-3.0-or-later. */
#include "sfm.h"
#include "sfm_dsp.h"
#include "sfm_tw_voice.h"

sfm_patch_t sfm_patch;

/* ================================================================ the main loop's side */
#define RING 128u
static volatile uint32_t ring[RING];
static volatile uint32_t ring_w, ring_r;
enum { EV_ON = 1, EV_OFF, EV_ALL, EV_PB, EV_CC, EV_AT, EV_SHED, EV_CLOCK };

static const sfm_patch_t *volatile load_req;
static volatile int touched;

static void push(uint32_t e)
{
    uint32_t w = ring_w;
    if (w - ring_r >= RING)
        return;
    ring[w & (RING - 1u)] = e;
    ring_w = w + 1u;
}
static uint32_t mkev(int type, int ch, int a, int b)
{
    return (uint32_t)type | (uint32_t)(ch & 15) << 8 | (uint32_t)(a & 0xFF) << 16 | (uint32_t)(b & 0xFF) << 24;
}
void sfm_note_on(int ch, int note, int vel) { push(mkev(vel > 0 ? EV_ON : EV_OFF, ch, note & 127, vel & 127)); }
void sfm_note_off(int ch, int note, int vel) { push(mkev(EV_OFF, ch, note & 127, vel & 127)); }
void sfm_all_off(void) { push(EV_ALL); }
void sfm_shed(void) { push(EV_SHED); }
void sfm_pitchbend(int ch, int v14) { push(mkev(EV_PB, ch, v14 & 127, (v14 >> 7) & 127)); }
void sfm_cc(int ch, int cc, int v) { push(mkev(EV_CC, ch, cc & 127, v & 127)); }
void sfm_aftertouch(int ch, int v) { push(mkev(EV_AT, ch, v & 127, 0)); }
void sfm_clock(int what) { push(mkev(EV_CLOCK, 0, what & 3, 0)); }
void sfm_macro(int i, float v)
{
    if (i >= 0 && i < 8)
        sfm_patch.macro[i] = f_clamp(v, sfm_patch.macro_bip >> i & 1 ? -1.0f : 0.0f, 1.0f);
}
void sfm_load(const sfm_patch_t *p) { load_req = p; }
int sfm_loaded(void) { return load_req == 0; }
void sfm_touch(void) { touched = 1; }
/* Edits and loads count here (sfm_edited, prepare): a voice copies the scene's values whole only when it changed, else
 * only the modulated ones (voice_dsp). The value is written first, then counted; the scene reads the count before it
 * copies its values, so a voice never keeps a value older than the count it saw. */
static volatile uint32_t par_gen = 1u;
void sfm_edited(void) { par_gen++; }

/* ================================================================ state */
typedef struct {
    uint16_t local;                     /* the target inside the scene (or a global's number) */
    uint8_t src, idx;
    float depth;
} route_t;

typedef struct {
    float lc[S_N];                      /* the scene's values with scene-level modulation (Surge's scenedata) */
    sfm_lfo_t lfo[6];                   /* the scene LFOs */
    int lfo_on;                         /* attacked once a note came */
    int voices;                         /* gated voices */
    int held[16], nheld;                /* mono modes: the keys held, latest last */
    int last_key;                       /* portamento's start for the next note */
    float ksrc[3];                      /* the lowest, highest and latest key held (key_src), kept once none is */
    int alt;                            /* the alternate sources' flip */
    float hp[4][2][2];                  /* low cut: up to four biquad stages, L/R, two states */
    float out[2][BLK];
    route_t vr[SFM_NMOD], sr[SFM_NMOD]; /* voice-level and scene-level routings into this scene */
    int nvr, nsr;
    uint8_t vlfo_used, slfo_used;
    uint32_t gen;                       /* par_gen when this block's lc was copied (the voices copy theirs again on a change) */
} scene_t;

typedef struct {
    int on, gate, sustained, sc, key, ch;
    uint32_t age;
    float vel, relvel, pkey, porta_from, porta_ph, keytrack;
    float rnd_bi, rnd_uni, alt_bi, alt_uni;
    uint32_t lgen;                      /* the scene's gen when lc was copied whole */
    float lc[S_N];
    sfm_env_t env[2];
    sfm_lfo_t lfo[6];
    sfm_osc_t osc[3];
    sfm_filt_t f[4];                    /* filter 1 L, filter 2 L, filter 1 R, filter 2 R (Surge's FU[0], [1], [2], [3]) */
    float wslpf, fbline[2];
    float gain, mix1, mix2, drive, fb, outL, outR, out2L, out2R, lev[7];
    float noise1, noise2;
    int fresh;                          /* first block: no ramps (but the gain, which rises from 0, as Surge's) */
    /* A voice taken for another note while it sounds (stolen, or a mono retrigger) fades out over FADE_BLKS blocks
     * first, then plays the note waiting (Surge lets the old one go over 11 ms beside the new: uber_release). */
    int steal;                          /* blocks of fade left, 0 none */
    int pend_key, pend_sc, pend_ch, pend_vel, pend_off, pend_sus;   /* the note waiting (pend_key -1: none, a shed) */
    int pend_held;                      /* its scene had a note held when it came */
    float pend_from;
    /* A filter type changed while the voice sounds (an edit): the voice fades out on the old filters, takes the new
     * ones from silence and fades back in (each filter's state means something else in another type: a cut would click) */
    int ft[2], fs[2], nt[2], ns[2];     /* the types and subtypes playing (ft[0] -1: take them at the next block); next */
    int xf;                             /* blocks of fade-out left (> 0) or of fade-in (< 0), 0 none */
} voice_t;
#define FADE_BLKS 4                     /* 2.9 ms */
#define XF_BLKS 2                       /* 1.5 ms each way */

static scene_t scn[2];
static voice_t vo[SFM_VOICES];
static uint32_t age_now;
static route_t groute[SFM_NMOD];
static int ngroute;
static float g_pb, g_mw, g_at, g_breath, g_expr;
static int g_sustain;
static float peak;

/* ================================================================ preparing a patch */
static int voice_source(int s)
{
    return s == MS_VELOCITY || s == MS_KEYTRACK || s == MS_POLYAT || s == MS_AMPEG || s == MS_FILTEREG ||
           (s >= MS_LFO1 && s < MS_LFO1 + 6) || s == MS_TIMBRE || s == MS_RELVEL || s == MS_RANDOM_BI ||
           s == MS_RANDOM_UNI || s == MS_ALT_BI || s == MS_ALT_UNI;
}

static void alias_build(void);

SFM_COLD static void prepare(void)
{
    const sfm_patch_t *p = &sfm_patch;
    int i, sc;
    par_gen++;                          /* (new routes: every voice copies its values again) */
    alias_build();
    for (sc = 0; sc < 2; sc++) {
        scn[sc].nvr = scn[sc].nsr = 0;
        scn[sc].vlfo_used = scn[sc].slfo_used = 0;
    }
    ngroute = 0;
    fx_mod_clear();
    for (i = 0; i < p->nmod && i < SFM_NMOD; i++) {
        const sfm_mod_t *m = &p->mod[i];
        route_t r;
        if (m->muted || m->dst >= SFM_NP)
            continue;
        r.src = m->src;
        r.idx = m->src_index;
        r.depth = m->depth;
        if (m->dst < G_N) {             /* a global: the volume, the effects' returns and parameters */
            if (voice_source(m->src) || (m->dst != G_VOLUME && !fx_mod_target(m->dst)))
                continue;
            r.local = m->dst;
            r.idx = (uint8_t)((m->src_scene & 1) << 4 | (r.idx & 15));
            groute[ngroute++] = r;
            if (m->src >= MS_SLFO1 && m->src < MS_SLFO1 + 6)
                scn[m->src_scene & 1].slfo_used |= (uint8_t)(1u << (m->src - MS_SLFO1));
            continue;
        }
        sc = m->dst >= SC_B;
        r.local = (uint16_t)(m->dst - SFM_SC(sc));
        if (voice_source(m->src)) {
            scn[sc].vr[scn[sc].nvr++] = r;
            if (m->src >= MS_LFO1 && m->src < MS_LFO1 + 6)
                scn[sc].vlfo_used |= (uint8_t)(1u << (m->src - MS_LFO1));
        } else {
            scn[sc].sr[scn[sc].nsr++] = r;
            if (m->src >= MS_SLFO1 && m->src < MS_SLFO1 + 6)
                scn[sc].slfo_used |= (uint8_t)(1u << (m->src - MS_SLFO1));
        }
    }
    for (sc = 0; sc < 2; sc++)          /* LFO 1 runs with no route too: its steps retrigger the envelopes */
        if ((int)p->v[SFM_SC(sc) + S_LFO + L_SHAPE] == LT_STEPSEQ && (p->seq[sc][0].trigmask || p->seq[sc][0].trigmask_hi))
            scn[sc].vlfo_used |= 1u;
    fx_mod_begin();
}

static void voice_kill(voice_t *v)
{
    if (v->on && v->gate && scn[v->sc].voices > 0)
        scn[v->sc].voices--;
    v->on = v->gate = v->sustained = 0;
    v->steal = 0;
}

/* fade v out, then play key (-1: nothing): it is no longer held meanwhile, and is the newest voice */
static void voice_fade(voice_t *v, int sc, int key, int ch, int vel, float from)
{
    if (!v->steal || v->pend_sc != sc)
        v->pend_held = scn[sc].voices > 0;
    if (!v->steal) {
        if (v->gate && scn[v->sc].voices > 0)
            scn[v->sc].voices--;
        v->gate = v->sustained = 0;
        v->steal = FADE_BLKS;
    }
    v->age = age_now++;
    v->pend_key = key, v->pend_sc = sc, v->pend_ch = ch, v->pend_vel = vel, v->pend_from = from;
    v->pend_off = v->pend_sus = 0;
}

static void all_off(void)
{
    uint32_t i;
    for (i = 0; i < SFM_VOICES; i++)
        voice_kill(&vo[i]);
    scn[0].voices = scn[1].voices = 0;
    scn[0].nheld = scn[1].nheld = 0;
    scn[0].lfo_on = scn[1].lfo_on = 0;
    {                                   /* the low cuts' states: a new patch starts from silence */
        int sc, st, ch;
        for (sc = 0; sc < 2; sc++)
            for (st = 0; st < 4; st++)
                for (ch = 0; ch < 2; ch++)
                    scn[sc].hp[st][ch][0] = scn[sc].hp[st][ch][1] = 0.0f;
    }
}

static int comb_on;                     /* the arena holds the comb filters' lines */
static void *str_mem[SFM_VOICES][3];    /* each voice's String oscillators' strings or Twist oscillators' Plaits voices,
                                           in the arena (arena_layout): either, as the voice's scene's type says */
static int str_on;                      /* the oscillators given them (String a bit each, Twist 3 bits up) and how many
                                           voices: on << 4 | n */

/* voice vi's oscillator i's arena state, if its scene plays that type there */
F_AI void *osc_mem(ptrdiff_t vi, int i, int type)
{
    return (int)sfm_patch.v[SFM_SC(vo[vi].sc) + S_OSC + i * O_N + O_TYPE] == type ? str_mem[vi][i] : 0;
}

/* ---------------------------------------------------------------- wavetables
 * The tables a patch plays are built at the arena's start (sfm_poll, on the main loop: copied from flash and their
 * mipmaps made) while the render is parked: faded out, every voice off, the effects given nothing, so that nothing
 * in the render touches the arena. The effects have what is left. A SysEx transfer parks it too (sfm_park), to
 * receive a patch's tables into the arena. */
static sfm_wtr_t wtr[2][3];             /* what the render plays */
static sfm_wtr_t wtb[2][3] SFM_POOL;    /* what sfm_poll built, for the load */
static uint8_t alias_tab[2][3][256] SFM_POOL;   /* each Alias oscillator's additive wave (alias_build) */

/* the Alias oscillator's additive wave from its partials (AliasOscillator.cpp aow_additive; Surge rebuilds it every
 * 20 blocks, but its partials change only with the patch) */
const uint8_t *sfm_alias_tab(int sc, int o) { return alias_tab[sc & 1][o % 3]; }

static void alias_build(void)
{
    int sc, o, s, h;
    for (sc = 0; sc < 2; sc++)
        for (o = 0; o < 3; o++) {
            const int8_t *a = sfm_patch.alias_amp[sc][o];
            for (s = 0; s < 256; s++) {
                int sample = 0;
                for (h = 0; h < 16; h++)
                    sample += (int16_t)(((int16_t)osc_alias_sine(s * (h + 1) & 0xFF) - 0x7F) * a[h]) >> 8;
                sample = sample > 0x7F ? 0x7F : sample < -0x7F ? -0x7F : sample;
                alias_tab[sc][o][s] = (uint8_t)(sample + 0x7F);
            }
        }
}
static uint8_t *ar_mem;
static uint32_t ar_bytes, wt_bytes;
static volatile int park_req, parked, wt_ready;
static volatile uint32_t ld_gen;        /* counts the loads and parks: the main loop's copies of the patch check it */
static int ld_park;                     /* the fade out ends in a park, not a load */

static int wt_want(const sfm_patch_t *p)
{
    int sc, o;
    for (sc = 0; sc < 2; sc++)
        for (o = 0; o < 3; o++)
            if (p->wt[sc][o].crc && p->wt[sc][o].src)
                return 1;
    return 0;
}

void sfm_park(void) { park_req = 1; }
const sfm_wtr_t *sfm_wt(int sc, int o) { return &wtr[sc & 1][o % 3]; }
int sfm_parked(void) { return parked; }
uint32_t sfm_gen(void) { return ld_gen; }
void *sfm_arena(uint32_t *bytes)
{
    *bytes = ar_bytes;
    return parked ? ar_mem : 0;
}

void sfm_poll(void)
{
    const sfm_patch_t *p = load_req;
    uint32_t at = 0, i;
    int sc, o, a, b;
    if (!parked || !p || wt_ready || !wt_want(p))
        return;
    for (sc = 0; sc < 2; sc++)
        for (o = 0; o < 3; o++) {
            const sfm_wt_t *w = &p->wt[sc][o];
            sfm_wtr_t *r = &wtb[sc][o];
            uint32_t words, n;
            int16_t *d;
            r->t = 0;
            if (!w->crc || !w->src)
                continue;
            for (a = 0; a <= sc && !r->t; a++)   /* the same table as another oscillator's: shared */
                for (b = 0; b < (a < sc ? 3 : o) && !r->t; b++)
                    if (wtb[a][b].t && p->wt[a][b].crc == w->crc)
                        *r = wtb[a][b];
            if (r->t)
                continue;
            words = sfm_wt_words(w->size, w->frames);
            if ((at + words) * 2u > SFM_WT_RAM || (at + words) * 2u > ar_bytes)
                continue;               /* (left out: a saw stands in) */
            d = (int16_t *)(void *)ar_mem + at;
            n = (uint32_t)w->size * w->frames;
            if (w->src != d)            /* (a table received into the arena is there already, or further on) */
                for (i = 0; i < n; i++)
                    d[i] = w->src[i];
            sfm_wt_mips(d, w->size, w->frames, w->flags);
            r->t = d, r->size = w->size, r->frames = w->frames, r->flags = w->flags;
            r->levels = sfm_wt_levels(w->size);
            at += (words + 3u) & ~3u;
        }
    wt_bytes = at * 2u;
    wt_ready = 1;
}

/* The effects run a block behind, beside the voices (on the second core when there is one: phase 6's option A): each
 * block they take the scenes' sound of the block before (fx_in) into fxo, and the output is that block's; with no
 * effect, the scenes' sum of the block before (dry). So the sound comes out one block (0.7 ms) later, effects or none. */
static float fx_in[2][2][BLK], fxo[2][BLK], dry[2][BLK];
static volatile int fx_pend;            /* fx_in waits for the effects (else dry is the next output) */
static volatile int job_fx;             /* this block's job runs the effects too */
static volatile uint32_t c1_wait;       /* the first core's waits for the second since sfm_cpu1_wait read them */

static void pipe_clear(void)            /* nothing waiting (a load, a park: the block before is not heard) */
{
    uint32_t k;
    fx_pend = 0;
    for (k = 0; k < (uint32_t)BLK; k++)
        dry[0][k] = dry[1][k] = 0.0f;
}

static void park_now(void)              /* the render lets go of the arena */
{
    uint32_t i, k;
    all_off();
    fx_arena(0, 0);
    comb_on = 0;
    str_on = 0;
    for (i = 0; i < SFM_VOICES; i++) {
        for (k = 0; k < 4u; k++)
            vo[i].f[k].db = 0;
        for (k = 0; k < 3u; k++)
            str_mem[i][k] = 0;
    }
    for (i = 0; i < 6u; i++)
        wtr[i / 3u][i % 3u].t = 0;
    parked = 1;
    pipe_clear();
    ld_gen++;
}

/* the arena again when the effects, the comb filters or the String oscillators change (fx_layout): the voices' strings
 * first (as many voices' as fit), the comb lines if they fit beside them, the effects after */
SFM_COLD static void arena_layout(int force)
{
    int sc, f, want = 0, smask = 0, nv = 0, sw;
    void *mem = 0;
    uint32_t i, k, cb, sb, osz[3], oof[3], room = ar_bytes - wt_bytes;
    for (sc = 0; sc < 2; sc++) {
        for (f = 0; f < 2; f++) {
            int t = filt_played_type((int)sfm_patch.v[SFM_SC(sc) + S_FILT + f * F_N + F_TYPE]);
            want |= t == FT_COMB_POS || t == FT_COMB_NEG;
        }
        for (f = 0; f < 3; f++) {
            int t = (int)sfm_patch.v[SFM_SC(sc) + S_OSC + f * O_N + O_TYPE];
            if (t == OT_STRING)
                smask |= 1 << f;
            else if (t == OT_TWIST)
                smask |= 8 << f;
        }
    }
    for (f = 0, sb = 0; f < 3; f++) {   /* each oscillator's part of a voice's: the larger of the two scenes' */
        osz[f] = smask >> f & 8 ? (uint32_t)sizeof(tw_state_t) : smask >> f & 1 ? (uint32_t)sizeof(sfm_str_t) : 0u;
        osz[f] = (osz[f] + 7u) & ~7u;
        oof[f] = sb, sb += osz[f];
    }
    cb = want ? (uint32_t)SFM_COMB_FLOATS * 4u : 0u;
    if (sb) {
        nv = (int)(room / sb);
        nv = nv > (int)SFM_VOICES ? (int)SFM_VOICES : nv;
        if (cb && cb + (uint32_t)nv * sb > room) {   /* the comb lines: beside 4 voices' strings at least, or none */
            while (nv > 4 && cb + (uint32_t)nv * sb > room)
                nv--;
            if (cb + (uint32_t)nv * sb > room)
                cb = 0;
        }
    }
    sw = smask << 4 | nv;
    if (want != comb_on || sw != str_on)
        force = 1;
    if (!fx_layout(force, cb + (uint32_t)nv * sb, &mem))
        return;
    comb_on = cb && mem;
    str_on = mem ? sw : 0;
    for (i = 0; i < SFM_VOICES; i++) {
        for (k = 0; k < 4u; k++) {      /* (after the strings, which so stay where they are when the comb comes or goes) */
            vo[i].f[k].db = comb_on ? (float *)(void *)((uint8_t *)mem + (uint32_t)nv * sb) + (i * 4u + k) * (COMB_N + 16u) : 0;
            filt_reset(&vo[i].f[k]);
        }
        for (k = 0; k < 3u; k++) {
            void *was = str_mem[i][k];
            int t = (int)sfm_patch.v[SFM_SC(vo[i].sc) + S_OSC + k * O_N + O_TYPE];
            str_mem[i][k] = mem && (int)i < nv && osz[k] ? (void *)((uint8_t *)mem + i * sb + oof[k]) : 0;
            if (str_mem[i][k] && str_mem[i][k] != was) {   /* (strings that moved start again) */
                if (t == OT_STRING)
                    ((sfm_str_t *)str_mem[i][k])->fresh = 2;
                else if (t == OT_TWIST)
                    ((tw_state_t *)str_mem[i][k])->fresh = 2;
            }
        }
    }
}

SFM_COLD void sfm_init(void *arena, uint32_t bytes)
{
    uint32_t i;
    ws_init();
    ar_mem = (uint8_t *)arena, ar_bytes = arena ? bytes : 0u, wt_bytes = 0;
    park_req = parked = wt_ready = ld_park = 0;
    for (i = 0; i < 6u; i++)
        wtr[i / 3u][i % 3u].t = 0;
    fx_arena(arena, bytes);
    comb_on = 0;
    sfm_patch_init(&sfm_patch);
    for (i = 0; i < SFM_VOICES; i++) {
        uint32_t k;
        for (k = 0; k < 4u; k++) {
            vo[i].f[k].db = 0;
            filt_reset(&vo[i].f[k]);
        }
        vo[i].on = 0;
    }
    ring_w = ring_r = 0;
    load_req = 0;
    g_pb = g_mw = g_at = g_breath = 0.0f;
    g_expr = 1.0f;
    g_sustain = 0;
    scn[0].last_key = scn[1].last_key = -1;
    all_off();
    prepare();
}

/* ================================================================ notes */
static const float *sv(int sc) { return sfm_patch.v + SFM_SC(sc); }
static float scene_src(int sc, int src, int idx);
SFM_HOT static float voice_src(const voice_t *v, int src, int idx);

/* the scene's values: the patch's, with the scene's modulation */
static void scene_values(int sc)
{
    scene_t *s = &scn[sc];
    const float *base = sv(sc);
    int i;
    s->gen = par_gen;                   /* (before the copy: see par_gen) */
    for (i = 0; i < S_N; i++)
        s->lc[i] = base[i];
    for (i = 0; i < s->nsr; i++)
        s->lc[s->sr[i].local] += s->sr[i].depth * scene_src(sc, s->sr[i].src, s->sr[i].idx);
}

/* a note's scene LFOs (playVoice): with none of the scene's notes held they start again; a free-running one's wave goes
 * on, its envelope alone starts again */
static void scene_lfos(int sc, int held)
{
    const uint8_t *fl = sfm_patch.fl + SFM_SC(sc) + S_LFO;
    const uint16_t *dt = sfm_patch.dt + SFM_SC(sc) + S_LFO;
    scene_t *s = &scn[sc];
    int i;
    if (s->lfo_on && held)
        return;
    for (i = 6; i < 12; i++) {
        const float *l = s->lc + S_LFO + i * L_N;
        if (s->lfo_on && (int)l[L_TRIG] == LM_FREERUN)
            lfo_env_attack(&s->lfo[i - 6], l);
        else
            lfo_attack(&s->lfo[i - 6], l, fl + i * L_N, dt + i * L_N, &sfm_patch.seq[sc][i]);
    }
    s->lfo_on = 1;
}

/* the random and alternate sources, drawn for each note */
static void voice_draw(voice_t *v, scene_t *s)
{
    v->rnd_uni = rand01();
    v->rnd_bi = rand11();
    s->alt = !s->alt;
    v->alt_bi = s->alt ? 1.0f : -1.0f;
    v->alt_uni = s->alt ? 1.0f : 0.0f;
}

/* held: the scene had a note held before this one */
SFM_COLD static void voice_begin(voice_t *v, int sc, int key, int ch, int vel, float from_key, int held)
{
    const uint8_t *fl = sfm_patch.fl + SFM_SC(sc);
    const uint16_t *dt = sfm_patch.dt + SFM_SC(sc);
    scene_t *s = &scn[sc];
    int i;
    if (!s->lfo_on)                     /* the scene's first note: its values are the last patch's yet */
        scene_values(sc);
    scene_lfos(sc, held);
    if (!v->on || !v->gate)
        s->voices++;
    v->on = 1;
    v->gate = 1;
    v->sustained = 0;
    v->sc = sc;
    v->key = key;
    v->ch = ch;
    v->age = age_now++;
    v->vel = (float)vel * (1.0f / 127.0f);
    v->relvel = 0.0f;
    v->pkey = from_key;
    v->porta_from = from_key;
    v->porta_ph = from_key == (float)key ? 1.0f : 0.0f;
    voice_draw(v, s);
    for (i = 0; i < S_N; i++)
        v->lc[i] = s->lc[i];
    v->lgen = s->gen;
    /* what the envelopes and LFOs start from: the note's modulation, but its LFOs' (none yet) and keytrack's (0 yet:
     * SurgeVoice's constructor) */
    v->keytrack = 0.0f;
    v->env[0].output = v->env[1].output = 0.0f;
    for (i = 0; i < s->nvr; i++)
        if (s->vr[i].src < MS_LFO1 || s->vr[i].src >= MS_LFO1 + 6)
            v->lc[s->vr[i].local] += s->vr[i].depth * SFM_FAR(voice_src)(v, s->vr[i].src, s->vr[i].idx);
    v->keytrack = (from_key + g_pb * sv(sc)[g_pb > 0.0f ? S_PBRANGE_UP : S_PBRANGE_DN] +
                   ext(v->lc[S_PITCH], fl[S_PITCH] & PF_EXT, 12.0f) + 12.0f * (float)(int)v->lc[S_OCTAVE] -
                   sv(sc)[S_KTRKROOT]) * (1.0f / 12.0f);
    env_attack(&v->env[0], v->lc + S_ENV);
    env_attack(&v->env[1], v->lc + S_ENV + E_N);
    for (i = 0; i < 6; i++)
        lfo_attack(&v->lfo[i], v->lc + S_LFO + i * L_N, fl + S_LFO + i * L_N, dt + S_LFO + i * L_N,
                   &sfm_patch.seq[sc][i]);
    for (i = 0; i < 3; i++) {
        sfm_oscp_t q;
        q.p = v->lc + S_OSC + i * O_N;
        q.fl = fl + S_OSC + i * O_N;
        q.dt = dt + S_OSC + i * O_N;
        q.wt = &wtr[sc][i];
        q.atab = alias_tab[sc][i];
        q.mem[0] = (const uint8_t *)v->lc, q.mem[1] = (const uint8_t *)sfm_patch.seq[sc];
        q.mem[2] = (const uint8_t *)&sfm_patch;
        q.str = osc_mem(v - vo, i, OT_STRING), q.tw = osc_mem(v - vo, i, OT_TWIST);
        q.gate = v->gate;
        osc_start(&v->osc[i], q, (float)key);
    }
    for (i = 0; i < 4; i++)
        filt_reset(&v->f[i]);
    v->wslpf = v->fbline[0] = v->fbline[1] = 0.0f;
    v->noise1 = v->noise2 = 0.0f;
    v->gain = 0.0f;
    v->steal = 0;
    v->fresh = 1;
    v->ft[0] = -1;
    v->xf = 0;
}

/* Surge's ONE_VOICE_PER_KEY (reclaimVoiceFor): a key played again takes its own voice, still sounding or releasing,
 * back: its envelopes attack again from where they are, its key-triggered LFOs restart (the others' envelopes alone),
 * its velocity is the new one. A mono mode's voice too, for another key, when the patch's envelopes go on from the
 * latest (monoVoiceEnvelopeMode RESTART_FROM_LATEST).
 * SurgeFM's default (sfm_piano), where Surge's is a new voice each time: the FM-1 has few voices to spare. */
static volatile int piano = 1;
void sfm_piano(int on) { piano = on != 0; }

static void voice_reclaim(voice_t *v, int key, int ch, int vel, float from_key)
{
    const uint8_t *fl = sfm_patch.fl + SFM_SC(v->sc);
    const uint16_t *dt = sfm_patch.dt + SFM_SC(v->sc);
    int i;
    scene_lfos(v->sc, scn[v->sc].voices > 0);
    if (!v->gate)
        scn[v->sc].voices++;
    v->gate = 1;
    v->sustained = 0;
    if (key != v->key) {
        v->key = key;
        v->pkey = v->porta_from = from_key;
        v->porta_ph = from_key == (float)key ? 1.0f : 0.0f;
    }
    v->ch = ch;
    v->age = age_now++;
    voice_draw(v, &scn[v->sc]);
    v->vel = (float)vel * (1.0f / 127.0f);
    v->relvel = 0.0f;
    env_attack_from(&v->env[0], v->lc + S_ENV, v->env[0].output);
    env_attack_from(&v->env[1], v->lc + S_ENV + E_N, v->env[1].output);
    for (i = 0; i < 6; i++)
        if ((int)v->lc[S_LFO + i * L_N + L_TRIG] == LM_KEYTRIGGER)
            lfo_attack(&v->lfo[i], v->lc + S_LFO + i * L_N, fl + S_LFO + i * L_N, dt + S_LFO + i * L_N,
                       &sfm_patch.seq[v->sc][i]);
        else
            lfo_env_attack(&v->lfo[i], v->lc + S_LFO + i * L_N);
}

/* a note into v: at once if v is silent, else after v fades */
static void voice_start(voice_t *v, int sc, int key, int ch, int vel, float from_key)
{
    if (v->on)
        voice_fade(v, sc, key, ch, vel, from_key);
    else
        voice_begin(v, sc, key, ch, vel, from_key, scn[sc].voices > 0);
}

/* a mono mode's new attack: in its voice, sounding on, or after a fade when the patch's envelopes start from zero */
SFM_COLD static void mono_start(voice_t *v, int sc, int key, int ch, int vel, float from_key)
{
    if (v->on && !v->steal && v->sc == sc && sfm_patch.mono_env[sc] == 1)
        voice_reclaim(v, key, ch, vel, from_key);
    else
        voice_start(v, sc, key, ch, vel, from_key);
}

/* the mono modes' key when one is let go (monoVoicePriorityMode): 0 the highest held, 1 the latest, 2 the highest, 3 the
 * lowest */
SFM_COLD static int mono_next(const scene_t *s, int prio)
{
    int i, k = s->held[s->nheld - 1];
    for (i = 0; prio != 1 && i < s->nheld; i++)
        if (prio == 3 ? s->held[i] < k : s->held[i] > k)
            k = s->held[i];
    return k;
}

static void voice_release(voice_t *v)
{
    int i;
    const uint8_t *fl = sfm_patch.fl + SFM_SC(v->sc);
    if (!v->gate)
        return;
    v->gate = 0;
    v->sustained = 0;
    if (scn[v->sc].voices > 0)
        scn[v->sc].voices--;
    env_release(&v->env[0]);
    env_release(&v->env[1]);
    for (i = 0; i < 6; i++)
        lfo_release(&v->lfo[i], v->lc + S_LFO + i * L_N, fl + S_LFO + i * L_N);
    if (scn[v->sc].voices == 0)
        for (i = 0; i < 6; i++)
            lfo_release(&scn[v->sc].lfo[i], scn[v->sc].lc + S_LFO + (6 + i) * L_N, fl + S_LFO + (6 + i) * L_N);
}

static volatile int voice_cap = SFM_VOICES;   /* sfm_voice_cap: the voices the CPU allows (the app measures it) */
void sfm_voice_cap(int n) { voice_cap = n < 1 ? 1 : n > (int)SFM_VOICES ? (int)SFM_VOICES : n; }

static int poly_limit(void)
{
    int n = (int)sfm_patch.v[G_POLYLIMIT];
    if (n > voice_cap)
        n = voice_cap;
    return n < 1 ? 1 : n > (int)SFM_VOICES ? (int)SFM_VOICES : n;
}

static voice_t *voice_find(void)
{
    uint32_t i, best = 0, best_age = 0;
    int on = 0;
    for (i = 0; i < SFM_VOICES; i++)
        on += vo[i].on;
    if (on < poly_limit())
        for (i = 0; i < SFM_VOICES; i++)
            if (!vo[i].on)
                return &vo[i];
    for (i = 0; i < SFM_VOICES; i++) {  /* steal: the oldest released one, else the oldest */
        uint32_t a;
        if (!vo[i].on)
            continue;
        a = ((age_now - vo[i].age) & 0x3FFFFFFFu) + (vo[i].gate || vo[i].steal ? 0u : 0x40000000u);
        if (a >= best_age)
            best_age = a, best = i;
    }
    return &vo[best];                   /* (voice_start fades it first) */
}

static int no_porta(int sc) { return sv(sc)[S_PORTA] <= -7.99f; }

static float porta_start(int sc, int key)
{
    if (no_porta(sc) || scn[sc].last_key < 0)
        return (float)key;
    return (float)scn[sc].last_key;
}

static void glide_to(voice_t *v, int key)
{
    v->porta_from = v->pkey;
    v->porta_ph = no_porta(v->sc) ? 1.0f : 0.0f;
    v->key = key;
    if (v->porta_ph >= 1.0f)
        v->pkey = (float)key;
}

static void scene_note_on(int sc, int key, int ch, int vel)
{
    scene_t *s = &scn[sc];
    int mode = (int)sv(sc)[S_POLYMODE];
    uint32_t i;
    if (mode == PM_POLY) {
        for (i = 0; piano && i < SFM_VOICES; i++)
            if (vo[i].on && !vo[i].steal && vo[i].sc == sc && vo[i].key == key && vo[i].ch == ch) {
                voice_reclaim(&vo[i], key, ch, vel, vo[i].pkey);
                s->last_key = key;
                return;
            }
        voice_start(voice_find(), sc, key, ch, vel, porta_start(sc, key));
    } else {
        voice_t *v = 0;                 /* the mono modes; Latch (Surge's "Latch (Monophonic)"): each note a new attack,
                                         * held after its key is let go until the next */
        int latch = mode == PM_LATCH, legato = !latch && s->nheld > 0, st = mode == PM_MONO_ST || mode == PM_MONO_ST_FP;
        int fp = mode == PM_MONO_FP || mode == PM_MONO_ST_FP, prio = sfm_patch.mono_prio[sc], under = 0, k;
        for (k = 0; k < s->nheld; k++)  /* (always the highest, or the lowest: a key under one held only waits) */
            under |= (prio == 2 && s->held[k] > key) || (prio == 3 && s->held[k] < key);
        if (s->nheld < 16 && !latch)
            s->held[s->nheld++] = key;
        if (under && !latch)
            return;
        for (i = 0; i < SFM_VOICES; i++)
            if (vo[i].on && vo[i].sc == sc)
                v = &vo[i];
        if (v && legato && st && v->gate) { /* single trigger: the voice glides on, no new attack */
            glide_to(v, key);
            v->vel = (float)vel * (1.0f / 127.0f);
        } else {
            /* fingered portamento: glide only between held (legato) notes */
            float from = (fp && !legato) ? (float)key : (v ? v->pkey : porta_start(sc, key));
            if (no_porta(sc))
                from = (float)key;
            if (!v)
                v = voice_find();
            mono_start(v, sc, key, ch, vel, from);
        }
    }
    s->last_key = key;
}

static void scene_note_off(int sc, int key, int ch, int vel)
{
    scene_t *s = &scn[sc];
    int mode = (int)sv(sc)[S_POLYMODE], i, k;
    for (i = 0; i < (int)SFM_VOICES; i++)   /* a note still waiting for its voice to fade */
        if (vo[i].steal && vo[i].pend_key >= 0 && vo[i].pend_sc == sc && mode == PM_POLY
            && vo[i].pend_key == key && vo[i].pend_ch == ch) {
            if (g_sustain)
                vo[i].pend_sus = 1;
            else
                vo[i].pend_off = 1;
        }
    if (mode == PM_LATCH)               /* latched: the note plays on until the next (or all notes off) */
        return;
    if (mode == PM_POLY) {
        for (i = 0; i < (int)SFM_VOICES; i++)
            if (vo[i].on && vo[i].gate && vo[i].sc == sc && vo[i].key == key && vo[i].ch == ch) {
                vo[i].relvel = (float)vel * (1.0f / 127.0f);
                if (g_sustain)
                    vo[i].sustained = 1;
                else
                    voice_release(&vo[i]);
            }
        return;
    }
    for (i = k = 0; i < s->nheld; i++)
        if (s->held[i] != key)
            s->held[k++] = s->held[i];
    s->nheld = k;
    for (i = 0; i < (int)SFM_VOICES; i++) {
        voice_t *v = &vo[i];
        if (v->on && v->steal && v->pend_key >= 0 && v->pend_sc == sc) {   /* its note waits: the next held, or off */
            if (s->nheld > 0)
                v->pend_key = mono_next(s, sfm_patch.mono_prio[sc]);
            else if (v->pend_key == key) {
                if (g_sustain)
                    v->pend_sus = 1;
                else
                    v->pend_off = 1;
            }
            continue;
        }
        if (!v->on || v->sc != sc || !v->gate)
            continue;
        if (s->nheld > 0) {             /* the key playing let go: on to the next still held */
            int nk = mono_next(s, sfm_patch.mono_prio[sc]);
            if (v->key == key && nk != key) {
                if (mode == PM_MONO_ST || mode == PM_MONO_ST_FP)
                    glide_to(v, nk);
                else
                    mono_start(v, sc, nk, v->ch, (int)(v->vel * 127.0f), no_porta(sc) ? (float)nk : v->pkey);
                s->last_key = nk;
            }
        } else if (v->key == key) {
            v->relvel = (float)vel * (1.0f / 127.0f);
            if (g_sustain)
                v->sustained = 1;
            else
                voice_release(v);
        }
    }
}

/* the scenes a note plays (Surge's scene modes): bit 0 scene A, bit 1 scene B */
static int note_scenes(int key, int ch)
{
    switch ((int)sfm_patch.v[G_SCENEMODE]) {
    case SM_SPLIT:
        return key < (int)sfm_patch.v[G_SPLITKEY] ? 1 : 2;
    case SM_DUAL:
        return 3;
    case SM_CHSPLIT:
        return ch < ((int)sfm_patch.v[G_SPLITKEY] >> 3) + 1 ? 1 : 2;   /* (channel < split / 8 + 1: one at least in A) */
    default:
        return (int)sfm_patch.v[G_SCENE_ACTIVE] == 1 ? 2 : 1;
    }
}

static void sustain_off(void)
{
    uint32_t i;
    for (i = 0; i < SFM_VOICES; i++) {
        if (vo[i].on && vo[i].sustained)
            voice_release(&vo[i]);
        if (vo[i].steal && vo[i].pend_sus)
            vo[i].pend_off = 1;
    }
}

/* ================================================================ the arpeggiator (SurgeFM's own: Surge has none)
 * The notes played while it is on are kept (in the order played) instead of sounding; each step, on its own tempo or
 * on MIDI clock, it plays one of them (all of them: CHORD) across its octaves, for GATE of the step. It runs here, at
 * the start of each 32-frame block, so its steps land within 0.7 ms. */
sfm_arp_t sfm_arp = {0, ARP_UP, 5, 1, 0, ARP_INT, 50, 120};
#define ARP_MAX 16
static struct {
    uint8_t key, ch, vel, down;         /* down: its key still held (else kept by the latch) */
} ah[ARP_MAX];
static uint8_t ac_key[ARP_MAX], ac_ch[ARP_MAX];   /* the notes sounding now */
static int an, nac, a_step, a_on, a_ticks, a_clk_n, a_run;
static float a_acc = -1.0f, a_gate, a_tick_len = 0.02f * SFM_SR, a_since = SFM_SR;   /* (no clock yet) */
static int a_clk_seen;                  /* a MIDI clock tick has come since the start */
/* The clock the arpeggiator, the sequencer and the tempo follow: MIDI's (CLOCK MIDI; AUTO while it comes, a tick within
 * half a second) or their own (INTERNAL, or AUTO with no clock coming) */
static int clk_ext(void)
{
    return sfm_arp.clock == ARP_MIDI || (sfm_arp.clock == ARP_AUTO && a_since < 0.5f * SFM_SR);
}
/* the tempo the patch's tempo-synced parameters play at (Surge's temposyncratio = it / 120): set by sfm_render */
float sfm_tsr = 1.0f, sfm_tsr_inv = 1.0f;
static volatile float t_bpm = 120.0f;
static volatile int t_ext;
float sfm_tempo(void) { return t_bpm; }
int sfm_tempo_ext(void) { return t_ext; }
/* a step in beats (quarter notes) and in MIDI clock ticks: 1/1, 1/2, 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32 */
static const float ARP_BEATS[ARP_NRATES] = {4.0f, 2.0f, 1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f};
static const uint8_t ARP_TICKS[ARP_NRATES] = {96, 48, 24, 12, 8, 6, 4, 3};

static void arp_silence(void)
{
    int i, sc;
    for (i = 0; i < nac; i++)
        for (sc = 0; sc < 2; sc++)
            scene_note_off(sc, ac_key[i], ac_ch[i], 0);
    nac = 0;
    a_gate = 0.0f;
}

static void arp_clear(void)
{
    arp_silence();
    an = 0, a_step = 0, a_acc = -1.0f;
}

static void arp_play(int key, int ch, int vel)
{
    int m, sc;
    if (key > 127 || nac >= ARP_MAX)
        return;
    m = note_scenes(key, ch);
    for (sc = 0; sc < 2; sc++)
        if (m >> sc & 1)
            scene_note_on(sc, key, ch, vel);
    ac_key[nac] = (uint8_t)key, ac_ch[nac++] = (uint8_t)ch;
}

static void arp_add(int key, int ch, int vel)
{
    int i, held = 0;
    for (i = 0; i < an; i++)
        held += ah[i].down;
    if (sfm_arp.latch && !held)         /* a new chord after all keys were let go: it replaces the latched one */
        an = 0;
    if (!an)
        a_step = 0, a_acc = -1.0f;      /* (the first step at once) */
    for (i = 0; i < an; i++)
        if (ah[i].key == key && ah[i].ch == ch) {
            ah[i].down = 1, ah[i].vel = (uint8_t)vel;
            return;
        }
    if (an < ARP_MAX)
        ah[an].key = (uint8_t)key, ah[an].ch = (uint8_t)ch, ah[an].vel = (uint8_t)vel, ah[an++].down = 1;
}

static int arp_release(int key, int ch)  /* 1 when the arpeggiator had the note */
{
    int i;
    for (i = 0; i < an; i++)
        if (ah[i].key == key && ah[i].ch == ch) {
            ah[i].down = 0;
            return 1;
        }
    return 0;
}

static void arp_fire(void)
{
    int n = an, oct = sfm_arp.oct < 1 ? 1 : sfm_arp.oct > 4 ? 4 : sfm_arp.oct, total, idx, i, j;
    uint8_t ord[ARP_MAX];
    for (i = 0; i < n; i++)
        ord[i] = (uint8_t)i;
    if (sfm_arp.mode != ARP_PLAYED)     /* by pitch */
        for (i = 1; i < n; i++)
            for (j = i; j > 0 && ah[ord[j]].key < ah[ord[j - 1]].key; j--) {
                uint8_t t = ord[j];
                ord[j] = ord[j - 1], ord[j - 1] = t;
            }
    total = n * oct;
    switch (sfm_arp.mode) {
    case ARP_DOWN: idx = total - 1 - a_step % total; break;
    case ARP_UPDOWN: case ARP_DOWNUP: {
        int per = total > 1 ? 2 * total - 2 : 1, q = a_step % per;
        idx = q < total ? q : per - q;
        if (sfm_arp.mode == ARP_DOWNUP)
            idx = total - 1 - idx;
        break;
    }
    case ARP_RANDOM: idx = (int)(sfm_rand() >> 8) % total; break;
    case ARP_CHORD:
        for (i = 0; i < n; i++)
            arp_play(ah[ord[i]].key + 12 * (a_step % oct), ah[ord[i]].ch, ah[ord[i]].vel);
        a_step++;
        return;
    default: idx = a_step % total; break;   /* up, as played */
    }
    i = ord[idx % n];
    arp_play(ah[i].key + 12 * (idx / n), ah[i].ch, ah[i].vel);
    a_step++;
}

/* a block's start: the step due, if any */
static void arp_block(void)
{
    int i, j, fire = 0, rate = sfm_arp.rate < 0 ? 0 : sfm_arp.rate >= ARP_NRATES ? ARP_NRATES - 1 : sfm_arp.rate;
    float len;
    if (!sfm_arp.on || !an || !clk_ext())   /* (not counted up while no step waits for them) */
        a_ticks %= ARP_TICKS[rate];
    if (!sfm_arp.on) {
        if (a_on)
            arp_clear(), a_on = 0;
        return;
    }
    a_on = 1;
    if (!sfm_arp.latch) {               /* the keys let go */
        for (i = j = 0; i < an; i++)
            if (ah[i].down)
                ah[j++] = ah[i];
        an = j;
    }
    if (nac && a_gate > 0.0f && (a_gate -= (float)BLK) <= 0.0f)
        arp_silence();
    if (!an) {
        if (nac)
            arp_silence();
        a_step = 0, a_acc = -1.0f;
        return;
    }
    if (clk_ext()) {                    /* MIDI clock: a step every so many ticks */
        len = a_tick_len * (float)ARP_TICKS[rate];
        if (a_ticks >= ARP_TICKS[rate])
            a_ticks %= ARP_TICKS[rate], fire = 1;
        else if (a_acc < 0.0f && (a_run || a_since < 0.5f * SFM_SR))   /* the first note at once, the clock running */
            fire = 1;
        if (fire)
            a_acc = 0.0f;
    } else {
        len = SFM_SR * 60.0f / f_clamp((float)sfm_arp.bpm, 20.0f, 300.0f) * ARP_BEATS[rate];
        if (a_acc < 0.0f)
            a_acc = len;
        a_acc += (float)BLK;
        if (a_acc >= len)
            a_acc -= len, fire = 1;
        if (a_acc >= len)               /* (a tempo raised a lot) */
            a_acc = 0.0f;
    }
    if (fire) {
        arp_silence();
        arp_fire();
        a_gate = f_max(len * (float)sfm_arp.gate * 0.01f, (float)BLK);
    }
}

static int s_step = -1, s_key = -1, s_ticks;   /* the note sequencer's (below) */
static float s_acc, s_gate;
static void seq_silence(void);

/* MIDI clock (main loop's sfm_clock): 0 a tick, 1 start, 2 stop, 3 continue; the tick's length from their rate */
static void arp_clock(int what)
{
    switch (what) {
    case 0:
        a_ticks++, a_clk_n++, s_ticks++, a_clk_seen = 1;
        break;
    case 1:
        a_step = 0, a_ticks = 0, a_run = 1, a_acc = -1.0f;
        if (s_step >= 0)                /* the sequencer from its first step */
            seq_silence(), s_step = -1;
        break;
    case 2:
        a_run = 0;
        if (clk_ext())
            arp_silence();
        break;
    default:
        a_run = 1;
        break;
    }
}

int sfm_arp_held(uint8_t *keys, int max)
{
    int i, n = an < max ? an : max;
    for (i = 0; i < n; i++)
        keys[i] = ah[i].key;
    return n;
}
int sfm_arp_playing(void) { return nac ? ac_key[0] : -1; }

/* ================================================================ the note sequencer (SurgeFM's own: the SEQ page)
 * Each step a note, an accent (the note louder), a tie (the note before goes on) or a rest; LEN steps looped at RATE,
 * on the arpeggiator's tempo or MIDI clock, a note held for the arpeggiator's gate (to the next step when a tie
 * follows). Run at each block's start, after the arpeggiator. */
#define R4(x) x, x, x, x
#define R64(x) R4(R4(R4(x)))
sfm_nseq_t sfm_nseq = {{R64(60)}, {R64(SEQ_NOTE)}, 0, 16, 5};   /* (64 steps of C4, 16 played) */
#undef R64
#undef R4
static void seq_silence(void)
{
    int sc;
    if (s_key >= 0)
        for (sc = 0; sc < 2; sc++)
            scene_note_off(sc, s_key, 0, 0);
    s_key = -1, s_gate = 0.0f;
}

static void seq_block(void)
{
    int rate = sfm_nseq.rate < 0 ? 0 : sfm_nseq.rate >= ARP_NRATES ? ARP_NRATES - 1 : sfm_nseq.rate;
    int len = sfm_nseq.len < 1 ? 1 : sfm_nseq.len > SEQ_STEPS ? SEQ_STEPS : sfm_nseq.len, fire = 0, t, nx, m, sc;
    float step;
    if (!sfm_nseq.on) {
        if (s_step >= 0)
            seq_silence(), s_step = -1;
        return;
    }
    if (s_key >= 0 && s_gate > 0.0f && (s_gate -= (float)BLK) <= 0.0f)
        seq_silence();
    if (clk_ext()) {
        step = a_tick_len * (float)ARP_TICKS[rate];
        if (s_step < 0)
            fire = 1, s_ticks = 0;
        else if (s_ticks >= ARP_TICKS[rate])
            s_ticks %= ARP_TICKS[rate], fire = 1;
    } else {
        s_ticks = 0;
        step = SFM_SR * 60.0f / f_clamp((float)sfm_arp.bpm, 20.0f, 300.0f) * ARP_BEATS[rate];
        if (s_step < 0)
            s_acc = step;
        s_acc += (float)BLK;
        if (s_acc >= step)
            s_acc = s_acc - step >= step ? 0.0f : s_acc - step, fire = 1;
    }
    if (!fire)
        return;
    s_step = (s_step + 1) % len;
    t = sfm_nseq.type[s_step];
    nx = sfm_nseq.type[(s_step + 1) % len];
    if (t == SEQ_TIE && s_key >= 0) {   /* the note goes on: to its gate in this step, or on through another tie */
        s_gate = nx == SEQ_TIE ? 0.0f : f_max(step * (float)sfm_arp.gate * 0.01f, (float)BLK);
        return;
    }
    seq_silence();
    if (t != SEQ_NOTE && t != SEQ_ACCENT)
        return;
    s_key = sfm_nseq.note[s_step] & 127;
    m = note_scenes(s_key, 0);
    for (sc = 0; sc < 2; sc++)
        if (m >> sc & 1)
            scene_note_on(sc, s_key, 0, t == SEQ_ACCENT ? 127 : 90);
    s_gate = nx == SEQ_TIE ? 0.0f : f_max(step * (float)sfm_arp.gate * 0.01f, (float)BLK);
}

int sfm_nseq_step(void) { return sfm_nseq.on ? s_step : -1; }

static void events(int parked_now)      /* parked: no note starts, all else (a key or the pedal let go, the clock) is kept */
{
    while (ring_r != ring_w) {
        uint32_t e = ring[ring_r & (RING - 1u)];
        int ch = (int)(e >> 8 & 15u), a = (int)(e >> 16 & 0xFFu), b = (int)(e >> 24 & 0xFFu), m, sc;
        ring_r = ring_r + 1u;
        switch (e & 0xFFu) {
        case EV_ON:
            if (sfm_arp.on) {
                arp_add(a, ch, b);
                break;
            }
            if (parked_now)
                break;
            m = note_scenes(a, ch);
            for (sc = 0; sc < 2; sc++)
                if (m >> sc & 1)
                    scene_note_on(sc, a, ch, b);
            break;
        case EV_OFF:
            if (sfm_arp.on && arp_release(a, ch))
                break;
            for (sc = 0; sc < 2; sc++)
                scene_note_off(sc, a, ch, b);
            break;
        case EV_ALL:
            arp_clear();
            seq_silence();
            all_off();
            break;
        case EV_CLOCK:
            arp_clock(a);
            break;
        case EV_SHED: {                 /* the render ran late: the oldest voice (a released one first) goes, but never
                                         * the last one held: a patch too heavy for one note plays late, not silent */
            uint32_t i, best = SFM_VOICES, best_age = 0, held = 0, n = 0;
            for (i = 0; i < SFM_VOICES; i++)
                if (vo[i].on && !vo[i].steal)
                    n++, held += vo[i].gate ? 1u : 0u;
            for (i = 0; i < SFM_VOICES; i++) {
                uint32_t age;
                if (!vo[i].on || vo[i].steal || (vo[i].gate && held <= 1u) || n <= 1u)
                    continue;
                age = ((age_now - vo[i].age) & 0x3FFFFFFFu) + (vo[i].gate ? 0u : 0x40000000u);
                if (best == SFM_VOICES || age >= best_age)
                    best_age = age, best = i;
            }
            if (best < SFM_VOICES)      /* faded, not cut */
                voice_fade(&vo[best], 0, -1, 0, 0, 0.0f);
            break;
        }
        case EV_PB:
            g_pb = (float)((b << 7 | a) - 8192) * (1.0f / 8192.0f);
            break;
        case EV_AT:
            g_at = (float)a * (1.0f / 127.0f);
            break;
        case EV_CC:
            if (a == 1)
                g_mw = (float)b * (1.0f / 127.0f);
            else if (a == 2)
                g_breath = (float)b * (1.0f / 127.0f);
            else if (a == 11)
                g_expr = (float)b * (1.0f / 127.0f);
            else if (a == 64) {
                g_sustain = b >= 64;
                if (!g_sustain)
                    sustain_off();
            } else if (a == 120 || a == 123) {
                arp_clear();
                all_off();
            }
            break;
        default:
            break;
        }
    }
}

/* ================================================================ modulation sources */
/* the lowest, highest or latest key held in the scene, octaves from the keytrack root (updateHighLowKeys); once all are
 * let go it stays */
static float key_src(int sc, int src)
{
    scene_t *s = &scn[sc];
    int which = src == MS_LOWEST ? 0 : src == MS_HIGHEST ? 1 : 2, i, k = -1;
    uint32_t age = 0;
    if ((int)sv(sc)[S_POLYMODE] != PM_POLY && s->nheld) {
        for (i = 0; i < s->nheld; i++)
            if (k < 0 || which == 2 || (which ? s->held[i] > k : s->held[i] < k))
                k = s->held[i];
    } else
        for (i = 0; i < (int)SFM_VOICES; i++) {
            const voice_t *v = &vo[i];
            int wait = v->on && v->steal && v->pend_key >= 0 && v->pend_sc == sc && !v->pend_off && !v->pend_sus;
            int key = wait ? v->pend_key : v->key;
            uint32_t a = (age_now - v->age) & 0x3FFFFFFFu;
            if (!wait && (!v->on || !v->gate || v->sustained || v->sc != sc))
                continue;
            if (k < 0 || (which == 2 ? a < age : which ? key > k : key < k))
                k = key, age = a;
        }
    if (k >= 0)
        s->ksrc[which] = ((float)k - sv(sc)[S_KTRKROOT]) * (1.0f / 12.0f);
    return s->ksrc[which];
}

static float scene_src(int sc, int src, int idx)
{
    const sfm_patch_t *p = &sfm_patch;
    if (src >= MS_SLFO1 && src < MS_SLFO1 + 6)
        return scn[sc].lfo[src - MS_SLFO1].out[idx < 3 ? idx : 0];
    if (src >= MS_CTRL1 && src < MS_CTRL1 + 8) {
        return p->macro[src - MS_CTRL1];   /* (a bipolar one's is -1..1 already, as Surge streams it) */
    }
    switch (src) {
    case MS_PITCHBEND: return g_pb;
    case MS_MODWHEEL: return g_mw;
    case MS_AFTERTOUCH: return g_at;
    case MS_BREATH: return g_breath;
    case MS_EXPRESSION: return g_expr;
    case MS_SUSTAIN: return g_sustain ? 1.0f : 0.0f;
    case MS_LOWEST: case MS_HIGHEST: case MS_LATEST:
        return key_src(sc, src);
    default:
        return 0.0f;
    }
}

SFM_HOT static float voice_src(const voice_t *v, int src, int idx)
{
    if (src >= MS_LFO1 && src < MS_LFO1 + 6)
        return v->lfo[src - MS_LFO1].out[idx < 3 ? idx : 0];
    switch (src) {
    case MS_VELOCITY: return v->vel;
    case MS_KEYTRACK: return v->keytrack;
    case MS_POLYAT: return g_at;
    case MS_AMPEG: return v->env[0].output;
    case MS_FILTEREG: return v->env[1].output;
    case MS_RELVEL: return v->relvel;
    case MS_RANDOM_BI: return v->rnd_bi;
    case MS_RANDOM_UNI: return v->rnd_uni;
    case MS_ALT_BI: return v->alt_bi;
    case MS_ALT_UNI: return v->alt_uni;
    default: return 0.0f;
    }
}

/* ================================================================ a voice's block */
/* each core's scratch for the voices it renders (the second core: half of them, sfm_set_cpu2) */
typedef struct {
    float bufs[3][2][BLK];              /* the oscillators' outputs (L, R) */
    float dl[2][BLK], dr[2][BLK];       /* the filter block's inputs DL and DR, per channel (wide: L, R) */
    float fmsum[BLK];
    float out[2][2][BLK];               /* the second core's voices, per scene (the first core's: the scene's out) */
} vwork_t;
static vwork_t work[2] SFM_POOL;      /* (in the pool: RAM is short) */

/* the voices' timing on the first core (the debug log's "osc type", sfm_osc_ticks): each block, each oscillator
 * type's ticks and count, and the voices' whole; the longest block's share for each kept until read */
static uint32_t (*tick_fn)(void);       /* the CPU readout's clock (plat_ticks24), 0: none */
static uint32_t ot_tk[OT_N], ot_n[OT_N], ot_pk[OT_N], vt_pk, vt_sum, vt_blks;
static uint32_t bp_sum[5], bp_n, bp_wait; /* (a block's parts: the scenes (and arpeggiator, sequencer), the first
                                         * core's voices, its wait for the second's, the effects (and the low cut),
                                         * the output; summed since sfm_block_part read them) */
static uint32_t vp_sum[9], vp_n;        /* (a voice's parts: modulation, oscillators, mixer, filter set, gains, filter
                                         * block; summed over the first core's voices since read) */
#define VP_MARK(i) do { if (tm) { uint32_t t_ = tick_fn(); vp_sum[i] += t_ - tm; tm = t_; } } while (0)

SFM_HOT static inline void ramp_init(float *cur, float to, int fresh, float *d)
{
    if (fresh)
        *cur = to;
    *d = (to - *cur) * BLK_INV;
}

/* a voice's block, from RAM on either core: its sound into OL, OR (adding); nothing outside the voice changes (its note
 * ends and steals: voice_end, after) */
/* once a block: flash code (sfm_osc.c pitch_dp_far) */
__attribute__((noinline)) static float db_far(float db) { return db_to_linear(db); }

SFM_HOT static void voice_dsp(voice_t *v, vwork_t *w, float *outl, float *outr)
{
    float (*bufs)[2][BLK] = w->bufs, (*dl)[BLK] = w->dl, (*dr)[BLK] = w->dr, *fmsum = w->fmsum;
    const int sc = v->sc;
    scene_t *s = &scn[sc];
    const float *base = sfm_patch.v + SFM_SC(sc);
    const uint8_t *fl = sfm_patch.fl + SFM_SC(sc);
    const uint16_t *dt = sfm_patch.dt + SFM_SC(sc);
    float *lc = v->lc;
    float pb, scenepb, pitch, ktroot, fmdepth, amp, pan1, pan2, cutA, cutB, resA, resB;
    float tgain, tdrive, tfb, tm1, tm2, toL, toR, to2L = 0.0f, to2R = 0.0f;
    float dgain, ddrive, dfb, dm1, dm2, doL, doR, do2L, do2R;
    int i, k, fmmode, fbc, wide, serial, stereo_out, anysolo = 0, A, B, WS, wst, ch, nch;
    int audible[6], retrig = 0;
    uint32_t tm = tick_fn && w == &work[0] ? tick_fn() : 0u;

    /* the voice LFOs, then the envelopes, on the last block's values (SurgeVoice::calc_ctrldata) */
    for (i = 0; i < 6; i++)
        if (s->vlfo_used >> i & 1) {
            SFM_FAR(lfo_run)(&v->lfo[i], lc + S_LFO + i * L_N, fl + S_LFO + i * L_N, dt + S_LFO + i * L_N,
                             &sfm_patch.seq[sc][i]);
            retrig |= v->lfo[i].retrig;
        }
    VP_MARK(3);
    for (i = 0; i < 2; i++) {
        if (retrig >> i & 1)            /* (from where it is in the mono modes that say so, else from 0) */
            SFM_FAR(env_retrigger)(&v->env[i], lc + S_ENV + i * E_N,
                                   (int)base[S_POLYMODE] != PM_POLY && sfm_patch.mono_env[sc] == 1);
        SFM_FAR(env_run)(&v->env[i], lc + S_ENV + i * E_N, fl + S_ENV + i * E_N, dt + S_ENV + i * E_N);
    }
    VP_MARK(2);

    /* the scene's values, then this voice's own modulation: all of them after an edit or a load, else those that
     * modulation changes (the scene's routes' targets and the voice's: the rest are as last block) */
    if (v->lgen != s->gen) {
        for (i = 0; i < S_N; i++)
            lc[i] = s->lc[i];
        v->lgen = s->gen;
    } else {
        for (i = 0; i < s->nsr; i++)
            lc[s->sr[i].local] = s->lc[s->sr[i].local];
        for (i = 0; i < s->nvr; i++)
            lc[s->vr[i].local] = s->lc[s->vr[i].local];
    }
    for (i = 0; i < s->nvr; i++)
        lc[s->vr[i].local] += s->vr[i].depth * voice_src(v, s->vr[i].src, s->vr[i].idx);

    VP_MARK(0);
    /* pitch (SurgeVoice::calc_ctrldata) */
    pb = g_pb * (g_pb > 0.0f ? base[S_PBRANGE_UP] : base[S_PBRANGE_DN]);
    scenepb = pb + ext(lc[S_PITCH], fl[S_PITCH] & PF_EXT, 12.0f) + 12.0f * (float)(int)lc[S_OCTAVE];
    if (v->porta_ph < 1.0f) {
        v->porta_ph += env_rate(lc[S_PORTA]) * ts_rate(fl[S_PORTA]);   /* (temposync: SurgeVoice.cpp) */
        if (v->porta_ph >= 1.0f)
            v->porta_ph = 1.0f;
        v->pkey = v->porta_from + ((float)v->key - v->porta_from) * v->porta_ph;
    } else {
        v->pkey = (float)v->key;
    }
    pitch = v->pkey + scenepb;
    ktroot = base[S_KTRKROOT];
    v->keytrack = (pitch - ktroot) * (1.0f / 12.0f);

    VP_MARK(1);
    fbc = (int)base[S_FB_CONFIG];
    wide = fbc == FB_WIDE;
    serial = fbc <= FB_SERIAL3;
    stereo_out = fbc == FB_WIDE || fbc == FB_STEREO;
    nch = wide ? 2 : 1;

    /* the mixer's sources: mute and solo (a solo mutes every source not soloed) */
    for (i = 0; i < 6; i++)
        anysolo |= base[S_MIX + i * MX_N + MX_SOLO] > 0.5f;
    for (i = 0; i < 6; i++) {
        const float *m = base + S_MIX + i * MX_N;
        audible[i] = anysolo ? m[MX_SOLO] > 0.5f : m[MX_MUTE] < 0.5f;
    }

    /* the oscillators: 3, then 2, then 1, so FM runs 3 > 2 > 1 */
    fmmode = (int)base[S_FM_SWITCH];
    fmdepth = SFM_FAR(db_far)(lc[S_FM_DEPTH]);
    for (i = 2; i >= 0; i--) {
        const float *o = lc + S_OSC + i * O_N;
        int need = audible[i] || (i < 2 && audible[MX_RING12]) || (i > 0 && audible[MX_RING23]) ||
                   (fmmode == FM_21 && i == 1) || (fmmode != FM_OFF && fmmode != FM_21 && i >= 1);
        const float *fm = 0;
        float op;
        sfm_oscp_t q;
        for (k = 0; k < BLK; k++)       /* the oscillators add into their buffers */
            bufs[i][0][k] = bufs[i][1][k] = 0.0f;
        if (!need)
            continue;
        q.p = o;
        q.fl = fl + S_OSC + i * O_N;
        q.dt = dt + S_OSC + i * O_N;
        q.wt = &wtr[v->sc][i];
        q.atab = alias_tab[v->sc][i];
        q.mem[0] = (const uint8_t *)lc, q.mem[1] = (const uint8_t *)sfm_patch.seq[v->sc];
        q.mem[2] = (const uint8_t *)&sfm_patch;
        q.str = osc_mem(v - vo, i, OT_STRING), q.tw = osc_mem(v - vo, i, OT_TWIST);
        q.gate = v->gate;
        if (v->osc[i].type != SFM_FAR(osc_played_type)((int)base[S_OSC + i * O_N + O_TYPE],
                                                       SFM_FAR(osc_has)((int)base[S_OSC + i * O_N + O_TYPE], q)))
            SFM_FAR(osc_start)(&v->osc[i], q, pitch);
        op = (o[O_KEYTRACK] > 0.5f ? pitch : 60.0f + scenepb) + 12.0f * (float)(int)o[O_OCTAVE] +
             ext(o[O_PITCH], q.fl[O_PITCH] & PF_EXT, 12.0f);
        if (i == 1 && fmmode == FM_321)
            fm = bufs[2][0];
        if (i == 0 && (fmmode == FM_21 || fmmode == FM_321))
            fm = bufs[1][0];
        if (i == 0 && fmmode == FM_2AND3) {
            for (k = 0; k < BLK; k++)
                fmsum[k] = bufs[1][0][k] + bufs[2][0][k];
            fm = fmsum;
        }
        if (tick_fn && w == &work[0]) {   /* (timed on the first core: sfm_osc_ticks) */
            uint32_t t0 = tick_fn();
            osc_run(&v->osc[i], q, op, lc[S_DRIFT], wide, fm, fmdepth, bufs[i][0], bufs[i][1]);
            ot_tk[v->osc[i].type] += tick_fn() - t0, ot_n[v->osc[i].type]++;
        } else {
            osc_run(&v->osc[i], q, op, lc[S_DRIFT], wide, fm, fmdepth, bufs[i][0], bufs[i][1]);
        }
    }

    VP_MARK(4);
    /* the mixer: levels (ramped across the block), routes, ring modulation, noise, then the pre-filter gain */
    for (ch = 0; ch < nch; ch++)        /* (the filter block reads dl[1] only when wide) */
        for (k = 0; k < BLK; k++)
            dl[ch][k] = dr[ch][k] = 0.0f;
    for (i = 0; i < 6; i++) {
        float lv = audible[i] ? amp_to_linear(lc[S_MIX + i * MX_N + MX_LEVEL]) : 0.0f, d;
        int route = (int)base[S_MIX + i * MX_N + MX_ROUTE];
        if ((serial && route == 1) || wide)
            route = 0;                  /* serial: both feed filter 1; wide: L and R both run the whole chain */
        ramp_init(&v->lev[i], lv, v->fresh, &d);
        if (lv == 0.0f && v->lev[i] == 0.0f)
            continue;
        for (ch = 0; ch < nch; ch++) {
            float g = v->lev[i];
            float *restrict DL = dl[ch], *restrict DR = dr[ch];
            if (i < 3) {                /* an oscillator: a loop for its route (chosen once a block) */
                const float *restrict src = bufs[i][ch];
                if (route == 0)
                    for (k = 0; k < BLK; k++) {
                        float x;
                        g += d;
                        x = src[k] * g;         /* (two statements: no fused multiply-add, as before) */
                        DL[k] += x;
                    }
                else if (route == 2)
                    for (k = 0; k < BLK; k++) {
                        float x;
                        g += d;
                        x = src[k] * g;
                        DR[k] += x;
                    }
                else
                    for (k = 0; k < BLK; k++) {
                        float x;
                        g += d;
                        x = src[k] * g;
                        DL[k] += x;
                        DR[k] += x;
                    }
                continue;
            }
            for (k = 0; k < BLK; k++) {
                float x;
                g += d;
                if (i < 3)
                    x = bufs[i][ch][k];
                else if (i == MX_RING12)
                    x = bufs[0][ch][k] * bufs[1][ch][k];
                else if (i == MX_RING23)
                    x = bufs[1][ch][k] * bufs[2][ch][k];
                else
                    x = correlated_noise(&v->noise1, &v->noise2, lc[S_NOISECOL]);
                x *= g;
                if (route < 2)
                    dl[ch][k] += x;
                if (route > 0)
                    dr[ch][k] += x;
            }
        }
        v->lev[i] = lv;
    }
    {
        float g = SFM_FAR(db_far)(lc[S_LEVEL_PFG]), d;
        ramp_init(&v->lev[6], g, v->fresh, &d);
        if (v->lev[6] != 1.0f || d != 0.0f)
            for (ch = 0; ch < nch; ch++) {
                float gg = v->lev[6];
                for (k = 0; k < BLK; k++) {
                    gg += d;
                    dl[ch][k] *= gg;
                    dr[ch][k] *= gg;
                }
            }
        v->lev[6] = g;
    }

    VP_MARK(5);
    /* the filters' coefficients (SurgeVoice::SetQFB) */
    {
        const float *f1 = lc + S_FILT, *f2 = lc + S_FILT + F_N;
        int t1 = (int)base[S_FILT + F_TYPE], s1 = (int)base[S_FILT + F_SUBTYPE];
        int t2 = (int)base[S_FILT + F_N + F_TYPE], s2 = (int)base[S_FILT + F_N + F_SUBTYPE];
        float feg = v->env[1].output;
        if (v->ft[0] < 0)
            v->ft[0] = t1, v->fs[0] = s1, v->ft[1] = t2, v->fs[1] = s2;
        else if (!v->xf && (t1 != v->ft[0] || s1 != v->fs[0] || t2 != v->ft[1] || s2 != v->fs[1]))
            v->xf = XF_BLKS, v->nt[0] = t1, v->ns[0] = s1, v->nt[1] = t2, v->ns[1] = s2;
        t1 = v->ft[0], s1 = v->fs[0], t2 = v->ft[1], s2 = v->fs[1];
        cutA = f1[F_CUTOFF] + f1[F_KEYTRACK] * (pitch - ktroot) + f1[F_ENVMOD] * feg;
        cutB = f2[F_CUTOFF] + f2[F_KEYTRACK] * (pitch - ktroot) + f2[F_ENVMOD] * feg;
        if (base[S_F2_OFFSET] > 0.5f)
            cutB += cutA;
        resA = f1[F_RESO];
        resB = base[S_F2_LINKRESO] > 0.5f ? resA : f2[F_RESO];
        A = SFM_FAR(filt_played_type)(t1) != FT_NONE;
        B = SFM_FAR(filt_played_type)(t2) != FT_NONE;
        for (ch = 0; ch < nch; ch++) {
            if (A)
                SFM_FAR(filt_set)(&v->f[ch * 2], t1, s1, cutA, resA);
            if (B)
                SFM_FAR(filt_set)(&v->f[ch * 2 + 1], t2, s2, cutB, resB);
        }
        A = A && v->f[0].unit != FU_NONE;
        B = B && v->f[1].unit != FU_NONE;
    }
    wst = (int)base[S_WS_TYPE];
    WS = wst != WS_NONE;
    VP_MARK(6);

    /* gains, mixes and pans, ramped across the block */
    tdrive = SFM_FAR(db_far)(ext(lc[S_WS_DRIVE], fl[S_WS_DRIVE] & PF_EXT, 2.0f));
    tgain = SFM_FAR(db_far)(lc[S_VCA_LEVEL] + lc[S_VCA_VELSENSE] * (1.0f - v->vel)) * v->env[0].output;
    tfb = ext(lc[S_FEEDBACK], fl[S_FEEDBACK] & PF_EXT, 4.0f);
    if (serial || fbc == FB_RING || fbc == FB_WIDE) {
        tm1 = f_min(1.0f, 1.0f - lc[S_F_BALANCE]);
        tm2 = f_min(1.0f, 1.0f + lc[S_F_BALANCE]);
    } else {
        tm1 = 0.5f - 0.5f * lc[S_F_BALANCE];
        tm2 = 0.5f + 0.5f * lc[S_F_BALANCE];
    }
    amp = 0.5f * amp_to_linear(lc[S_VOLUME]);
    if (fbc == FB_WIDE)
        amp *= 0.6666666f;
    else if (fbc == FB_STEREO)
        amp *= 1.3333333f;
    pan1 = f_clamp(lc[S_PAN], -1.0f, 1.0f);
    if (stereo_out) {
        pan2 = pan1 + lc[S_PAN2];
        pan1 -= lc[S_PAN2];
        to2L = amp * megapan_l(pan2);
        to2R = amp * megapan_r(pan2);
    }
    toL = amp * megapan_l(pan1);
    toR = amp * megapan_r(pan1);
    if (v->steal) {                     /* fading: to 0 at the end of the last block */
        float f = (float)(v->steal - 1) * (1.0f / (float)FADE_BLKS);
        toL *= f, toR *= f, to2L *= f, to2R *= f;
    }
    if (v->xf) {                        /* a filter type changing: out to 0, then back in */
        float f = v->xf > 0 ? (float)(v->xf - 1) * (1.0f / (float)XF_BLKS)
                            : (float)(XF_BLKS + v->xf + 1) * (1.0f / (float)XF_BLKS);
        toL *= f, toR *= f, to2L *= f, to2R *= f;
    }
    ramp_init(&v->gain, tgain, 0, &dgain);
    ramp_init(&v->drive, tdrive, v->fresh, &ddrive);
    ramp_init(&v->fb, tfb, v->fresh, &dfb);
    ramp_init(&v->mix1, tm1, v->fresh, &dm1);
    ramp_init(&v->mix2, tm2, v->fresh, &dm2);
    ramp_init(&v->outL, toL, v->fresh, &doL);
    ramp_init(&v->outR, toR, v->fresh, &doR);
    ramp_init(&v->out2L, to2L, v->fresh, &do2L);
    ramp_init(&v->out2R, to2R, v->fresh, &do2R);
    v->fresh = 0;
    VP_MARK(7);

    /* the filter block (QuadFilterChain.cpp ProcessFBQuad), one sample at a time: a loop for each configuration,
     * ramping only what it uses (each value is set to its target after); the feedback lines and the waveshaper's low
     * pass in registers; no feedback while its amount stays 0 (softclip(0) is 0) */
    {
        float g = v->gain, drv = v->drive, fbv = v->fb, m1 = v->mix1, m2 = v->mix2;
        float oL = v->outL, oR = v->outR, o2L = v->out2L, o2R = v->out2R;
        float fb0 = v->fbline[0], fb1 = v->fbline[1], wl = v->wslpf;
        float *restrict OL = outl, *restrict OR = outr;
        const float *restrict I0 = dl[0], *restrict I1 = dl[1], *restrict Y0 = dr[0];
        sfm_filt_t *F1 = &v->f[0], *F2 = &v->f[1];
        const int fbz = fbv == 0.0f && dfb == 0.0f, AW = A || WS;
#define WSLP(x) (wl = 0.5f * (wl + (x)), ws_tick(wst, wl, drv))
        switch (fbc) {
        case FB_SERIAL1:
        case FB_SERIAL2: {
            const int fbk = fbc == FB_SERIAL2 && !fbz;
            if (!fbk) {                 /* no feedback (most patches): each stage over the block, the same sums */
                float X[BLK], *restrict Yb = dr[0];
                for (k = 0; k < BLK; k++)
                    X[k] = I0[k];
                if (A)
                    filt_block(F1, X);
                if (WS)
                    for (k = 0; k < BLK; k++) {
                        drv += ddrive;
                        X[k] = WSLP(X[k]);
                    }
                if (AW)
                    for (k = 0; k < BLK; k++) {
                        m1 += dm1;
                        X[k] = I0[k] * (1.0f - m1) + X[k] * m1;
                    }
                for (k = 0; k < BLK; k++)
                    Yb[k] = X[k] + Yb[k];
                if (B)
                    filt_block(F2, Yb);
                for (k = 0; k < BLK; k++) {
                    float x, out;
                    g += dgain, oL += doL, oR += doR, m2 += dm2;
                    x = X[k] * (1.0f - m2) + Yb[k] * m2;
                    out = x * g;
                    fb0 = out;
                    OL[k] += out * oL;
                    OR[k] += out * oR;
                }
                break;
            }
            for (k = 0; k < BLK; k++) {
                float in = I0[k], x, y = Y0[k], out;
                g += dgain, oL += doL, oR += doR, m2 += dm2;
                if (fbk) {
                    fbv += dfb;
                    in += softclip(fbv * fb0);
                }
                x = in;
                if (A)
                    x = filt_tick(F1, x);
                if (WS) {
                    drv += ddrive;
                    x = WSLP(x);
                }
                if (AW) {
                    m1 += dm1;
                    x = in * (1.0f - m1) + x * m1;
                }
                y = x + y;
                if (B)
                    y = filt_tick(F2, y);
                x = x * (1.0f - m2) + y * m2;
                out = x * g;
                fb0 = out;
                OL[k] += out * oL;
                OR[k] += out * oR;
            }
            break;
        }
        case FB_SERIAL3:
            if (fbz) {                  /* (phase 6: no feedback, each stage over the block, the same sums in the same
                                           order; dl[1], unused here, holds the first stage's) */
                float *restrict X = dl[1], *restrict P = dl[0], *restrict Yb = dr[0];
                for (k = 0; k < BLK; k++)
                    X[k] = P[k];
                if (A)
                    filt_block(F1, X);
                if (WS)
                    for (k = 0; k < BLK; k++) {
                        drv += ddrive;
                        X[k] = WSLP(X[k]);
                    }
                if (AW)
                    for (k = 0; k < BLK; k++) {
                        m1 += dm1;
                        X[k] = P[k] * (1.0f - m1) + X[k] * m1;
                    }
                for (k = 0; k < BLK; k++) {
                    float x;
                    g += dgain, oL += doL, oR += doR;
                    x = X[k] * g;
                    OL[k] += x * oL;
                    OR[k] += x * oR;
                    Yb[k] = x + Yb[k];
                }
                if (B)
                    filt_block(F2, Yb);
                fb0 = Yb[BLK - 1];
                break;
            }
            for (k = 0; k < BLK; k++) {
                float in = I0[k], x, y = Y0[k];
                g += dgain, oL += doL, oR += doR;
                if (!fbz) {
                    fbv += dfb;
                    in += softclip(fbv * fb0);
                }
                x = in;
                if (A)
                    x = filt_tick(F1, x);
                if (WS) {
                    drv += ddrive;
                    x = WSLP(x);
                }
                if (AW) {
                    m1 += dm1;
                    x = in * (1.0f - m1) + x * m1;
                }
                x = x * g;
                OL[k] += x * oL;
                OR[k] += x * oR;
                y = x + y;
                if (B)
                    y = filt_tick(F2, y);
                fb0 = y;
            }
            break;
        case FB_DUAL1:
        case FB_DUAL2:
        case FB_RING: {
            const int ring = fbc == FB_RING, wsin = WS && fbc == FB_DUAL2, wsout = WS && fbc != FB_DUAL2;
            if (fbz) {                  /* (phase 6: no feedback, the filters each over the block, in place) */
                float *restrict X = dl[0], *restrict Yb = dr[0];
                if (A)
                    filt_block(F1, X);
                if (wsin)
                    for (k = 0; k < BLK; k++) {
                        drv += ddrive;
                        X[k] = WSLP(X[k]);
                    }
                if (B)
                    filt_block(F2, Yb);
                for (k = 0; k < BLK; k++) {
                    float x = X[k], y = Yb[k], out;
                    g += dgain, oL += doL, oR += doR, m1 += dm1, m2 += dm2;
                    if (ring)
                        x = ((1.0f - m1) * y + x * m1) * ((1.0f - m2) * x + y * m2);
                    else
                        x = x * m1 + y * m2;
                    if (wsout) {
                        drv += ddrive;
                        x = WSLP(x);
                    }
                    out = x * g;
                    fb0 = out;
                    OL[k] += out * oL;
                    OR[k] += out * oR;
                }
                break;
            }
            for (k = 0; k < BLK; k++) {
                float x = I0[k], y = Y0[k], out;
                g += dgain, oL += doL, oR += doR, m1 += dm1, m2 += dm2;
                if (!fbz) {
                    float fb;
                    fbv += dfb;
                    fb = softclip(fbv * fb0);
                    x += fb;
                    y += fb;
                }
                if (A)
                    x = filt_tick(F1, x);
                if (wsin) {
                    drv += ddrive;
                    x = WSLP(x);
                }
                if (B)
                    y = filt_tick(F2, y);
                if (ring)
                    x = ((1.0f - m1) * y + x * m1) * ((1.0f - m2) * x + y * m2);
                else
                    x = x * m1 + y * m2;
                if (wsout) {
                    drv += ddrive;
                    x = WSLP(x);
                }
                out = x * g;
                fb0 = out;
                OL[k] += out * oL;
                OR[k] += out * oR;
            }
            break;
        }
        case FB_STEREO:
            if (fbz) {                  /* (phase 6: no feedback, the filters each over the block, in place) */
                float *restrict X = dl[0], *restrict Yb = dr[0];
                if (A)
                    filt_block(F1, X);
                if (B)
                    filt_block(F2, Yb);
                for (k = 0; k < BLK; k++) {
                    float x = X[k], y = Yb[k];
                    g += dgain, m1 += dm1, m2 += dm2, oL += doL, oR += doR, o2L += do2L, o2R += do2R;
                    if (WS) {
                        drv += ddrive;
                        x = ws_tick(wst, x, drv);
                        y = ws_tick(wst, y, drv);
                    }
                    x = x * m1 * g;
                    y = y * m2 * g;
                    fb0 = x + y;
                    OL[k] += x * oL + y * o2L;
                    OR[k] += x * oR + y * o2R;
                }
                break;
            }
            for (k = 0; k < BLK; k++) {
                float x = I0[k], y = Y0[k];
                g += dgain, m1 += dm1, m2 += dm2, oL += doL, oR += doR, o2L += do2L, o2R += do2R;
                if (!fbz) {
                    float fb;
                    fbv += dfb;
                    fb = softclip(fbv * fb0);
                    x += fb;
                    y += fb;
                }
                if (A)
                    x = filt_tick(F1, x);
                if (B)
                    y = filt_tick(F2, y);
                if (WS) {
                    drv += ddrive;
                    x = ws_tick(wst, x, drv);
                    y = ws_tick(wst, y, drv);
                }
                x = x * m1 * g;
                y = y * m2 * g;
                fb0 = x + y;
                OL[k] += x * oL + y * o2L;
                OR[k] += x * oR + y * o2R;
            }
            break;
        default:                        /* wide: two serial chains, left and right */
            if (fbz) {                  /* (phase 6: no feedback, each stage over the block; dr holds the first
                                           stage's, dl, once mixed, the second's) */
                float *restrict PL = dl[0], *restrict PR = dl[1], *restrict X = dr[0], *restrict Yb = dr[1];
                for (k = 0; k < BLK; k++)
                    X[k] = PL[k], Yb[k] = PR[k];
                if (A) {
                    filt_block(&v->f[0], X);
                    filt_block(&v->f[2], Yb);
                }
                if (WS || AW)
                    for (k = 0; k < BLK; k++) {
                        float x = X[k], y = Yb[k];
                        if (WS) {
                            drv += ddrive;
                            x = ws_tick(wst, x, drv);
                            y = ws_tick(wst, y, drv);
                        }
                        if (AW) {
                            m1 += dm1;
                            x = PL[k] * (1.0f - m1) + x * m1;
                            y = PR[k] * (1.0f - m1) + y * m1;
                        }
                        X[k] = x, Yb[k] = y;
                    }
                if (B) {
                    for (k = 0; k < BLK; k++)
                        PL[k] = X[k], PR[k] = Yb[k];
                    filt_block(&v->f[1], PL);
                    filt_block(&v->f[3], PR);
                }
                for (k = 0; k < BLK; k++) {
                    float x = X[k], y = Yb[k];
                    g += dgain, oL += doL, oR += doR, o2L += do2L, o2R += do2R;
                    if (B) {
                        m2 += dm2;
                        x = x * (1.0f - m2) + PL[k] * m2;
                        y = y * (1.0f - m2) + PR[k] * m2;
                    }
                    x *= g;
                    y *= g;
                    fb0 = x;
                    fb1 = y;
                    OL[k] += x * oL + y * o2L;
                    OR[k] += x * oR + y * o2R;
                }
                break;
            }
            for (k = 0; k < BLK; k++) {
                float xin = I0[k], yin = I1[k], x, y;
                g += dgain, oL += doL, oR += doR, o2L += do2L, o2R += do2R;
                if (!fbz) {
                    fbv += dfb;
                    xin += softclip(fbv * fb0);
                    yin += softclip(fbv * fb1);
                }
                x = xin, y = yin;
                if (A) {
                    x = filt_tick(&v->f[0], x);
                    y = filt_tick(&v->f[2], y);
                }
                if (WS) {
                    drv += ddrive;
                    x = ws_tick(wst, x, drv);
                    y = ws_tick(wst, y, drv);
                }
                if (AW) {
                    m1 += dm1;
                    x = xin * (1.0f - m1) + x * m1;
                    y = yin * (1.0f - m1) + y * m1;
                }
                if (B) {
                    float z = filt_tick(&v->f[1], x), w2 = filt_tick(&v->f[3], y);
                    m2 += dm2;
                    x = x * (1.0f - m2) + z * m2;
                    y = y * (1.0f - m2) + w2 * m2;
                }
                x *= g;
                y *= g;
                fb0 = x;
                fb1 = y;
                OL[k] += x * oL + y * o2L;
                OR[k] += x * oR + y * o2R;
            }
            break;
        }
#undef WSLP
        v->fbline[0] = fb0, v->fbline[1] = fb1, v->wslpf = wl;
        v->gain = tgain, v->drive = tdrive, v->fb = tfb, v->mix1 = tm1, v->mix2 = tm2;
        v->outL = toL, v->outR = toR, v->out2L = to2L, v->out2R = to2R;
    }
    VP_MARK(8);
    if (tm)
        vp_n++;

    if (v->xf > 0 && !--v->xf) {        /* silent: the new filters, from rest */
        int i;
        for (i = 0; i < 2; i++)
            v->ft[i] = v->nt[i], v->fs[i] = v->ns[i];
        for (i = 0; i < 4; i++)
            SFM_FAR(filt_reset)(&v->f[i]);
        v->wslpf = v->fbline[0] = v->fbline[1] = 0.0f;
        v->xf = -XF_BLKS;
    } else if (v->xf < 0)
        v->xf++;
}

/* after the block, on the first core: a stolen voice's fade done (its waiting note begins), a silent voice's end */
static void voice_end(voice_t *v)
{
    if (v->steal && (!--v->steal || env_idle(&v->env[0]))) {   /* faded (or silent already): the note waiting */
        int key = v->pend_key, off = v->pend_off, sus = v->pend_sus;
        voice_kill(v);
        if (key >= 0) {
            voice_begin(v, v->pend_sc, key, v->pend_ch, v->pend_vel, v->pend_from, v->pend_held);
            if (sus)
                v->sustained = 1;
            if (off)
                voice_release(v);
        }
        return;
    }
    if (env_idle(&v->env[0]))
        voice_kill(v);
}

/* ================================================================ the voices, on one core or two */
static int (*cpu2_run)(void (*)(uint32_t), uint32_t);
static int (*cpu2_wait)(void);
static voice_t *volatile job_v[SFM_VOICES];
static volatile uint32_t job_n;

void sfm_set_cpu2(int (*run)(void (*)(uint32_t), uint32_t), int (*wait)(void))
{
    cpu2_run = run;
    cpu2_wait = wait;
}

static volatile uint32_t c2_ticks;      /* the second core's time in its jobs since sfm_cpu2_ticks last read it */
void sfm_set_clock(uint32_t (*ticks)(void)) { tick_fn = ticks; sfm_osc_clock = ticks; fx_set_clock(ticks); }
/* an oscillator of type t: its longest block since last read (ticks; 0: none played); t = -1: a voice's time without
 * its oscillators */
/* a voice's part i (0..8: the copy and routes, pitch, envelopes, LFOs, oscillators, mixer, filter set, gains,
 * filter block): its average ticks a block since read (i = 8 resets) */
uint32_t sfm_voice_part(int i)
{
    uint32_t r = vp_n ? vp_sum[i] / vp_n : 0u;
    if (i == 8) {
        for (i = 0; i < 9; i++)
            vp_sum[i] = 0;
        vp_n = 0;
    }
    return r;
}
/* a block's part i (0..4: the scenes, the first core's voices with no wait, the wait for the second core, the
 * effects, the output): its average ticks a block since read (i = 4 resets) */
uint32_t sfm_block_part(int i)
{
    uint32_t r = bp_n ? bp_sum[i] / bp_n : 0u;
    if (i == 4) {
        for (i = 0; i < 5; i++)
            bp_sum[i] = 0;
        bp_n = 0;
    }
    return r;
}
uint32_t sfm_osc_ticks(int t)
{
    uint32_t r;
    if (t == -2)                        /* -2: the average since last read */
        r = vt_blks ? vt_sum / vt_blks : 0u, vt_sum = vt_blks = 0;
    else if (t < 0)
        r = vt_pk, vt_pk = 0;
    else
        r = ot_pk[t], ot_pk[t] = 0;
    return r;
}
uint32_t sfm_cpu1_wait(void)
{
    uint32_t t = c1_wait;
    c1_wait = 0;
    return t;
}
uint32_t sfm_cpu2_ticks(void)
{
    uint32_t t = c2_ticks;
    c2_ticks = 0;
    return t;
}
void sfm_arena_use(uint32_t *tables, uint32_t *all)
{
    *tables = wt_bytes;
    *all = ar_bytes;
}

/* the second core's job: its voices into its own buffers */
SFM_HOT static void voices_job(uint32_t arg)
{
    vwork_t *w = &work[1];
    uint32_t i, k;
    (void)arg;
    for (k = 0; k < (uint32_t)BLK; k++)
        w->out[0][0][k] = w->out[0][1][k] = w->out[1][0][k] = w->out[1][1][k] = 0.0f;
    for (i = 0; i < job_n; i++) {
        voice_t *v = job_v[i];
        voice_dsp(v, w, w->out[v->sc][0], w->out[v->sc][1]);
    }
}

static void fx_job(void)
{
    if (job_fx)
        fx_block(fx_in, scn[0].lc + S_SEND1, scn[1].lc + S_SEND1, fxo[0], fxo[1]);
}

/* the job as the second core runs it (flash code: it reaches the clock), timed for the CPU readout */
static void voices_job_timed(uint32_t arg)
{
    uint32_t t0 = tick_fn ? tick_fn() : 0u;
    SFM_FAR(voices_job)(arg);
    fx_job();
    if (tick_fn)
        c2_ticks += tick_fn() - t0;
}

/* the block's voices: every other one to the second core when there is one, the rest here; then their note changes */
static void voices_block(int fx)
{
    voice_t *mine[SFM_VOICES];
    uint32_t i, k, n = 0, nj = 0, t0;
    int two;
    for (i = 0; i < SFM_VOICES; i++)
        if (vo[i].on) {
            if (cpu2_run && (n + nj) & 1u)
                job_v[nj++] = &vo[i];
            else
                mine[n++] = &vo[i];
        }
    job_n = nj;
    job_fx = fx;
    two = (nj || fx) && cpu2_run && cpu2_run(voices_job_timed, 0);
    t0 = tick_fn ? tick_fn() : 0u;
    for (i = 0; i < n; i++)
        SFM_FAR(voice_dsp)(mine[i], &work[0], scn[mine[i]->sc].out[0], scn[mine[i]->sc].out[1]);
    if (tick_fn && n) {                 /* a voice's time, and each oscillator type's, this block */
        uint32_t all = tick_fn() - t0, osc = 0, c;
        for (k = 0; k < OT_N; k++) {
            if (ot_n[k]) {
                c = ot_tk[k] / ot_n[k];
                ot_pk[k] = c > ot_pk[k] ? c : ot_pk[k];
                osc += ot_tk[k];
            }
            ot_tk[k] = ot_n[k] = 0;
        }
        c = all > osc ? (all - osc) / n : 0u;
        vt_pk = c > vt_pk ? c : vt_pk;
        vt_sum += c, vt_blks++;
    }
    if (nj || fx) {
        uint32_t tw = tick_fn ? tick_fn() : 0u;
        if (!two || cpu2_wait()) {
            SFM_FAR(voices_job)(0);    /* it did not take the job, or dropped it: here */
            fx_job();
        }
        if (tick_fn)
            tw = tick_fn() - tw, bp_wait += tw, c1_wait += two ? tw : 0u;
    }
    if (nj) {
        for (k = 0; k < (uint32_t)BLK; k++) {
            scn[0].out[0][k] += work[1].out[0][0][k];
            scn[0].out[1][k] += work[1].out[0][1][k];
            scn[1].out[0][k] += work[1].out[1][0][k];
            scn[1].out[1][k] += work[1].out[1][1][k];
        }
    }
    for (i = 0; i < SFM_VOICES; i++)
        if (vo[i].on)
            voice_end(&vo[i]);
}

/* ================================================================ the scene's block */
static void scene_block(int sc)
{
    scene_t *s = &scn[sc];
    const uint8_t *fl = sfm_patch.fl + SFM_SC(sc);
    const uint16_t *dt = sfm_patch.dt + SFM_SC(sc);
    int i;
    scene_values(sc);
    if (s->lfo_on)
        for (i = 0; i < 6; i++)
            if (s->slfo_used >> i & 1)
                lfo_run(&s->lfo[i], s->lc + S_LFO + (6 + i) * L_N, fl + S_LFO + (6 + i) * L_N,
                        dt + S_LFO + (6 + i) * L_N, &sfm_patch.seq[sc][6 + i]);
    for (i = 0; i < BLK; i++)
        s->out[0][i] = s->out[1][i] = 0.0f;
}

/* the scene low cut (SurgeSynthesizer::process: a high pass at Q 0.4, one to four stages by its deform type) */
static void scene_lowcut(int sc)
{
    scene_t *s = &scn[sc];
    int stages, st, ch, k;
    float w, cs, sn, alpha, a0, b0, b1, a1, a2;
    if (sfm_patch.fl[SFM_SC(sc) + S_LOWCUT] & PF_DEACT)
        return;
    stages = 1 + (sfm_patch.dt[SFM_SC(sc) + S_LOWCUT] & 3);
    w = 440.0f * note_to_pitch(s->lc[S_LOWCUT]) * SFM_SR_INV;   /* (even far down: it takes DC away, as Surge's) */
    w = f_min(w, 0.45f);
    sn = f_sin_turn(w);
    cs = cos_turn_lo(w);
    alpha = sn / (2.0f * 0.4f);
    a0 = 1.0f / (1.0f + alpha);
    b0 = (1.0f + cs) * 0.5f * a0;
    b1 = -(1.0f + cs) * a0;
    a1 = -2.0f * cs * a0;
    a2 = (1.0f - alpha) * a0;
    for (st = 0; st < stages; st++)
        for (ch = 0; ch < 2; ch++) {
            float *z = s->hp[st][ch], *x = s->out[ch];
            for (k = 0; k < BLK; k++) { /* transposed direct form II */
                float in = x[k], y = b0 * in + z[0];
                z[0] = b1 * in - a1 * y + z[1];
                z[1] = b0 * in - a2 * y;
                x[k] = y;
            }
        }
}

/* ================================================================ the render */
/* A patch change while something sounds fades the output out over LD_BLKS blocks before the load (which cuts every
 * voice and starts the effects from silence: a cut would click), then back in. */
#define LD_BLKS 3
static int ld_out, ld_in;               /* blocks of fade-out before the load, of fade-in after it */
static float last_amp;                  /* the last block's loudest sample */

SFM_COLD static void do_load(void)
{
    const uint8_t *src = (const uint8_t *)load_req;
    uint8_t *dst = (uint8_t *)&sfm_patch;
    uint32_t i;
    for (i = 0; i < (uint32_t)sizeof sfm_patch; i++)
        dst[i] = src[i];
    all_off();
    pipe_clear();
    if (!wt_ready)
        wt_bytes = 0;
    for (i = 0; i < 6u; i++)            /* the tables sfm_poll built, or none */
        if (wt_ready)
            wtr[i / 3u][i % 3u] = wtb[i / 3u][i % 3u];
        else
            wtr[i / 3u][i % 3u].t = 0;
    fx_arena(ar_mem ? ar_mem + wt_bytes : 0, ar_bytes - wt_bytes);
    comb_on = 0;
    wt_ready = 0;
    park_req = 0;
    parked = 0;
    scn[0].last_key = scn[1].last_key = -1;
    for (i = 0; i < 12u; i++) {         /* the last patch's LFOs and keys say nothing in this one */
        float *o = scn[i / 6u].lfo[i % 6u].out;
        o[0] = o[1] = o[2] = 0.0f;
        scn[i / 6u].ksrc[i % 3u] = 0.0f;
    }
    prepare();
    arena_layout(1);
    load_req = 0;
    touched = 0;
    ld_gen++;
}

F_AI float out_knee(float x)            /* x up to 0.8; above it, 0.8 + 0.2 tanh((x - 0.8) / 0.2) (f_soft) */
{
    float a = f_abs(x);
    if (a <= 0.8f)
        return x;
    a = 0.8f + 0.2f * f_soft((a - 0.8f) * 5.0f);
    return x < 0.0f ? -a : a;
}

void sfm_render(int32_t *lr, uint32_t n, float gain)
{
    uint32_t at = 0, i;
    int fx_any_on, fx_was;
    if (!parked && !ld_out && (park_req || (load_req && wt_want(load_req)))) {
        if (last_amp < 1.0e-4f)         /* a park first (for the tables): at once when silent */
            park_now();
        else
            ld_out = LD_BLKS, ld_park = 1;
    } else if (load_req && !ld_out && !parked) {
        if (last_amp < 1.0e-4f)         /* silent: at once */
            do_load();
        else
            ld_out = LD_BLKS;
    }
    if (parked) {
        if (load_req && (wt_ready || !wt_want(load_req))) {
            do_load();
            ld_in = LD_BLKS;
        } else {                        /* silent, the notes let go of: the arena is the main loop's */
            for (i = 0; i < 2u * n; i++)
                lr[i] = 0;
            events(1);
            a_since += (float)n;
            last_amp = 0.0f;
            return;
        }
    }
    if (touched) {
        touched = 0;
        prepare();
        arena_layout(0);
    }
    if (!ld_out)                        /* (while a load waits, the notes wait for the new patch) */
        events(0);
    a_since += (float)n;                /* MIDI clock: the samples a tick, from those since the last ticks came */
    if (a_clk_n) {
        float t = a_since / (float)a_clk_n;
        if (t > 0.002f * SFM_SR && t < 0.2f * SFM_SR)
            a_tick_len += (t - a_tick_len) * 0.25f;
        a_since = 0.0f, a_clk_n = 0;
    } else if (a_since > SFM_SR)
        a_since = SFM_SR;
    {                                   /* the tempo: the MIDI clock's (24 ticks a beat) while it is followed and has
                                         * come, else TEMPO; the clock's last when it stops (CLOCK MIDI) */
        int ext = clk_ext() && a_clk_seen;
        float bpm = f_clamp(ext ? 60.0f * SFM_SR / (24.0f * a_tick_len) : (float)sfm_arp.bpm, 20.0f, 300.0f);
        t_bpm = bpm, t_ext = ext;
        sfm_tsr = bpm * (1.0f / 120.0f), sfm_tsr_inv = 120.0f / bpm;
    }
    while (at < n) {
        uint32_t m = n - at < (uint32_t)BLK ? n - at : (uint32_t)BLK;
        float vol = sfm_patch.v[G_VOLUME], g, f0 = 1.0f, df = 0.0f, amp = 0.0f;
        int sc, used[2] = { 0, 0 };
        uint32_t tb = tick_fn ? tick_fn() : 0u, tn;
        arp_block();
        seq_block();
        for (i = 0; i < SFM_VOICES; i++)
            if (vo[i].on)
                used[vo[i].sc] = 1;
        for (sc = 0; sc < 2; sc++)
            if (used[sc] || scn[sc].lfo_on)
                scene_block(sc);
        fx_mod_begin();
        for (i = 0; i < (uint32_t)ngroute; i++) {
            float x = groute[i].depth * scene_src(groute[i].idx >> 4 & 1, groute[i].src, groute[i].idx & 15);
            if (groute[i].local == G_VOLUME)
                vol += x;
            else
                fx_mod_add(groute[i].local, x);
        }
        if (tb)
            tn = tick_fn(), bp_sum[0] += tn - tb, tb = tn, bp_wait = 0;
        fx_was = fx_pend;               /* the block before's effects, beside this block's voices */
        voices_block(fx_was);
        if (tb)
            tn = tick_fn(), bp_sum[1] += tn - tb - bp_wait, bp_sum[2] += bp_wait, tb = tn;
        for (sc = 0; sc < 2; sc++)
            if (used[sc])
                scene_lowcut(sc);
        g = db_to_linear(vol);
        fx_any_on = fx_any();
        if (tb)
            tn = tick_fn(), bp_sum[3] += tn - tb, tb = tn;
        if (ld_out)                     /* the fade around a load */
            f0 = (float)ld_out * (1.0f / (float)LD_BLKS), df = -1.0f / (float)(LD_BLKS * BLK);
        else if (ld_in)
            f0 = (float)(LD_BLKS - ld_in) * (1.0f / (float)LD_BLKS), df = 1.0f / (float)(LD_BLKS * BLK);
        for (i = 0; i < m; i++) {
            float l, r, a;
            if (fx_was)                 /* (the block before's) */
                l = fxo[0][i], r = fxo[1][i];
            else
                l = dry[0][i], r = dry[1][i];
            l *= g * f0;
            r *= g * f0;
            f0 += df;
            a = f_max(f_abs(l), f_abs(r));
            if (a > amp)
                amp = a;
            /* Surge clips its output at full scale; linear below 0.8 (a soft clip at every level made chords
               intermodulate), a soft knee above it keeps the FM-1's converter clean */
            lr[2u * (at + i)] = (int32_t)(out_knee(l) * gain);
            lr[2u * (at + i) + 1u] = (int32_t)(out_knee(r) * gain);
        }
        if (tb)
            bp_sum[4] += tick_fn() - tb, bp_n++;
        {                               /* this block's sound, for the next: to the effects, or as it is */
            uint32_t k;
            for (k = 0; k < (uint32_t)BLK; k++) {
                float a0 = used[0] ? scn[0].out[0][k] : 0.0f, a1 = used[0] ? scn[0].out[1][k] : 0.0f;
                float b0 = used[1] ? scn[1].out[0][k] : 0.0f, b1 = used[1] ? scn[1].out[1][k] : 0.0f;
                if (fx_any_on)
                    fx_in[0][0][k] = a0, fx_in[0][1][k] = a1, fx_in[1][0][k] = b0, fx_in[1][1][k] = b1;
                else
                    dry[0][k] = a0 + b0, dry[1][k] = a1 + b1;
            }
            fx_pend = fx_any_on;
        }
        if (amp > peak)
            peak = amp;
        last_amp = amp;
        if (ld_in)
            ld_in--;
        if (ld_out && !--ld_out) {      /* faded out: the new patch, then back in; or parked */
            if (ld_park) {
                ld_park = 0;
                park_now();
                for (i = 2u * (at + m); i < 2u * n; i++)
                    lr[i] = 0;
                last_amp = 0.0f;
                return;
            }
            do_load();
            ld_in = LD_BLKS;
            events(0);
        }
        at += m;
    }
}

/* A first guess at a voice's cost, before the app has measured it (app.c vc_reset): % x 256 of a block, one core's
 * (with two, a pair's). From what the voice plays, weights measured on the FM-1 (PLAN.md S2): 3 % the voice itself,
 * 8 % an oscillator (Wavetable 10 %, another type 6 %) and 3.5 % each further unison voice, 2 % a filter (the ladder
 * 6 %). Muted oscillators are left out. The scenes a note plays: both in Dual, else the costlier. */
uint32_t sfm_voice_guess(void)
{
    int sc, i, sm = (int)sfm_patch.v[G_SCENEMODE];
    uint32_t c, sum = 0, worst = 0;
    for (sc = 0; sc < 2; sc++) {
        const float *b = sfm_patch.v + SFM_SC(sc);
        int anysolo = 0;
        for (i = 0; i < 6; i++)
            anysolo |= b[S_MIX + i * MX_N + MX_SOLO] > 0.5f;
        c = 3u * 256u;
        for (i = 0; i < 3; i++) {
            const float *m = b + S_MIX + i * MX_N, *o = b + S_OSC + i * O_N;
            int t = (int)o[O_TYPE], u = 1;
            if (anysolo ? m[MX_SOLO] < 0.5f : m[MX_MUTE] > 0.5f)
                continue;
            if (t == OT_CLASSIC || t == OT_MODERN || t == OT_SINE || SFM_OSC_TABLE(t) || t == OT_ALIAS)
                u = (int)o[O_P6];
            u = u < 1 ? 1 : u > (int)SFM_UNI ? (int)SFM_UNI : u;
            if (t == OT_WINDOW)         /* (a grain stream: about 6 % of a block on the FM-1; half that, as the
                                           limit learns the rest) */
                c += 3072u * (uint32_t)u;
            else if (t == OT_STRING)    /* (about 10 % of a block on the FM-1) */
                c += 3072u;
            else if (t == OT_TWIST)     /* (Plaits at 48 kHz, flash code, a block of 1 with the LPG: not measured) */
                c += 6144u;
            else
                c += (t == OT_WAVETABLE ? 2560u : t == OT_CLASSIC || t == OT_MODERN ? 2048u : 1536u) +
                     896u * (uint32_t)(u - 1);
        }
        for (i = 0; i < 2; i++) {
            int f = (int)b[S_FILT + i * F_N + F_TYPE];
            c += f == FT_NONE ? 0u : f == FT_LPMOOG ? 1536u : 512u;
        }
        sum += c;
        worst = c > worst ? c : worst;
    }
    return sm == SM_DUAL ? sum / 2u : worst;
}

int sfm_active(void)
{
    int i, n = 0;
    for (i = 0; i < (int)SFM_VOICES; i++)
        n += vo[i].on;
    return n;
}

float sfm_peak(void)
{
    float p = peak;
    peak = 0.0f;
    return p;
}

float sfm_slfo(int sc, int i)
{
    if (sc < 0 || sc > 1 || i < 0 || i > 5)
        return 0.0f;
    return scn[sc].lfo[i].out[0];
}
