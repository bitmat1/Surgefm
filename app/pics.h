/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The pictures of a patch's oscillators, filters, envelopes and LFOs, made with the engine's own code: 240 columns, each
 * a row of PIC_H (-1 none). Drawn by the FM-1's pages (ui.c) and the web editor (host/wasm/engine.c). */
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

/* the oscillator: two cycles of the engine's own oscillator; 1: a load is under way, ask again */
static int pic_osc(int sc, int o)
{
    static sfm_osc_t os;
    static float L[BLK], R[BLK], s[256], pv[O_N + 64];   /* (Alias's OSC MEM wave reads 64 values on) */
    static uint8_t pf[O_N], at8[256];
    static uint16_t pd[O_N];
    static sfm_wtr_t w;
    sfm_oscp_t q;
    int b, k, n = 0, at = SFM_SC(sc) + S_OSC + o * O_N;
    float pitch = 65.876f;              /* 367.5 Hz: two cycles in 240 samples */
    float peakv = 0.05f;
    uint32_t g = sfm_gen();
    /* a copy of the oscillator and its table, whole: the render may load another patch meanwhile (its table then
     * gone, the oscillator's type another; reading them as they change crashed the FM-1). A load under way: later */
    if (!sfm_loaded() || sfm_parked()) {
        return 1;
    }
    if ((int)sfm_patch.v[at + O_TYPE] == OT_STRING || (int)sfm_patch.v[at + O_TYPE] == OT_TWIST) {
        /* (String's strings and Twist's Plaits live in the arena, a voice's: none here) */
        for (k = 0; k < 240; k++)
            pic[k] = -1;
        return 0;
    }
    for (k = 0; k < O_N; k++)
        pf[k] = sfm_patch.fl[at + k], pd[k] = sfm_patch.dt[at + k];
    for (k = 0; k < O_N + 64; k++)
        pv[k] = at + k < SFM_NP ? sfm_patch.v[at + k] : 0.0f;
    for (k = 0; k < 256; k++)
        at8[k] = sfm_alias_tab(sc, o)[k];
    w = *sfm_wt(sc, o);
    if (g != sfm_gen() || !sfm_loaded()) {
        return 1;
    }
    q.p = pv, q.fl = pf, q.dt = pd, q.wt = &w, q.atab = at8, q.str = 0;
    q.mem[0] = (const uint8_t *)(sfm_patch.v + SFM_SC(sc)), q.mem[1] = (const uint8_t *)sfm_patch.seq[sc];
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
    return 0;
}

/* the filters: their responses at their cutoffs (no envelope), from a sweep of 2048 samples of impulse response */
static float ir[512] PLAT_POOL;
static void filt_resp(int scene, int f, int16_t *out)
{
    static sfm_filt_t ft;
    const float *sc = sfm_patch.v + SFM_SC(scene);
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
static void pic_env(int sc, int e)
{
    static sfm_env_t ev;
    const float *lc = sfm_patch.v + SFM_SC(sc) + S_ENV + e * E_N;
    const uint8_t *fl = sfm_patch.fl + SFM_SC(sc) + S_ENV + e * E_N;
    const uint16_t *dt = sfm_patch.dt + SFM_SC(sc) + S_ENV + e * E_N;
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
static void pic_lfo(int sc, int l)
{
    static sfm_lfo_t lf;
    const float *lc = sfm_patch.v + SFM_SC(sc) + S_LFO + l * L_N;
    const uint8_t *fl = sfm_patch.fl + SFM_SC(sc) + S_LFO + l * L_N;
    const uint16_t *dt = sfm_patch.dt + SFM_SC(sc) + S_LFO + l * L_N;
    const sfm_seq_t *sq = &sfm_patch.seq[sc][l];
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

