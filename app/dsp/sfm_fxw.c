/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's .fxp writer (sfm_fxw.h): Surge's SurgePatch::save_patch and save_xml (src/common/SurgePatch.cpp) and the
 * VST2 program header (SurgeSynthesizerIO.cpp), from a packed patch. Surge XT is Copyright 2018-2024 its authors (and
 * 2004-2018 Claes Johanson, Vember Audio), GPL-3.0-or-later. */
#include "sfm_fxw.h"

#define FXW_REVISION 31                 /* Surge's ff_revision: the values are migrated already (sfm_patch_migrate) */

/* Surge's effect parameters held as whole numbers, a bit for p0 .. p11, by effect type (as Surge's patches save
 * them: the rest are floats; the Airwindows type's p1..p7 depend on its effect, and go as floats) */
static const uint16_t FX_INTS[32] = {0x0,   0x200, 0x802, 0x500, 0xf20, 0x800, 0x800, 0xfe0, 0xe00, 0xf00, 0x0,
                                     0xc00, 0x803, 0xe09, 0x1,   0x80,  0x0,   0x200, 0xff4, 0xfe0, 0x20,  0x0,
                                     0x3,   0x0,   0xf00, 0xe04, 0x1,   0xf00, 0x818, 0x0,   0x0,   0xe00};

/* the same for an oscillator's param0 .. param6, by oscillator type */
static const uint8_t OSC_INTS[OT_N] = {0x40, 0x45, 0x40, 0x40, 0x0, 0x0, 0xa, 0x44, 0x40, 0x1, 0x1, 0x41};

static uint32_t r16(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8; }
static uint32_t r32(const uint8_t *b) { return r16(b) | r16(b + 2) << 16; }
static float rf(const uint8_t *b)
{
    union { float f; uint32_t u; } u;
    u.u = r32(b);
    return u.f;
}

/* ---------------------------------------------------------------- the packed patch, read in place */
static const uint8_t *pk_records(const sfm_fxw_t *w)   /* its first record */
{
    const uint8_t *b = w->pk + 6, *end = w->pk + w->pn;
    while (b < end && *b)
        b++;
    for (b++; b < end && *b; b++)
        ;
    return b + 1;
}

static int pk_len(const uint8_t *b)     /* a record's bytes, 0 unknown */
{
    switch (*b) {
    case 1: return 7;
    case 2: return 6;
    case 3: return 11;
    case 4: return 43;
    case 5: return 19;
    case 6: return 7;
    case 7: return 4;
    case 8: return 3;
    case 9: return 6;
    case 10: return 16;
    case 11: return 18;
    case 12: return 3 + b[1];
    default: return 0;
    }
}

/* the next record of type t after b (0: from the first), 0 none */
static const uint8_t *pk_next(const sfm_fxw_t *w, const uint8_t *b, int t)
{
    const uint8_t *end = w->pk + w->pn;
    b = b ? b + pk_len(b) : pk_records(w);
    while (b < end && *b && pk_len(b) && b + pk_len(b) <= end) {
        if (*b == t)
            return b;
        b += pk_len(b);
    }
    return 0;
}

/* parameter id's value, flags and deform type */
static void pk_param(const sfm_fxw_t *w, int id, float *v, uint8_t *fl, uint16_t *dt)
{
    const sfm_patch_t *d = sfm_patch_defaults();
    const uint8_t *b = pk_records(w), *end = w->pk + w->pn;
    int key = sfm_pkey(id), prev = -1000;
    *v = d->v[id], *fl = d->fl[id], *dt = d->dt[id];
    while (b < end && *b && pk_len(b) && b + pk_len(b) <= end) {
        int t = *b;
        if (t == 1 || t >= 7) {
            if (t <= 9) {
                int k = t < 8 ? (int)r16(b + 1) : prev + b[1], at = t < 8 ? 3 : 2;
                prev = k;
                if (k == key)
                    *v = (t == 7 || t == 8) ? (float)(int8_t)b[at] : rf(b + at);
            }
        } else if (t == 2 && (int)r16(b + 1) == key) {
            *fl = b[3], *dt = (uint16_t)r16(b + 4);
        }
        b += pk_len(b);
    }
}

static float pv(const sfm_fxw_t *w, int id)
{
    float v;
    uint8_t fl;
    uint16_t dt;
    pk_param(w, id, &v, &fl, &dt);
    return v;
}

/* ---------------------------------------------------------------- text */
typedef struct {
    char *o, *end;
} out_t;

static void put(out_t *o, const char *s)
{
    while (*s && o->o < o->end)
        *o->o++ = *s++;
}

static void put_esc(out_t *o, const char *s, int n)   /* an attribute's value: XML's entities */
{
    int i;
    for (i = 0; i < n && s[i]; i++) {
        char c = s[i];
        if (c == '&')
            put(o, "&amp;");
        else if (c == '<')
            put(o, "&lt;");
        else if (c == '>')
            put(o, "&gt;");
        else if (c == '"')
            put(o, "&quot;");
        else if ((unsigned char)c >= 32 && o->o < o->end)
            *o->o++ = c;
    }
}

static void put_u(out_t *o, uint32_t v)
{
    char t[12];
    int n = 0;
    do
        t[n++] = (char)('0' + v % 10u), v /= 10u;
    while (v);
    while (n && o->o < o->end)
        *o->o++ = t[--n];
}

static void put_i(out_t *o, int v)
{
    if (v < 0)
        put(o, "-");
    put_u(o, v < 0 ? 0u - (uint32_t)v : (uint32_t)v);
}

/* v's exact decimal digits (v > 0, finite): d gets up to 10 significant ones (no leading zeros), *dp the place of the
 * point (the digits before it; negative: zeros after it first). A float is m * 2^e, exactly: its integer part in
 * 16-bit limbs divided by 10, its fraction's limbs multiplied by 10 (no 64-bit maths) */
static int f_digits(float v, char *d, int *dp)
{
    union { float f; uint32_t u; } x;
    uint32_t m, L[10], r;
    int e, n = 0, nl, i, nd = 0, top;
    char ip[48];
    x.f = v;
    e = (int)(x.u >> 23 & 0xFFu);
    m = x.u & 0x7FFFFFu;
    if (e)
        m |= 0x800000u;
    else
        e = 1;
    e -= 150;                           /* v = m * 2^e */
    for (i = 0; i < 10; i++)            /* the integer part: m << e, or m >> -e */
        L[i] = 0;
    if (e >= 0) {
        int w = e / 16, b = e % 16;
        uint32_t t = m << b;            /* (m < 2^24, b < 16: under 2^40 - split) */
        L[w] = (m << b) & 0xFFFFu;
        L[w + 1] = (m >> (16 - b)) & 0xFFFFu;
        L[w + 2] = b ? (m >> (32 - b)) & 0xFFFFu : 0u;
        (void)t;
    } else if (-e < 24) {
        uint32_t q = m >> -e;
        L[0] = q & 0xFFFFu, L[1] = q >> 16;
    }
    for (top = 9; top >= 0 && !L[top]; top--)
        ;
    while (top >= 0) {                  /* its digits, the last first */
        r = 0;
        for (i = top; i >= 0; i--) {
            r = r << 16 | L[i];
            L[i] = r / 10u;
            r %= 10u;
        }
        ip[n++] = (char)('0' + r);
        while (top >= 0 && !L[top])
            top--;
    }
    *dp = n;
    for (i = n - 1; i >= 0 && nd < 10; i--)
        d[nd++] = ip[i];
    if (e < 0 && nd < 10) {             /* the fraction: m's low -e bits, over 2^(16 nl) */
        int fb = -e, sh;
        nl = (fb + 15) / 16;
        sh = nl * 16 - fb;
        for (i = 0; i < 10; i++)
            L[i] = 0;
        {
            uint32_t f = fb >= 24 ? m : m & ((1u << fb) - 1u);
            int bit;                    /* f << sh, into limbs (bit positions from 0) */
            for (bit = 0; bit < 24; bit++)
                if (f >> bit & 1u) {
                    int p = bit + sh;
                    L[p / 16] |= 1u << (p % 16);
                }
        }
        while (nd < 10) {
            int z = 1;
            uint32_t c = 0;
            for (i = 0; i < nl; i++) {
                c += L[i] * 10u;
                L[i] = c & 0xFFFFu;
                c >>= 16;
                z &= !L[i];
            }
            if (nd || c)
                d[nd++] = (char)('0' + c);
            else
                (*dp)--;                /* a zero after the point, before the first digit */
            if (z)
                break;
        }
    }
    return nd;
}

/* a float in 9 significant digits (correctly rounded from its exact value: Surge's strtod reads it back exactly) */
static void put_f(out_t *o, float v)
{
    char d[12];
    int n, dp, i, e;
    if (v != v)
        v = 0.0f;
    if (v < 0.0f)
        put(o, "-"), v = -v;
    if (v == 0.0f || v > 3.4e38f) {
        put(o, v == 0.0f ? "0.000000" : "3.40282347e38");
        return;
    }
    n = f_digits(v, d, &dp);
    if (n > 9) {                        /* rounded to 9 */
        int c = d[9] >= '5';
        n = 9;
        for (i = 8; i >= 0 && c; i--) {
            if (d[i] == '9')
                d[i] = '0';
            else
                d[i]++, c = 0;
        }
        if (c) {                        /* 999.. to 1000.. */
            for (i = 8; i > 0; i--)
                d[i] = d[i - 1];
            d[0] = '1', dp++;
        }
    }
    while (n > 1 && d[n - 1] == '0' && n > dp)
        n--;                            /* (no zeros after the point's last digit) */
    e = dp - 1;
    if (e >= -5 && e < 9) {
        if (dp <= 0) {
            put(o, "0.");
            for (i = dp; i < 0; i++)
                put(o, "0");
            for (i = 0; i < n; i++)
                if (o->o < o->end)
                    *o->o++ = d[i];
        } else {
            for (i = 0; i < (n > dp ? n : dp); i++) {
                if (i == dp)
                    put(o, ".");
                if (o->o < o->end)
                    *o->o++ = i < n ? d[i] : '0';
            }
        }
        return;
    }
    for (i = 0; i < n; i++) {
        if (o->o < o->end)
            *o->o++ = d[i];
        if (i == 0 && n > 1)
            put(o, ".");
    }
    put(o, "e");
    put_i(o, e);
}

static void attr_s(out_t *o, const char *n, const char *v, int len)
{
    put(o, " "), put(o, n), put(o, "=\""), put_esc(o, v, len), put(o, "\"");
}
static void attr_i(out_t *o, const char *n, int v) { put(o, " "), put(o, n), put(o, "=\""), put_i(o, v), put(o, "\""); }
static void attr_u(out_t *o, const char *n, uint32_t v) { put(o, " "), put(o, n), put(o, "=\""), put_u(o, v), put(o, "\""); }
static void attr_f(out_t *o, const char *n, float v) { put(o, " "), put(o, n), put(o, "=\""), put_f(o, v), put(o, "\""); }

/* ---------------------------------------------------------------- the parts */
enum { W_HEAD, W_XML, W_META, W_PARAMS, W_PARAM, W_NONPARAM, W_EXTRA, W_SEQ, W_MACROS, W_TABLES, W_END };

static int table_used(const sfm_fxw_t *w, int i)   /* oscillator i (scene * 3 + osc) writes its table */
{
    const sfm_wt_t *t = &w->wt[i / 3][i % 3];
    return t->crc && t->src && SFM_OSC_TABLE((int)pv(w, SFM_SC(i / 3) + S_OSC + (i % 3) * O_N + O_TYPE));
}

static uint32_t table_bytes(const sfm_fxw_t *w, int i)
{
    const sfm_wt_t *t = &w->wt[i / 3][i % 3];
    return table_used(w, i) ? 12u + 2u * (uint32_t)t->size * t->frames : 0u;
}

static void be32(out_t *o, uint32_t v)
{
    int k;
    for (k = 3; k >= 0; k--)
        if (o->o < o->end)
            *o->o++ = (char)(v >> (8 * k));
}
static void le32(out_t *o, uint32_t v)
{
    int k;
    for (k = 0; k < 4; k++)
        if (o->o < o->end)
            *o->o++ = (char)(v >> (8 * k));
}

static int fx_off(const sfm_fxw_t *w, int id)   /* a parameter of an effect slot that is off: not written (Surge) */
{
    return id >= G_FX && id < G_N && (int)pv(w, G_FX + (id - G_FX) / FX_N * FX_N + FX_TYPE) == FXT_OFF;
}

static int is_int(const sfm_fxw_t *w, int id)
{
    if (id >= G_FX && id < G_N && (id - G_FX) % FX_N != FX_TYPE) {
        int t = (int)pv(w, G_FX + (id - G_FX) / FX_N * FX_N + FX_TYPE);
        return t >= 0 && t < 32 && (FX_INTS[t] >> ((id - G_FX) % FX_N - FX_P0) & 1);
    }
    if (id >= G_N) {
        int sp = (id - G_N) % S_N, sc = (id - G_N) / S_N;
        if (sp >= S_OSC && sp < S_OSC + 3 * O_N && (sp - S_OSC) % O_N >= O_P0 && (sp - S_OSC) % O_N <= O_P6) {
            int t = (int)pv(w, SFM_SC(sc) + S_OSC + (sp - S_OSC) / O_N * O_N + O_TYPE);
            return t >= 0 && t < OT_N && (OSC_INTS[t] >> ((sp - S_OSC) % O_N - O_P0) & 1);
        }
    }
    return sfm_param_is_int(id);
}

/* the k-th (from 0) modulation of parameter id, 0 none */
static const uint8_t *mod_k(const sfm_fxw_t *w, int id, int k)
{
    const uint8_t *b = 0;
    int key = sfm_pkey(id);
    while ((b = pk_next(w, b, 3)))
        if ((int)r16(b + 1) == key && k-- == 0)
            return b;
    return 0;
}

/* the next part into w->line: 0 at the end */
static int item(sfm_fxw_t *w)
{
    out_t o;
    char nm[48];
    o.o = w->line, o.end = w->line + SFM_FXW_LINE;
    switch (w->stage) {
    case W_HEAD: {                      /* fxChunkSetCustom, then Surge's patch_header */
        const uint8_t *n = w->pk + 6;
        int i, z = 0;
        put(&o, "CcnK"), be32(&o, 0u), put(&o, "FPCh"), be32(&o, 1u), put(&o, "cjs3"), be32(&o, 1u), be32(&o, 1u);
        for (i = 0; i < 28; i++) {      /* the program's name (Surge: strncpy, 28) */
            z |= !n[i];
            *o.o++ = (char)(z ? 0 : n[i]);
        }
        be32(&o, w->total - 60u);
        put(&o, "sub3"), le32(&o, w->xml);
        for (i = 0; i < 6; i++)
            le32(&o, table_bytes(w, i));
        w->stage = W_XML;
        break;
    }
    case W_XML:
        put(&o, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\" ?>\n<patch revision=\"");
        put_i(&o, FXW_REVISION), put(&o, "\">\n");
        w->stage = W_META;
        break;
    case W_META: {
        const char *n = (const char *)w->pk + 6, *c = n;
        while (*c)
            c++;
        put(&o, "    <meta");
        attr_s(&o, "name", n, 31), attr_s(&o, "category", c + 1, 23);
        {
            const uint8_t *a = pk_next(w, 0, 12);   /* who made it */
            put(&o, " comment=\"\""), attr_s(&o, "author", a ? (const char *)a + 2 : "", 23);
        }
        put(&o, " license=\"\" />\n    <parameters>\n");
        w->stage = W_PARAM, w->i = 0, w->k = 0;
        break;
    }
    case W_PARAM: {
        int id = w->i;
        if (id >= SFM_NP) {
            put(&o, "    </parameters>\n");
            w->stage = W_NONPARAM;
            break;
        }
        sfm_param_name(id, nm, sizeof nm);
        if (fx_off(w, id)) {
            w->i++;
        } else if (w->k == 0) {         /* the parameter */
            float v;
            uint8_t fl;
            uint16_t dt;
            int sp = id >= G_N ? (id - G_N) % S_N : -1;
            pk_param(w, id, &v, &fl, &dt);
            put(&o, "        <"), put(&o, nm);
            if (is_int(w, id))
                put(&o, " type=\"0\""), attr_i(&o, "value", (int)v);
            else
                put(&o, " type=\"2\""), attr_f(&o, "value", v);
            if (fl & PF_TSYNC)
                put(&o, " temposync=\"1\"");
            attr_i(&o, "extend_range", (fl & PF_EXT) != 0);
            if (fl & PF_ABS)
                put(&o, " absolute=\"1\"");
            attr_i(&o, "deactivated", (fl & PF_DEACT) != 0);
            if (sp == S_PORTA) {
                attr_i(&o, "porta_const_rate", (fl & PF_PORTA_CONST) != 0);
                attr_i(&o, "porta_gliss", (fl & PF_PORTA_GLISS) != 0);
                attr_i(&o, "porta_retrigger", (fl & PF_PORTA_RETRIG) != 0);
            }
            attr_u(&o, "deform_type", dt);
            if (mod_k(w, id, 0)) {
                put(&o, ">\n");
                w->k = 1;
            } else {
                put(&o, " />\n");
                w->i++;
            }
        } else {                        /* its modulations, then its end */
            const uint8_t *m = mod_k(w, id, w->k - 1);
            if (m) {
                put(&o, "            <modrouting");
                attr_i(&o, "source", m[3]), attr_f(&o, "depth", rf(m + 7)), attr_i(&o, "muted", m[6]);
                attr_i(&o, "source_index", m[5]);
                if (id < G_N)
                    attr_i(&o, "source_scene", m[4]);
                put(&o, " />\n");
                w->k++;
            } else {
                put(&o, "        </"), put(&o, nm), put(&o, ">\n");
                w->i++, w->k = 0;
            }
        }
        break;
    }
    case W_NONPARAM: {
        const sfm_patch_t *d = sfm_patch_defaults();
        const uint8_t *r = pk_next(w, 0, 6);
        int sc;
        put(&o, "    <nonparamconfig>\n");
        for (sc = 0; sc < 2; sc++)
            put(&o, "        <monoVoicePrority_"), put_i(&o, sc), attr_i(&o, "v", r ? r[3 + sc] : d->mono_prio[sc]),
                put(&o, " />\n");
        for (sc = 0; sc < 2; sc++)
            put(&o, "        <monoVoiceEnvelope_"), put_i(&o, sc), attr_i(&o, "v", r ? r[5 + sc] : d->mono_env[sc]),
                put(&o, " />\n");
        put(&o, "    </nonparamconfig>\n    <extraoscdata>\n");
        w->stage = W_EXTRA, w->k = 0;
        break;
    }
    case W_EXTRA: {
        int sc = w->k / 3, os = w->k % 3, h;
        const uint8_t *a = 0;
        if (w->k == 6) {
            put(&o, "    </extraoscdata>\n    <stepsequences>\n");
            w->stage = W_SEQ, w->k = 0;
            break;
        }
        while ((a = pk_next(w, a, 11)) && a[1] != w->k)
            ;
        put(&o, "        <osc_extra_sc"), put_i(&o, sc), put(&o, "_osc"), put_i(&o, os);
        attr_i(&o, "scene", sc), attr_i(&o, "osc", os), attr_i(&o, "extra_n", a ? 16 : 0);
        if (a) {                        /* the partials: data that Surge's normalising (sfm_alias_amps) plays as they
                                           play here, each in the middle of its step, nudged until it does */
            char an[16] = "extra_data_";
            float d[16];
            int8_t got[16];
            int it, miss = 1;
            for (h = 0; h < 16; h++) {
                int v = (int8_t)a[2 + h];
                d[h] = ((float)v + (v > 0 ? 0.5f : v < 0 ? -0.5f : 0.0f)) * (1.0f / 127.0f);
            }
            for (it = 0; it < 12 && miss; it++) {
                sfm_alias_amps(d, 16, got);
                miss = 0;
                for (h = 0; h < 16; h++)
                    if (got[h] != (int8_t)a[2 + h])
                        d[h] += (float)((int8_t)a[2 + h] - got[h]) * (0.5f / 127.0f), miss = 1;
            }
            for (h = 0; h < 16; h++) {
                an[11] = (char)(h < 10 ? '0' + h : '1'), an[12] = (char)(h < 10 ? 0 : '0' + h - 10), an[13] = 0;
                attr_f(&o, an, d[h]);
            }
        }
        if (table_used(w, w->k))        /* its table's name: the librarian finds the original by it */
            attr_u(&o, "surgefm_wt", w->wt[sc][os].crc);
        put(&o, " />\n");
        w->k++;
        break;
    }
    case W_SEQ: {
        int sc = w->k / 12, l = w->k % 12, s;
        const uint8_t *q = 0;
        if (w->k == 24) {
            put(&o, "    </stepsequences>\n    <customcontroller>\n");
            w->stage = W_MACROS, w->k = 0;
            break;
        }
        w->k++;
        if ((int)pv(w, SFM_SC(sc) + S_LFO + l * L_N + L_SHAPE) != LT_STEPSEQ)
            break;
        while ((q = pk_next(w, q, 4)) && !(q[1] == sc && q[2] == l))
            ;
        put(&o, "        <sequence");
        attr_i(&o, "scene", sc), attr_i(&o, "i", l);
        for (s = 0; q && s < 16; s++) {
            int v = (int)(int16_t)r16(q + 11 + 2 * s);
            char an[4] = {'s', 0, 0, 0};
            if (!v)
                continue;
            an[1] = (char)(s < 10 ? '0' + s : '1'), an[2] = (char)(s < 10 ? 0 : '0' + s - 10);
            attr_f(&o, an, (float)v * (1.0f / 32767.0f));
        }
        attr_i(&o, "loop_start", q ? (int)(int8_t)q[3] : 0), attr_i(&o, "loop_end", q ? (int)(int8_t)q[4] : 15);
        put(&o, " shuffle=\"0.000000\"");
        if (l < 6) {                    /* (the voice LFOs: which envelopes the steps retrigger) */
            uint32_t lo = q ? r32(q + 5) : 0u, hi = q ? r16(q + 9) : 0u;
            if (!hi && lo <= 0xFFFFu) {
                attr_u(&o, "trigmask", lo);
            } else {
                attr_u(&o, "trigmask", (lo & 0xFFFFu) | (lo >> 16) | hi);
                attr_u(&o, "trigmask_0to15", lo & 0xFFFFu), attr_u(&o, "trigmask_16to31", lo >> 16);
                attr_u(&o, "trigmask_32to47", hi);
            }
        }
        put(&o, " />\n");
        break;
    }
    case W_MACROS: {
        const sfm_patch_t *d = sfm_patch_defaults();
        const uint8_t *m = 0;
        if (w->k == 8) {
            put(&o, "    </customcontroller>\n</patch>\n");
            w->stage = W_TABLES, w->k = 0, w->i = -1;
            break;
        }
        while ((m = pk_next(w, m, 5)) && m[1] != w->k)
            ;
        put(&o, "        <entry");
        attr_i(&o, "i", w->k), attr_i(&o, "bipolar", m ? m[6] != 0 : (d->macro_bip >> w->k & 1));
        attr_f(&o, "v", m ? rf(m + 2) : d->macro[w->k]);
        attr_s(&o, "label", m ? (const char *)m + 7 : d->macro_label[w->k], m ? 12 : 12);
        put(&o, " />\n");
        w->k++;
        break;
    }
    case W_TABLES: {                    /* wt_header, then the samples, 128 at a time (i: the next, -1 the header) */
        const sfm_wt_t *t;
        uint32_t n, j;
        while (w->k < 6 && !table_used(w, w->k))
            w->k++;
        if (w->k == 6) {
            w->stage = W_END;
            return 0;
        }
        t = &w->wt[w->k / 3][w->k % 3];
        n = (uint32_t)t->size * t->frames;
        if (w->i < 0) {
            le32(&o, 0u), le32(&o, t->size);
            *o.o++ = (char)(t->frames & 0xFF), *o.o++ = (char)(t->frames >> 8);
            j = (uint32_t)((t->flags & (WTF_SAMPLE | WTF_LOOP)) | WTF_INT16);
            *o.o++ = (char)(j & 0xFF), *o.o++ = (char)(j >> 8);
            w->i = 0;
            break;
        }
        for (j = 0; j < 128u && (uint32_t)w->i < n; j++, w->i++) {
            uint16_t s = (uint16_t)t->src[w->i];
            *o.o++ = (char)(s & 0xFF), *o.o++ = (char)(s >> 8);
        }
        if ((uint32_t)w->i >= n)
            w->k++, w->i = -1;
        break;
    }
    default:
        return 0;
    }
    w->ll = (int)(o.o - w->line), w->lp = 0;
    return 1;
}

int sfm_fxw_begin(sfm_fxw_t *w, const uint8_t *pk, uint32_t n)
{
    const uint8_t *b = 0;
    int i;
    uint8_t *z = (uint8_t *)w;
    for (i = 0; i < (int)sizeof *w; i++)
        z[i] = 0;
    if (n < 8 || pk[0] != 'S' || pk[1] != 'F' || pk[2] != 'P' || pk[3] != '1' || r16(pk + 4) > n)
        return -1;
    w->pk = pk, w->pn = r16(pk + 4);
    while ((b = pk_next(w, b, 10)))
        if (b[1] < 6) {
            sfm_wt_t *t = &w->wt[b[1] / 3][b[1] % 3];
            t->crc = r32(b + 2), t->size = (uint16_t)r16(b + 6), t->frames = (uint16_t)r16(b + 8);
            t->flags = (uint16_t)r16(b + 10), t->off = r32(b + 12), t->src = 0;
        }
    return 0;
}

uint32_t sfm_fxw_size(sfm_fxw_t *w)
{
    int i;
    w->stage = W_XML, w->xml = 0;
    while (w->stage != W_TABLES && item(w))
        w->xml += (uint32_t)w->ll;
    w->total = 92u + w->xml;
    for (i = 0; i < 6; i++)
        w->total += table_bytes(w, i);
    w->stage = W_HEAD, w->ll = w->lp = 0, w->pos = 0;
    return w->total;
}

uint32_t sfm_fxw_read(sfm_fxw_t *w, uint8_t *out, uint32_t n)
{
    uint32_t k = 0;
    while (k < n) {
        if (w->lp >= w->ll && !item(w))
            break;
        while (k < n && w->lp < w->ll)
            out[k++] = (uint8_t)w->line[w->lp++];
    }
    w->pos += k;
    return k;
}
