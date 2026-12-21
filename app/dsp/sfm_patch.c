/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's patch (sfm_patch.h): Surge XT's parameter names, defaults and patch-version fixes, from
 * src/common/SurgePatch.cpp (the constructor, load_xml) and the oscillators' handleStreamingMismatches, and the
 * compact form a preset is stored in. Surge XT is Copyright 2018-2024 its authors (and 2004-2018 Claes Johanson,
 * Vember Audio), GPL-3.0-or-later. */
#include "sfm_patch.h"
#include "sfm_aw.h"

/* ================================================================ names */
static const char *const g_names[] = {
    "volume_FX1", "volume_FX2", "volume_FX3", "volume_FX4", "volume", "scene_active", "scenemode", "splitkey",
    "fx_disable", "polylimit", "fx_bypass", "character"
};
static const char *const o_names[O_N] = {
    "type", "octave", "pitch", "param0", "param1", "param2", "param3", "param4", "param5", "param6", "keytrack",
    "retrigger", "startphase"
};
static const char *const mx_kind[MX_N] = { "level_", "mute_", "solo_", "route_" };
static const char *const mx_src[MX_NSRC] = { "o1", "o2", "o3", "ring12", "ring23", "noise" };
static const char *const f_names[F_N] = { "type", "subtype", "cutoff", "resonance", "envmod", "keytrack" };
static const char *const e_names[E_N] = {
    "attack", "attack_shape", "decay", "decay_shape", "sustain", "release", "release_shape", "mode"
};
static const char *const l_names[L_N] = {
    "shape", "rate", "phase", "magnitude", "deform", "trigmode", "unipolar", "delay", "attack", "hold", "decay",
    "sustain", "release"
};
/* the scene's single parameters, by number */
static const struct { uint16_t id; const char *name; } s_single[] = {
    { S_OCTAVE, "octave" }, { S_PITCH, "pitch" }, { S_PORTA, "portamento" },
    { S_POLYMODE, "polymode" }, { S_FM_SWITCH, "fm_switch" }, { S_FM_DEPTH, "fm_depth" }, { S_DRIFT, "drift" },
    { S_NOISECOL, "noisecol" }, { S_KTRKROOT, "ktrkroot" }, { S_VOLUME, "volume" }, { S_PAN, "pan" },
    { S_PAN2, "pan2" }, { S_SEND1, "send_fx_1" }, { S_SEND2, "send_fx_2" }, { S_SEND3, "send_fx_3" },
    { S_SEND4, "send_fx_4" }, { S_LEVEL_PFG, "level_pfg" }, { S_PBRANGE_UP, "pbrange_up" },
    { S_PBRANGE_DN, "pbrange_dn" }, { S_VCA_LEVEL, "vca_level" }, { S_VCA_VELSENSE, "vca_velsense" },
    { S_FEEDBACK, "feedback" }, { S_FB_CONFIG, "fb_config" }, { S_F_BALANCE, "f_balance" }, { S_LOWCUT, "lowcut" },
    { S_WS_TYPE, "ws_type" }, { S_WS_DRIVE, "ws_drive" }, { S_F2_OFFSET, "f2_cf_is_offset" },
    { S_F2_LINKRESO, "f2_link_resonance" }
};
#define NSINGLE ((int)(sizeof s_single / sizeof s_single[0]))

static int str_eq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}
/* a starts with b: the rest of a, or 0 */
static const char *str_pre(const char *a, const char *b)
{
    while (*b)
        if (*a++ != *b++)
            return 0;
    return a;
}
/* digits then '_': the number (base 0..), the rest in *rest; -1 when not */
static int str_num(const char *s, const char **rest)
{
    int n = 0, any = 0;
    while (*s >= '0' && *s <= '9')
        n = n * 10 + (*s++ - '0'), any = 1;
    if (!any || *s != '_')
        return -1;
    *rest = s + 1;
    return n;
}
static int find_in(const char *s, const char *const *t, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (str_eq(s, t[i]))
            return i;
    return -1;
}

static int scene_find(const char *s)
{
    const char *r;
    int i, k;
    for (i = 0; i < NSINGLE; i++)
        if (str_eq(s, s_single[i].name))
            return s_single[i].id;
    if ((r = str_pre(s, "osc")) && (i = str_num(r, &r)) >= 1 && i <= 3 && (k = find_in(r, o_names, O_N)) >= 0)
        return S_OSC + (i - 1) * O_N + k;
    if ((r = str_pre(s, "filter")) && (i = str_num(r, &r)) >= 1 && i <= 2 && (k = find_in(r, f_names, F_N)) >= 0)
        return S_FILT + (i - 1) * F_N + k;
    if ((r = str_pre(s, "env")) && (i = str_num(r, &r)) >= 1 && i <= 2 && (k = find_in(r, e_names, E_N)) >= 0)
        return S_ENV + (i - 1) * E_N + k;
    if ((r = str_pre(s, "lfo")) && (i = str_num(r, &r)) >= 0 && i < 12 && (k = find_in(r, l_names, L_N)) >= 0)
        return S_LFO + i * L_N + k;
    for (k = 0; k < MX_N; k++)
        if ((r = str_pre(s, mx_kind[k])) && (i = find_in(r, mx_src, MX_NSRC)) >= 0)
            return S_MIX + i * MX_N + k;
    return -1;
}

int sfm_param_find(const char *name)
{
    const char *r;
    int i, k;
    if ((name[0] == 'a' || name[0] == 'b') && name[1] == '_') {
        k = scene_find(name + 2);
        return k < 0 ? -1 : SFM_SC(name[0] - 'a') + k;
    }
    for (i = 0; i < (int)(sizeof g_names / sizeof g_names[0]); i++)
        if (str_eq(name, g_names[i]))
            return i;
    if ((r = str_pre(name, "fx")) && (i = str_num(r, &r)) >= 1 && i <= 16) {
        if (str_eq(r, "type"))
            return G_FX + (i - 1) * FX_N + FX_TYPE;
        if (r[0] == 'p' && r[1] >= '0' && r[1] <= '9') {
            k = r[1] - '0';
            if (r[2] >= '0' && r[2] <= '9')
                k = k * 10 + r[2] - '0', r++;
            if (!r[2] && k < 12)
                return G_FX + (i - 1) * FX_N + FX_P0 + k;
        }
    }
    return -1;
}

static void put(char **o, char *end, const char *s)
{
    while (*s && *o < end)
        *(*o)++ = *s++;
}
static void put_num(char **o, char *end, int n)
{
    char b[8];
    int i = 0;
    if (n >= 10)
        b[i++] = (char)('0' + n / 10);
    b[i++] = (char)('0' + n % 10);
    b[i] = 0;
    put(o, end, b);
}

void sfm_param_name(int id, char *out, int n)
{
    char *o = out, *end = out + n - 1;
    int s, i;
    if (id < 0 || id >= SFM_NP) {
        put(&o, end, "?");
    } else if (id < G_FX) {
        put(&o, end, g_names[id]);
    } else if (id < G_N) {
        put(&o, end, "fx");
        put_num(&o, end, (id - G_FX) / FX_N + 1);
        i = (id - G_FX) % FX_N;
        if (i == FX_TYPE)
            put(&o, end, "_type");
        else
            put(&o, end, "_p"), put_num(&o, end, i - FX_P0);
    } else {
        s = (id - G_N) % S_N;
        put(&o, end, id < SC_B ? "a_" : "b_");
        for (i = 0; i < NSINGLE; i++)
            if (s_single[i].id == s) {
                put(&o, end, s_single[i].name);
                break;
            }
        if (i == NSINGLE) {
            if (s >= S_LFO) {
                put(&o, end, "lfo"), put_num(&o, end, (s - S_LFO) / L_N), put(&o, end, "_");
                put(&o, end, l_names[(s - S_LFO) % L_N]);
            } else if (s >= S_ENV) {
                put(&o, end, "env"), put_num(&o, end, (s - S_ENV) / E_N + 1), put(&o, end, "_");
                put(&o, end, e_names[(s - S_ENV) % E_N]);
            } else if (s >= S_FILT) {
                put(&o, end, "filter"), put_num(&o, end, (s - S_FILT) / F_N + 1), put(&o, end, "_");
                put(&o, end, f_names[(s - S_FILT) % F_N]);
            } else if (s >= S_MIX) {
                put(&o, end, mx_kind[(s - S_MIX) % MX_N]);
                put(&o, end, mx_src[(s - S_MIX) / MX_N]);
            } else if (s >= S_OSC) {
                put(&o, end, "osc"), put_num(&o, end, (s - S_OSC) / O_N + 1), put(&o, end, "_");
                put(&o, end, o_names[(s - S_OSC) % O_N]);
            }
        }
    }
    *o = 0;
}

int sfm_param_is_int(int id)
{
    int s, k;
    if (id < G_N) {
        if (id < G_VOLUME + 1)
            return 0;
        if (id < G_FX)
            return 1;
        return (id - G_FX) % FX_N == FX_TYPE;
    }
    s = (id - G_N) % S_N;
    switch (s) {
    case S_OCTAVE: case S_POLYMODE: case S_FM_SWITCH: case S_KTRKROOT: case S_PBRANGE_UP: case S_PBRANGE_DN:
    case S_FB_CONFIG: case S_WS_TYPE: case S_F2_OFFSET: case S_F2_LINKRESO:
        return 1;
    default:
        break;
    }
    if (s >= S_LFO) {
        k = (s - S_LFO) % L_N;
        return k == L_SHAPE || k == L_TRIG || k == L_UNI;
    }
    if (s >= S_ENV) {
        k = (s - S_ENV) % E_N;
        return k == E_AS || k == E_DS || k == E_RS || k == E_MODE;
    }
    if (s >= S_FILT && s < S_FILT + 2 * F_N) {
        k = (s - S_FILT) % F_N;
        return k == F_TYPE || k == F_SUBTYPE;
    }
    if (s >= S_MIX && s < S_LEVEL_PFG)
        return (s - S_MIX) % MX_N != MX_LEVEL;
    if (s >= S_OSC && s < S_POLYMODE) {
        k = (s - S_OSC) % O_N;
        return k == O_TYPE || k == O_OCTAVE || k == O_KEYTRACK || k == O_RETRIGGER;
    }
    return 0;
}

/* ================================================================ defaults (Surge's Init Saw) */
static void scene_init(sfm_patch_t *p, int sc)
{
    float *v = p->v + SFM_SC(sc);
    int i, k;
    v[S_OCTAVE] = 0.0f;
    v[S_PITCH] = 0.0f;
    v[S_PORTA] = -8.0f;
    for (i = 0; i < 3; i++) {
        float *o = v + S_OSC + i * O_N;
        static const float od[O_N] = { 0, 0, 0, 0, 0.5f, 0.5f, 0, 0, 0.1f, 1, 1, 0, 0 };
        for (k = 0; k < O_N; k++)
            o[k] = od[k];
    }
    v[S_POLYMODE] = PM_POLY;
    v[S_FM_SWITCH] = FM_OFF;
    v[S_FM_DEPTH] = -24.0f;
    v[S_DRIFT] = 0.0f;
    v[S_NOISECOL] = 0.0f;
    v[S_KTRKROOT] = 60.0f;
    v[S_VOLUME] = 0.890899f;
    v[S_PAN] = 0.0f;
    v[S_PAN2] = 1.0f;
    for (i = 0; i < MX_NSRC; i++) {
        float *m = v + S_MIX + i * MX_N;
        m[MX_LEVEL] = 1.0f;
        m[MX_MUTE] = i == MX_O1 ? 0.0f : 1.0f;
        m[MX_SOLO] = 0.0f;
        m[MX_ROUTE] = 1.0f;
    }
    v[S_LEVEL_PFG] = 0.0f;
    v[S_PBRANGE_UP] = 2.0f;
    v[S_PBRANGE_DN] = 2.0f;
    v[S_VCA_LEVEL] = 0.0f;
    v[S_VCA_VELSENSE] = 0.0f;
    v[S_FEEDBACK] = 0.0f;
    v[S_FB_CONFIG] = FB_WIDE;           /* Surge's default, as Init Saw has it */
    v[S_F_BALANCE] = 0.0f;
    v[S_LOWCUT] = -72.0f;
    v[S_WS_TYPE] = WS_NONE;
    v[S_WS_DRIVE] = 0.0f;
    for (i = 0; i < 2; i++) {
        float *f = v + S_FILT + i * F_N;
        f[F_TYPE] = FT_NONE;
        f[F_SUBTYPE] = 0.0f;
        f[F_CUTOFF] = 3.0f;
        f[F_RESO] = 0.0f;
        f[F_ENVMOD] = 0.0f;
        f[F_KEYTRACK] = 0.0f;
    }
    v[S_F2_OFFSET] = 0.0f;
    v[S_F2_LINKRESO] = 0.0f;
    for (i = 0; i < 2; i++) {
        float *e = v + S_ENV + i * E_N;
        e[E_A] = -8.0f;
        e[E_AS] = 1.0f;
        e[E_D] = -2.0f;
        e[E_DS] = 1.0f;
        e[E_S] = 1.0f;
        e[E_R] = -5.0f;
        e[E_RS] = 2.0f;
        e[E_MODE] = 0.0f;
    }
    for (i = 0; i < 12; i++) {
        float *l = v + S_LFO + i * L_N;
        static const float ld[L_N] = { LT_SINE, 0, 0, 1, 0, LM_KEYTRIGGER, 0, -8, -8, -8, 0, 1, 5 };
        for (k = 0; k < L_N; k++)
            l[k] = ld[k];
    }
    for (i = 0; i < 12; i++) {
        sfm_seq_t *q = &p->seq[sc][i];
        for (k = 0; k < 16; k++)
            q->steps[k] = 0.0f;
        q->loop_start = 0;
        q->loop_end = 15;
        q->trigmask = 0;
        q->trigmask_hi = 0;
    }
    p->mono_prio[sc] = 1;
    p->mono_env[sc] = 0;
}

void sfm_patch_init(sfm_patch_t *p)
{
    uint8_t *b = (uint8_t *)p;
    uint32_t i;
    for (i = 0; i < sizeof *p; i++)
        b[i] = 0;
    p->v[G_VOLUME_FX1] = p->v[G_VOLUME_FX2] = p->v[G_VOLUME_FX3] = p->v[G_VOLUME_FX4] = 1.0f;
    p->v[G_VOLUME] = -2.025745f;
    p->v[G_SPLITKEY] = 60.0f;
    p->v[G_POLYLIMIT] = 16.0f;
    p->v[G_CHARACTER] = 1.0f;
    scene_init(p, 0);
    scene_init(p, 1);
    for (i = 0; i < 6; i++)
        sfm_alias_amps(0, 16, p->alias_amp[i / 3][i % 3]);   /* (Surge's init_extra_config: 1 / (h + 1)) */
    p->revision = 31;
    for (i = 0; i < 8; i++)
        p->macro_label[i][0] = '-';
    {
        const char *n = "Init Saw", *c = "Templates";
        for (i = 0; n[i]; i++)
            p->name[i] = n[i];
        for (i = 0; c[i]; i++)
            p->category[i] = c[i];
    }
}

/* ================================================================ patch-version fixes (SurgePatch::load_xml) */
static float f_sqrt_s(float x)          /* Newton: only at load, so no fmath dependency here */
{
    float r = x > 1.0f ? x : 1.0f;
    int i;
    if (x <= 0.0f)
        return 0.0f;
    for (i = 0; i < 20; i++)
        r = 0.5f * (r + x / r);
    return r;
}
static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

void sfm_alias_amps(const float *data, int n, int8_t amp[16])
{
    float d[16], norm = 0.0f;
    int h;
    for (h = 0; h < 16; h++) {
        d[h] = data && h < n ? data[h] : 1.0f / (float)(h + 1);   /* past n: the defaults stay (Surge) */
        norm += d[h] * d[h];
    }
    norm = norm > 0.0f ? 127.0f / f_sqrt_s(norm) : 0.0f;
    for (h = 0; h < 16; h++)
        amp[h] = (int8_t)(int)clampf(d[h] * norm, -127.0f, 127.0f);   /* (Surge's int8 conversion truncates) */
}

/* Surge's fu_type_sv14: filter numbers before revision 15 */
enum { F14_NONE, F14_LP12, F14_LP24, F14_LPMOOG, F14_HP12, F14_HP24, F14_BP12, F14_NOTCH12, F14_COMB, F14_SNH,
       F14_VINTAGELADDER, F14_OBXD_2POLE, F14_OBXD_4POLE, F14_K35_LP, F14_K35_HP, F14_DIODE, F14_CW_LP, F14_CW_HP,
       F14_CW_N, F14_CW_BP };

void sfm_patch_migrate(sfm_patch_t *p)
{
    int rev = p->revision, sc, i;
    for (sc = 0; sc < 2; sc++) {
        float *v = p->v + SFM_SC(sc);
        uint8_t *fl = p->fl + SFM_SC(sc);
        uint16_t *dt = p->dt + SFM_SC(sc);
        if (rev < 1)
            for (i = 0; i < 2; i++) {
                float *a = &v[S_ENV + i * E_N + E_AS];
                *a = clampf(*a + 1.0f, 0.0f, 2.0f);
            }
        if (rev < 2)
            for (i = 0; i < 12; i++)
                v[S_LFO + i * L_N + L_SUSTAIN] = v[S_LFO + i * L_N + L_DECAY] >= 5.0f ? 1.0f : 0.0f;
        for (i = 0; i < 2; i++) {
            float *f = v + S_FILT + i * F_N;
            int t = (int)f[F_TYPE];
            if (rev < 3) {
                if (t == F14_LPMOOG)
                    f[F_SUBTYPE] = 3.0f;
                else if (t == F14_COMB)
                    f[F_SUBTYPE] = 1.0f;
                else if (t == F14_SNH)
                    f[F_TYPE] = F14_COMB, f[F_SUBTYPE] = 3.0f;
            }
            if (rev == 3 && t == F14_SNH)
                f[F_TYPE] = F14_COMB, f[F_SUBTYPE] += 2.0f;
        }
        if (rev < 5 && (int)v[S_FB_CONFIG] == FB_STEREO)
            v[S_PAN] = -1.0f, v[S_PAN2] = 1.0f;
        if (rev < 6)
            for (i = 0; i < 2; i++) {
                float *f = v + S_FILT + i * F_N;
                int t = (int)f[F_TYPE];
                if (t == F14_LP12 || t == F14_HP12 || t == F14_BP12) {
                    float r = f[F_RESO], q = 1.0f - 0.99f * clampf(1.0f - (1.0f - r) * (1.0f - r), 0.0f, 1.0f);
                    f[F_RESO] = 1.0f - f_sqrt_s(1.0f - (1.0f - q) / 1.05f);
                } else if (t == F14_LP24 || t == F14_HP24) {
                    f[F_RESO] *= 0.99f / 1.05f;
                }
            }
        if (rev < 8) {
            for (i = 0; i < 2; i++) {
                float *f = v + S_FILT + i * F_N;
                int t = (int)f[F_TYPE];
                if (t == F14_LP12 || t == F14_HP12 || t == F14_BP12 || t == F14_LP24 || t == F14_HP24)
                    f[F_SUBTYPE] = rev < 6 ? ST_STANDARD : ST_DRIVEN;
                else if (t == F14_NOTCH12)
                    f[F_SUBTYPE] = 1.0f;
            }
            if ((int)v[S_FB_CONFIG] == FB_STEREO) {
                float p1 = v[S_PAN], p2 = v[S_PAN2];
                v[S_PAN] = (p1 + p2) * 0.5f;
                v[S_PAN2] = (p2 - p1) * 0.5f;
            }
        }
        if (rev < 15) {
            p->mono_prio[sc] = 0;       /* (NOTE_ON_LATEST_RETRIGGER_HIGHEST, as Surge) */
            for (i = 0; i < 2; i++) {
                float *f = v + S_FILT + i * F_N;
                int t = (int)f[F_TYPE], st = (int)f[F_SUBTYPE];
                switch (t) {
                case F14_OBXD_2POLE: {
                    static const uint8_t nt[4] = { FT_OBXD_2POLE_LP, FT_OBXD_2POLE_BP, FT_OBXD_2POLE_HP,
                                                   FT_OBXD_2POLE_N };
                    f[F_TYPE] = nt[st % 4];
                    f[F_SUBTYPE] = st < 4 ? 0.0f : 1.0f;
                    break;
                }
                case F14_BP12:
                    if (st >= 3 && st < 6)
                        f[F_TYPE] = FT_BP24, f[F_SUBTYPE] = (float)(st - 3);
                    break;
                case F14_NOTCH12:
                    if (st >= 2 && st < 4)
                        f[F_TYPE] = FT_NOTCH24, f[F_SUBTYPE] = (float)(st - 2);
                    break;
                case F14_COMB:
                    if (st >= 2)
                        f[F_TYPE] = FT_COMB_NEG, f[F_SUBTYPE] = (float)(st - 2);
                    else
                        f[F_TYPE] = FT_COMB_POS;
                    break;
                default:
                    break;      /* the others kept their numbers */
                }
            }
        }
        if (rev < 20)
            p->mono_env[sc] = 0;
        if (rev <= 21) {
            dt[S_MIX + MX_RING12 * MX_N + MX_LEVEL] = 0;
            dt[S_MIX + MX_RING23 * MX_N + MX_LEVEL] = 0;
            fl[S_VOLUME] &= (uint8_t)~PF_DEACT;
        }
        if (rev <= 22)
            dt[S_ENV + E_R] = dt[S_ENV + E_N + E_R] = 0;
        if (rev <= 25)
            for (i = 0; i < 12; i++)
                if (fl[S_LFO + i * L_N + L_MAG] & PF_EXT)
                    v[S_LFO + i * L_N + L_MAG] = v[S_LFO + i * L_N + L_MAG] * 2.0f - 1.0f;
        if (rev <= 26)                  /* bp12 Clean / Driven became the Legacy subtypes (SurgePatch.cpp) */
            for (i = 0; i < 2; i++) {
                float *f = v + S_FILT + i * F_N;
                if ((int)f[F_TYPE] == FT_BP12 && ((int)f[F_SUBTYPE] == ST_CLEAN || (int)f[F_SUBTYPE] == ST_DRIVEN))
                    f[F_SUBTYPE] = (int)f[F_SUBTYPE] == ST_CLEAN ? 4.0f : 3.0f;
            }
        for (i = 0; i < 3; i++) {
            float *o = v + S_OSC + i * O_N;
            int t = (int)o[O_TYPE];
            uint8_t *ofl = fl + S_OSC + i * O_N;
            uint16_t *odt = dt + S_OSC + i * O_N;
            if (rev <= 27 && t == OT_SINE) {
                int shp = (int)o[O_P0];
                if (shp >= 1 && shp <= 7 && (shp & 1))
                    o[O_P0] = (float)(int)((shp - 1) / 2 + 28);
            }
            /* the oscillators' own fixes (handleStreamingMismatches) */
            if (t == OT_SINE) {
                if (rev <= 9)
                    o[O_P0] = 0.0f;
                if (rev <= 10)
                    o[O_P1] = 0.0f, o[O_P2] = 0.0f;
                if (rev <= 12) {
                    o[O_P3] = -72.0f, ofl[O_P3] |= PF_DEACT;
                    o[O_P4] = 70.0f, ofl[O_P4] |= PF_DEACT;
                }
            } else if (t == OT_FM2) {
                if (rev <= 15)
                    o[O_RETRIGGER] = 1.0f;
                if (rev <= 21)
                    odt[O_P6] = 0;
                if (rev <= 23)
                    ofl[O_P4] &= (uint8_t)~PF_EXT;
            } else if (t == OT_FM3) {
                if (rev <= 13)
                    ofl[O_P1] &= (uint8_t)~PF_ABS, ofl[O_P3] &= (uint8_t)~PF_ABS;
                if (rev <= 15)
                    o[O_RETRIGGER] = 1.0f;
                if (rev <= 21)
                    ofl[O_P5] &= (uint8_t)~PF_EXT, odt[O_P6] = 0;
            } else if (t == OT_WAVETABLE) { /* WavetableOscillator.cpp */
                if (rev <= 16)
                    ofl[O_P0] |= PF_EXT;
                if (rev <= 25)
                    odt[O_P0] = 0;          /* XT_134_EARLIER: the morph steps between frames */
            } else if (t == OT_STRING) {  /* StringOscillator.cpp handleStreamingMismatches */
                if (rev <= 18)
                    odt[O_P1] = 2u | 32u, odt[O_P6] = 64u, ofl[O_P2] &= (uint8_t)~PF_EXT,
                    ofl[O_P3] &= (uint8_t)~PF_EXT;
            } else if (t == OT_SHNOISE) { /* SampleAndHoldOscillator.cpp handleStreamingMismatches */
                if (rev <= 12)
                    o[O_P2] = -60.0f, ofl[O_P2] |= PF_DEACT, o[O_P3] = 70.0f, ofl[O_P3] |= PF_DEACT;
            } else if (t == OT_WINDOW) {  /* WindowOscillator.cpp handleStreamingMismatches */
                if (rev <= 12)
                    o[O_P3] = -60.0f, ofl[O_P3] |= PF_DEACT, o[O_P4] = 70.0f, ofl[O_P4] |= PF_DEACT;
                if (rev <= 15 && (int)o[O_P6] == 1)
                    o[O_RETRIGGER] = 1.0f;
            } else if (t == OT_MODERN) {
                if (rev <= 29)
                    ofl[O_P0] &= (uint8_t)~PF_DEACT, ofl[O_P1] &= (uint8_t)~PF_DEACT,
                    ofl[O_P2] &= (uint8_t)~PF_DEACT;
            }
        }
    }
    /* the effects' own fixes (each Surge effect's handleStreamingMismatches: DelayEffect.cpp, Reverb1Effect.cpp,
     * PhaserEffect.cpp with sst-effects' Phaser.h remap, DistortionEffect.cpp, ConditionerEffect.cpp,
     * ChorusEffectImpl.h, RotarySpeakerEffect.cpp, RingModulatorEffect.cpp, WaveShaperEffect.cpp) */
    for (i = 0; i < 16; i++) {
        float *x = p->v + G_FX + i * FX_N + FX_P0;
        uint8_t *xf = p->fl + G_FX + i * FX_N + FX_P0;
        uint16_t *xd = p->dt + G_FX + i * FX_N + FX_P0;
        switch ((int)p->v[G_FX + i * FX_N + FX_TYPE]) {
        case 1:                         /* delay */
            if (rev <= 15)
                xf[4] &= (uint8_t)~PF_DEACT, xf[5] &= (uint8_t)~PF_DEACT, xf[1] &= (uint8_t)~PF_DEACT;
            if (rev <= 17)
                xd[2] = 1;
            if (rev <= 18)
                xf[2] &= (uint8_t)~PF_EXT;
            if (rev <= 21)
                xf[3] &= (uint8_t)~PF_EXT, xf[7] &= (uint8_t)~PF_EXT;
            break;
        case 2:                         /* reverb 1 */
            if (rev <= 15)
                xf[5] &= (uint8_t)~PF_DEACT, xf[8] &= (uint8_t)~PF_DEACT;
            break;
        case 3:                         /* phaser */
            if (rev <= 13)
                x[8] = 4.0f, x[7] = 0.0f;
            if (rev <= 15)
                x[10] = 1.0f, xf[3] &= (uint8_t)~PF_DEACT;
            if (rev <= 17)
                x[11] = 0.0f, xf[11] |= PF_DEACT;
            if (rev < 30) {             /* the waves reordered: noise and S&H 3, 4 -> 5, 6 (stereo on); square 5 -> 4 */
                int w = (int)x[10];
                if (w == 3 || w == 4)
                    x[10] = (float)(w + 2), x[5] = 1.0f;
                else if (w == 5)
                    x[10] = 4.0f;
            }
            x[8] = clampf(x[8], 1.0f, 16.0f);
            break;
        case 5:                         /* distortion */
            if (rev <= 11)
                x[11] = 0.0f, xf[0] &= (uint8_t)~PF_EXT, xf[6] &= (uint8_t)~PF_EXT;
            if (rev <= 15)
                xf[3] &= (uint8_t)~PF_DEACT, xf[9] &= (uint8_t)~PF_DEACT;
            break;
        case 6:                         /* EQ (ParametricEQ3BandEffect.cpp) */
            if (rev <= 12)
                x[10] = 1.0f;           /* its mix came then: left at 0 the EQ is not heard */
            if (rev <= 15)
                xf[0] &= (uint8_t)~PF_DEACT, xf[3] &= (uint8_t)~PF_DEACT, xf[6] &= (uint8_t)~PF_DEACT;
            break;
        case 8:                         /* conditioner */
            if (rev <= 15)
                xf[0] &= (uint8_t)~PF_DEACT, xf[1] &= (uint8_t)~PF_DEACT;
            if (rev <= 16)
                x[8] = -60.0f, xf[8] |= PF_DEACT;
            break;
        case 9:                         /* chorus */
            if (rev <= 15)
                xf[4] &= (uint8_t)~PF_DEACT, xf[5] &= (uint8_t)~PF_DEACT;
            break;
        case FXT_ROTARY:
            if (rev <= 12)
                x[3] = 0.7f, x[4] = 0.0f, xf[4] |= PF_DEACT, x[5] = 0.0f, x[6] = 1.0f, x[7] = 1.0f;
            break;
        case FXT_COMBULATOR:            /* (CombulatorEffect.cpp) */
            if (rev <= 17)
                xf[5] &= (uint8_t)~PF_DEACT;
            if (rev <= 20)
                xf[2] &= (uint8_t)~PF_EXT, xf[3] &= (uint8_t)~PF_EXT;
            break;
        case FXT_RINGMOD:
            if (rev <= 15)
                xf[6] &= (uint8_t)~PF_DEACT, xf[7] &= (uint8_t)~PF_DEACT;
            break;
        case FXT_WAVESHAPER:
            if (rev < 27)
                xf[4] &= (uint8_t)~PF_EXT, xf[7] &= (uint8_t)~PF_EXT;
            break;
        default:
            break;
        }
    }
    if (rev < 10)
        p->v[G_CHARACTER] = 0.0f;
    if (rev <= 15 && (int)p->v[G_POLYLIMIT] == 8)
        p->v[G_POLYLIMIT] = 16.0f;
    p->revision = 31;
}

int sfm_osc_heard(const sfm_patch_t *p, int sc, int o)
{
    const float *v = p->v + SFM_SC(sc);
    if ((int)p->v[G_SCENEMODE] == SM_SINGLE && sc != (int)p->v[G_SCENE_ACTIVE])
        return 0;
    return v[S_MIX + o * MX_N + MX_MUTE] < 0.5f && v[S_MIX + o * MX_N + MX_LEVEL] > 0.0f;
}

/* what SurgeFM cannot play as Surge does */
void sfm_patch_limits(sfm_patch_t *p)
{
    int sc, i, lim = 0;
    int scenes = (int)p->v[G_SCENEMODE] == SM_SINGLE ? 1 : 2;
    for (sc = 0; sc < 2; sc++) {
        const float *v = p->v + SFM_SC(sc);
        if (scenes == 1 && sc != (int)p->v[G_SCENE_ACTIVE] && sc != 0)
            continue;
        for (i = 0; i < 3; i++) {
            const float *o = v + S_OSC + i * O_N;
            int t = (int)o[O_TYPE];
            if (v[S_MIX + i * MX_N + MX_MUTE] > 0.5f)
                continue;
            if (SFM_OSC_TABLE(t) && !p->wt[sc][i].crc)
                lim |= LIM_WAVETABLE;       /* (a wavetable without its table, which is not kept: a saw stands in) */
            if (SFM_OSC_TABLE(t) && p->wt[sc][i].crc && o[O_P6] > 4.0f)
                lim |= LIM_UNISON;
            else if (t != OT_CLASSIC && t != OT_SINE && t != OT_FM2 && t != OT_FM3 && t != OT_MODERN &&
                     t != OT_SHNOISE && t != OT_WAVETABLE && t != OT_ALIAS && t != OT_WINDOW && t != OT_STRING &&
                     t != OT_TWIST)
                lim |= LIM_OSC;
            if (t == OT_TWIST && (int)o[O_P0] == 5)
                lim |= LIM_OSC;             /* (Twist's wavetable engine: Plaits' waves are not kept, its first stands in) */
            if (t == OT_STRING && (int)o[O_P0] == 15)
                lim |= LIM_OSC;             /* (String excited by scene A: not played, the string stays silent) */
            if ((t == OT_CLASSIC || t == OT_MODERN || t == OT_SINE || t == OT_ALIAS) && o[O_P6] > 4.0f)
                lim |= LIM_UNISON;
        }
        for (i = 0; i < 2; i++) {
            int t = (int)v[S_FILT + i * F_N + F_TYPE];
            if (t != FT_NONE && t != FT_LP12 && t != FT_LP24 && t != FT_LPMOOG && t != FT_HP12 && t != FT_HP24 &&
                t != FT_BP12 && t != FT_BP24 && t != FT_NOTCH12 && t != FT_NOTCH24 && t != FT_APF &&
                t != FT_COMB_POS && t != FT_COMB_NEG && t != FT_SNH)
                lim |= LIM_FILTER;
        }
        if ((int)v[S_WS_TYPE] > WS_DIGITAL)
            lim |= LIM_WS;
        for (i = 0; i < 12; i++) {
            int t = (int)v[S_LFO + i * L_N + L_SHAPE];
            if (t == LT_MSEG || t == LT_FORMULA)
                lim |= LIM_LFO;
        }
    }
    for (i = 0; i < 16; i++)
        if ((int)p->v[G_FX + i * FX_N] != 0 && !((int)p->v[G_FX_DISABLE] >> i & 1) &&
            (!sfm_fx_played((int)p->v[G_FX + i * FX_N]) ||
             ((int)p->v[G_FX + i * FX_N] == FXT_AIRWIN && !sfm_aw_known((int)p->v[G_FX + i * FX_N + FX_P0]))))
            lim |= LIM_FX;              /* an effect SurgeFM does not play yet (or an Airwindows algorithm) */
    if ((int)p->v[G_POLYLIMIT] > 8)
        lim |= 0;                       /* the FM-1 plays 8 voices: not flagged, every patch would be */
    p->limited = (uint16_t)lim;
}

/* ================================================================ the stored form
 * "SFP1", u16 total, name, category (zero-ended), then records:
 *   0x01 key(u16) value(f32)           a value that differs from the default
 *   0x02 key(u16) flags(u8) dt(u16)    flags / deform type that differ
 *   0x03 dst(u16) src scene idx muted (u8 each) depth(f32)
 *   0x04 scene lfo(u8 u8) loop_start loop_end (i8 i8) trigmask(u32) trigmask_hi(u16) then 16 x i16 steps (43 B)
 *   0x05 i(u8) value(f32) bipolar(u8) label(12)   a macro
 *   0x06 limited(u16) mono_prio[2] mono_env[2]
 *   0x07 key(u16) value(i8)            a value that is a small whole number
 *   0x08 step(u8) value(i8), 0x09 step(u8) value(f32)   the same, the key as a step up from the last value record's
 *   0x0A scene*3+osc(u8) crc(u32) size frames flags(u16 each) off(u32)   an oscillator's wavetable
 *   0x0B scene*3+osc(u8) 16 x amp(i8)  the Alias oscillator's partials that differ from the default
 *   0x0C n(u8) author(n bytes, then 0)  who made it (Surge's meta "author")
 *   0x00 end */
static void w8(uint8_t **o, uint32_t v) { *(*o)++ = (uint8_t)v; }
static void w16(uint8_t **o, uint32_t v) { w8(o, v & 0xFF); w8(o, v >> 8); }
static void w32(uint8_t **o, uint32_t v) { w16(o, v & 0xFFFF); w16(o, v >> 16); }
static void wf(uint8_t **o, float f)
{
    union { float f; uint32_t u; } u;
    u.f = f;
    w32(o, u.u);
}
static uint32_t r16(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8; }
static uint32_t r32(const uint8_t *b) { return r16(b) | r16(b + 2) << 16; }
static float rf(const uint8_t *b)
{
    union { float f; uint32_t u; } u;
    u.u = r32(b);
    return u.f;
}

/* the defaults, made once (a patch is large: no copy on the stack) */
static sfm_patch_t def;
static int def_ok;
static const sfm_patch_t *defaults(void)
{
    if (!def_ok) {
        sfm_patch_init(&def);
        def_ok = 1;
    }
    return &def;
}

const sfm_patch_t *sfm_patch_defaults(void) { return defaults(); }

uint32_t sfm_patch_pack(const sfm_patch_t *p, uint8_t *out, uint32_t n)
{
    const sfm_patch_t *d = defaults();
    uint8_t *o = out, *end = out + n;
    int i, k, sc, prev = -1000;
    if (n < 64)
        return 0;
    w8(&o, 'S'), w8(&o, 'F'), w8(&o, 'P'), w8(&o, '1');
    w16(&o, 0);
    for (i = 0; i < 31 && p->name[i]; i++)
        w8(&o, (uint8_t)p->name[i]);
    w8(&o, 0);
    for (i = 0; i < 23 && p->category[i]; i++)
        w8(&o, (uint8_t)p->category[i]);
    w8(&o, 0);
#define ROOM(x) if (o + (x) + 1 > end) return 0
    ROOM(9);
    w8(&o, 6), w16(&o, p->limited), w8(&o, p->mono_prio[0]), w8(&o, p->mono_prio[1]), w8(&o, p->mono_env[0]),
        w8(&o, p->mono_env[1]);
    for (i = 0; i < SFM_NP; i++) {
        if (p->v[i] != d->v[i]) {
            float v = p->v[i];
            int iv = (int)v, key = sfm_pkey(i), step = key - prev;
            int small = (float)iv == v && iv >= -128 && iv <= 127 && !(v == 0.0f && 1.0f / v < 0.0f);
            if (step > 0 && step < 256) {   /* the key as a step from the last value's */
                ROOM(6);
                w8(&o, small ? 8 : 9), w8(&o, (uint8_t)step);
            } else {
                ROOM(7);
                w8(&o, small ? 7 : 1), w16(&o, (uint16_t)key);
            }
            if (small)
                w8(&o, (uint8_t)(int8_t)iv);  /* a small whole number: one byte instead of four */
            else
                wf(&o, v);
            prev = key;
        }
        if (p->fl[i] != d->fl[i] || p->dt[i] != d->dt[i]) {
            ROOM(6);
            w8(&o, 2), w16(&o, sfm_pkey(i)), w8(&o, p->fl[i]), w16(&o, p->dt[i]);
        }
    }
    for (i = 0; i < p->nmod; i++) {
        const sfm_mod_t *m = &p->mod[i];
        if (m->dst >= SFM_NP)
            continue;                   /* (a routing removed in the editor: its place kept free) */
        ROOM(11);
        w8(&o, 3), w16(&o, sfm_pkey(m->dst)), w8(&o, m->src), w8(&o, m->src_scene), w8(&o, m->src_index),
            w8(&o, m->muted), wf(&o, m->depth);
    }
    for (sc = 0; sc < 2; sc++)
        for (i = 0; i < 12; i++) {
            const sfm_seq_t *q = &p->seq[sc][i];
            int used = (int)p->v[SFM_SC(sc) + S_LFO + i * L_N + L_SHAPE] == LT_STEPSEQ;
            if (!used)
                continue;
            ROOM(11 + 32);
            w8(&o, 4), w8(&o, (uint32_t)sc), w8(&o, (uint32_t)i), w8(&o, (uint8_t)q->loop_start),
                w8(&o, (uint8_t)q->loop_end), w32(&o, q->trigmask), w16(&o, q->trigmask_hi);
            for (k = 0; k < 16; k++) {
                float s = clampf(q->steps[k], -1.0f, 1.0f) * 32767.0f;
                w16(&o, (uint32_t)(int32_t)(s < 0.0f ? s - 0.5f : s + 0.5f) & 0xFFFFu);
            }
        }
    for (sc = 0; sc < 2; sc++)          /* the wavetables: where their samples are (the bank's own business) */
        for (i = 0; i < 3; i++) {
            const sfm_wt_t *w = &p->wt[sc][i];
            if (!w->crc)
                continue;
            ROOM(17);
            w8(&o, 10), w8(&o, (uint32_t)(sc * 3 + i)), w32(&o, w->crc), w16(&o, w->size), w16(&o, w->frames),
                w16(&o, w->flags), w32(&o, w->off);
        }
    for (i = 0; i < 6; i++) {           /* the Alias oscillator's partials */
        const int8_t *a = p->alias_amp[i / 3][i % 3], *da = d->alias_amp[i / 3][i % 3];
        for (k = 0; k < 16 && a[k] == da[k]; k++)
            ;
        if (k == 16)
            continue;
        ROOM(18);
        w8(&o, 11), w8(&o, (uint32_t)i);
        for (k = 0; k < 16; k++)
            w8(&o, (uint8_t)a[k]);
    }
    for (i = 0; i < 8; i++) {
        if (p->macro[i] == 0.0f && !(p->macro_bip >> i & 1) && (p->macro_label[i][0] == '-' || !p->macro_label[i][0]))
            continue;
        ROOM(19);
        w8(&o, 5), w8(&o, (uint32_t)i), wf(&o, p->macro[i]), w8(&o, p->macro_bip >> i & 1u);
        for (k = 0; k < 12; k++)
            w8(&o, (uint8_t)p->macro_label[i][k]);
    }
    for (k = 0; k < 23 && p->author[k]; k++)
        ;
    if (k) {                            /* who made it */
        ROOM(3 + k);
        w8(&o, 12), w8(&o, (uint32_t)k);
        for (i = 0; i < k; i++)
            w8(&o, (uint8_t)p->author[i]);
        w8(&o, 0);
    }
    w8(&o, 0);
#undef ROOM
    out[4] = (uint8_t)((o - out) & 0xFF);
    out[5] = (uint8_t)((o - out) >> 8);
    return (uint32_t)(o - out);
}

int sfm_patch_unpack(sfm_patch_t *p, const uint8_t *in, uint32_t n)
{
    const uint8_t *b = in, *end;
    uint32_t total;
    int i, k, prev = -1000;
    if (n < 8 || in[0] != 'S' || in[1] != 'F' || in[2] != 'P' || in[3] != '1')
        return -1;
    total = r16(in + 4);
    if (total > n || total < 8)
        return -1;
    end = in + total;
    sfm_patch_init(p);
    b += 6;
    for (i = 0; b < end && *b; b++)
        if (i < 31)
            p->name[i++] = (char)*b;
    p->name[i] = 0;
    b++;
    for (i = 0; b < end && *b; b++)
        if (i < 23)
            p->category[i++] = (char)*b;
    p->category[i] = 0;
    b++;
    while (b < end && *b) {
        int id;
        switch (*b) {
        case 1: case 7: case 8: case 9: {
            int key, len = (*b == 1 ? 7 : *b == 7 ? 4 : *b == 8 ? 3 : 6), at = *b < 8 ? 3 : 2;
            if (b + len > end)
                return -1;
            key = *b < 8 ? (int)r16(b + 1) : prev + b[1];
            prev = key;
            id = sfm_pid((uint16_t)key);
            if (id >= 0)
                p->v[id] = (*b == 7 || *b == 8) ? (float)(int8_t)b[at] : rf(b + at);
            b += len;
            break;
        }
        case 2:
            if (b + 6 > end)
                return -1;
            id = sfm_pid((uint16_t)r16(b + 1));
            if (id >= 0)
                p->fl[id] = b[3], p->dt[id] = (uint16_t)r16(b + 4);
            b += 6;
            break;
        case 3:
            if (b + 11 > end)
                return -1;
            id = sfm_pid((uint16_t)r16(b + 1));
            if (id >= 0 && p->nmod < SFM_NMOD) {
                sfm_mod_t *m = &p->mod[p->nmod++];
                m->dst = (uint16_t)id;
                m->src = b[3];
                m->src_scene = b[4];
                m->src_index = b[5];
                m->muted = b[6];
                m->depth = rf(b + 7);
            }
            b += 11;
            break;
        case 4:
            if (b + 11 + 32 > end)
                return -1;
            if (b[1] < 2 && b[2] < 12) {
                sfm_seq_t *q = &p->seq[b[1]][b[2]];
                q->loop_start = (int8_t)b[3];
                q->loop_end = (int8_t)b[4];
                q->trigmask = r32(b + 5);
                q->trigmask_hi = (uint16_t)r16(b + 9);
                for (k = 0; k < 16; k++)
                    q->steps[k] = (float)(int16_t)r16(b + 11 + 2 * k) * (1.0f / 32767.0f);
            }
            b += 11 + 32;
            break;
        case 5:
            if (b + 19 > end)
                return -1;
            if (b[1] < 8) {
                p->macro[b[1]] = rf(b + 2);
                if (b[6])
                    p->macro_bip |= (uint8_t)(1u << b[1]);
                for (k = 0; k < 12; k++)
                    p->macro_label[b[1]][k] = (char)b[7 + k];
                p->macro_label[b[1]][11] = 0;
            }
            b += 19;
            break;
        case 10:                        /* (16 bytes: read as 17 before, which lost the record after it) */
            if (b + 16 > end)
                return -1;
            if (b[1] < 6) {
                sfm_wt_t *w = &p->wt[b[1] / 3][b[1] % 3];
                w->crc = r32(b + 2);
                w->size = (uint16_t)r16(b + 6), w->frames = (uint16_t)r16(b + 8), w->flags = (uint16_t)r16(b + 10);
                w->off = r32(b + 12);
                w->src = 0;
                if (w->size < 2 || (w->size & (w->size - 1)) || w->size > 4096 || !w->frames)
                    w->crc = 0;
            }
            b += 16;
            break;
        case 12:
            if (b + 2 > end || b + 3 + b[1] > end)
                return -1;
            for (k = 0; k < b[1] && k < 23; k++)
                p->author[k] = (char)b[2 + k];
            p->author[k] = 0;
            b += 3 + b[1];
            break;
        case 11:
            if (b + 18 > end)
                return -1;
            if (b[1] < 6) {
                int8_t *a = p->alias_amp[b[1] / 3][b[1] % 3];
                for (k = 0; k < 16; k++)
                    a[k] = (int8_t)b[2 + k];
            }
            b += 18;
            break;
        case 6:
            if (b + 7 > end)
                return -1;
            p->limited = (uint16_t)r16(b + 1);
            p->mono_prio[0] = b[3], p->mono_prio[1] = b[4], p->mono_env[0] = b[5], p->mono_env[1] = b[6];
            b += 7;
            break;
        default:
            return -1;
        }
    }
    return 0;
}

int sfm_needs_input(const sfm_patch_t *p)
{
    int sc, o, s;
    for (sc = 0; sc < 2; sc++) {
        const float *v = p->v + SFM_SC(sc);
        if ((int)p->v[G_SCENEMODE] == SM_SINGLE && sc != (int)p->v[G_SCENE_ACTIVE])
            continue;
        for (o = 0; o < 3; o++)
            if (((int)v[S_OSC + o * O_N + O_TYPE] == OT_AUDIOIN ||   /* (Alias's wave 9 plays the audio input) */
                 ((int)v[S_OSC + o * O_N + O_TYPE] == OT_ALIAS && (int)v[S_OSC + o * O_N + O_P0] == 9) ||
                 ((int)v[S_OSC + o * O_N + O_TYPE] == OT_STRING && (int)v[S_OSC + o * O_N + O_P0] == 14)) &&
                v[S_MIX + o * MX_N + MX_MUTE] < 0.5f && v[S_MIX + o * MX_N + MX_LEVEL] > 0.0f)
                return 1;
    }
    for (s = 0; s < 16; s++) {
        int t = (int)p->v[G_FX + s * FX_N + FX_TYPE];
        if (((int)p->v[G_FX_DISABLE] >> s & 1))
            continue;
        if (t == FXT_VOCODER || t == FXT_AUDIOIN || (t == FXT_RINGMOD && (int)p->v[G_FX + s * FX_N + FX_P0] >= 32))
            return 1;               /* (the ring modulator's last carrier is the audio input) */
    }
    return 0;
}

/* a packed patch without its creator (record 12): its new length (n as it was when it has none) */
uint32_t sfm_patch_no_author(uint8_t *pk, uint32_t n)
{
    uint8_t *b, *end;
    uint32_t total, k, len;
    int i;
    if (n < 8 || pk[0] != 'S' || pk[1] != 'F' || pk[2] != 'P' || pk[3] != '1' || (total = r16(pk + 4)) > n)
        return n;
    end = pk + total;
    b = pk + 6;
    for (i = 0; i < 2; i++) {
        while (b < end && *b)
            b++;
        b++;
    }
    while (b < end && *b) {
        static const uint8_t LEN[12] = {0, 7, 6, 11, 43, 19, 7, 4, 3, 6, 16, 18};
        len = *b < 12 ? LEN[*b] : *b == 12 && b + 1 < end ? 3u + b[1] : 0u;
        if (!len || b + len > end)
            return n;
        if (*b == 12) {
            for (k = 0; b + len + k < end; k++)
                b[k] = b[len + k];
            total -= len;
            pk[4] = (uint8_t)total, pk[5] = (uint8_t)(total >> 8);
            return total;
        }
        b += len;
    }
    return n;
}

int sfm_patch_wt_crcs(const uint8_t *in, uint32_t n, uint32_t crc[6])
{
    const uint8_t *b = in, *end;
    uint32_t total;
    int k = 0, i;
    for (i = 0; i < 6; i++)
        crc[i] = 0;
    if (n < 8 || in[0] != 'S' || in[1] != 'F' || in[2] != 'P' || in[3] != '1')
        return 0;
    total = r16(in + 4);
    if (total > n || total < 8)
        return 0;
    end = in + total;
    b += 6;
    for (i = 0; i < 2; i++) {           /* the name and the category */
        while (b < end && *b)
            b++;
        b++;
    }
    while (b < end && *b) {
        int len;
        switch (*b) {                   /* each record's length, as sfm_patch_unpack reads them */
        case 1: len = 7; break;
        case 7: len = 4; break;
        case 8: len = 3; break;
        case 9: len = 6; break;
        case 2: len = 6; break;
        case 3: len = 11; break;
        case 4: len = 11 + 32; break;
        case 5: len = 19; break;
        case 6: len = 7; break;
        case 10: len = 16; break;
        case 11: len = 18; break;
        case 12: len = b + 1 < end ? 3 + b[1] : 1000; break;
        default: return k;
        }
        if (b + len > end)
            return k;
        if (*b == 10 && b[1] < 6)
            crc[b[1]] = r32(b + 2), k++;
        b += len;
    }
    return k;
}
