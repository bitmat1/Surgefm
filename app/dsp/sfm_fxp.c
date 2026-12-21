/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's Surge patch loader (sfm_fxp.h). The .fxp container: 60 bytes of VST2 program header ('CcnK', 'FPCh',
 * chunk size), then Surge's patch_header ('sub3', the XML's size, the wavetables' sizes, little-endian), then the XML,
 * then each wavetable (Surge's wt_header, 'vawt', then its samples), kept if sfm_fxp_tables gave them somewhere. The XML is read with a small streaming tokenizer:
 * it knows elements and attributes, nothing more, which is all a Surge patch uses. Surge XT is Copyright 2018-2024
 * its authors (and 2004-2018 Claes Johanson, Vember Audio), GPL-3.0-or-later. */
#include "sfm_fxp.h"

enum { X_TEXT, X_OPEN, X_NAME, X_ATTRS, X_ANAME, X_EQ, X_AVAL, X_SKIP, X_CLOSE };

void sfm_fxp_begin(sfm_fxp_t *s, sfm_patch_t *p)
{
    uint8_t *b = (uint8_t *)s;
    uint32_t i;
    for (i = 0; i < sizeof *s; i++)
        b[i] = 0;
    s->p = p;
    s->cur = -1;
    sfm_patch_init(p);
    p->name[0] = 0;
    p->category[0] = 0;
}

/* ---------------------------------------------------------------- numbers, without libc and without 64-bit maths */
static int is_digit(char c) { return c >= '0' && c <= '9'; }

static float parse_float(const char *s)
{
    uint32_t m = 0;
    int neg = 0, ex = 0, digits = 0, e = 0, eneg = 0;
    float f, p10;
    if (*s == '-')
        neg = 1, s++;
    else if (*s == '+')
        s++;
    while (is_digit(*s)) {
        if (digits < 9)
            m = m * 10u + (uint32_t)(*s - '0'), digits += m != 0;
        else
            ex++;
        s++;
    }
    if (*s == '.') {
        s++;
        while (is_digit(*s)) {
            if (digits < 9) {
                m = m * 10u + (uint32_t)(*s - '0');
                digits += m != 0;
                ex--;
            }
            s++;
        }
    }
    if (*s == 'e' || *s == 'E') {
        s++;
        if (*s == '-')
            eneg = 1, s++;
        else if (*s == '+')
            s++;
        while (is_digit(*s))
            e = e * 10 + (*s++ - '0');
        ex += eneg ? -e : e;
    }
    f = (float)m;
    p10 = 10.0f;
    if (ex < 0) {
        ex = -ex;
        while (ex) {
            if (ex & 1)
                f /= p10;
            p10 *= p10;
            ex >>= 1;
        }
    } else {
        while (ex) {
            if (ex & 1)
                f *= p10;
            p10 *= p10;
            ex >>= 1;
        }
    }
    return neg ? -f : f;
}

static int parse_int(const char *s)
{
    uint32_t n = 0;                     /* (unsigned: a long number wraps, defined) */
    int neg = 0;
    if (*s == '-')
        neg = 1, s++;
    while (is_digit(*s))
        n = n * 10u + (uint32_t)(*s++ - '0');
    return (int)(neg ? 0u - n : n);
}

/* a decimal up to 2^64 into four 16-bit limbs (the step sequencer's trigmask), with 32-bit arithmetic only */
static void parse_u64(const char *s, uint32_t *lo, uint32_t *hi)
{
    uint32_t l[4] = { 0, 0, 0, 0 };
    int i;
    while (is_digit(*s)) {
        uint32_t c = (uint32_t)(*s++ - '0');
        for (i = 0; i < 4; i++) {
            uint32_t x = l[i] * 10u + c;
            l[i] = x & 0xFFFFu;
            c = x >> 16;
        }
    }
    *lo = l[0] | l[1] << 16;
    *hi = l[2] | l[3] << 16;
}

static const char *attr(sfm_fxp_t *s, const char *n)
{
    int i, k;
    for (i = 0; i < s->na; i++) {
        for (k = 0; n[k] && s->an[i][k] == n[k]; k++)
            ;
        if (!n[k] && !s->an[i][k])
            return s->av[i];
    }
    return 0;
}

static int name_is(const sfm_fxp_t *s, const char *n)
{
    int k;
    for (k = 0; n[k] && s->name[k] == n[k]; k++)
        ;
    return !n[k] && !s->name[k];
}

static void copy_str(char *d, const char *v, int n)
{
    int i;
    for (i = 0; i < n - 1 && v && v[i]; i++)
        d[i] = v[i];
    d[i] = 0;
}

/* ---------------------------------------------------------------- what the elements mean */
static void param_elem(sfm_fxp_t *s)
{
    sfm_patch_t *p = s->p;
    const char *v = attr(s, "value"), *t = attr(s, "type"), *a;
    int id = sfm_param_find(s->name);
    s->cur = id;
    s->cur_int = t && t[0] != '2';
    if (id < 0 || !v)
        return;
    if (id == G_VOLUME && p->revision < 17)
        return;                         /* (Surge drops an old patch's volume: load_xml, "delete volume") */
    if (t && t[0] == '0') {
        int j = parse_int(v);
        if ((j >= 1 << 24 || j <= -(1 << 24)) && !sfm_param_is_int(id)) {   /* a float's bits, stored as an int by
                                                                               an old Surge (not a mask: fx_disable): Surge's */
            union {                             /* set_storage_value(int) reads them back as that float */
                int32_t i;
                float f;
            } u;
            u.i = (int32_t)j;
            p->v[id] = u.f > -1e6f && u.f < 1e6f ? u.f : 0.0f;   /* (and uninitialised memory, 0xCDCDCDCD: 0) */
        } else
            p->v[id] = (float)j;
    } else
        p->v[id] = parse_float(v);
    p->fl[id] = 0;
    if ((a = attr(s, "extend_range")) && a[0] == '1')
        p->fl[id] |= PF_EXT;
    if ((a = attr(s, "absolute")) && a[0] == '1')
        p->fl[id] |= PF_ABS;
    if ((a = attr(s, "deactivated")) && a[0] == '1')
        p->fl[id] |= PF_DEACT;
    if ((a = attr(s, "temposync")) && a[0] == '1')
        p->fl[id] |= PF_TSYNC;
    if ((a = attr(s, "porta_const_rate")) && a[0] == '1')
        p->fl[id] |= PF_PORTA_CONST;
    if ((a = attr(s, "porta_gliss")) && a[0] == '1')
        p->fl[id] |= PF_PORTA_GLISS;
    if ((a = attr(s, "porta_retrigger")) && a[0] == '1')
        p->fl[id] |= PF_PORTA_RETRIG;
    if ((a = attr(s, "deform_type")))
        p->dt[id] = (uint16_t)parse_int(a);
}

static void modrouting(sfm_fxp_t *s)
{
    sfm_patch_t *p = s->p;
    const char *src = attr(s, "source"), *d = attr(s, "depth"), *a;
    int ms;
    sfm_mod_t *m;
    if (s->cur < 0 || !src || !d || p->nmod >= SFM_NMOD || s->cur_int)   /* (Surge drops one on a whole number) */
        return;
    ms = parse_int(src);
    if (p->revision < 9 && ms > MS_CTRL1 + 6)
        ms++;                           /* room for ctrl8 in old patches */
    if (p->revision < 21 && s->cur == G_VOLUME)
        return;                         /* Surge drops these (its issue #6424) */
    if (ms <= 0 || ms >= MS_N)
        return;
    m = &p->mod[p->nmod++];
    m->dst = (uint16_t)s->cur;
    m->src = (uint8_t)ms;
    m->depth = parse_float(d);
    m->muted = (uint8_t)((a = attr(s, "muted")) ? parse_int(a) : 0);
    m->src_index = (uint8_t)((a = attr(s, "source_index")) ? parse_int(a) : 0);
    m->src_scene = (uint8_t)((a = attr(s, "source_scene")) ? parse_int(a) : (s->cur >= SC_B ? 1 : 0));
}

static void sequence(sfm_fxp_t *s)
{
    const char *sc = attr(s, "scene"), *i = attr(s, "i"), *a;
    char key[4];
    int k, n;
    sfm_seq_t *q;
    if (!sc || !i || parse_int(sc) < 0 || parse_int(sc) > 1 || parse_int(i) < 0 || parse_int(i) > 11)
        return;
    q = &s->p->seq[parse_int(sc)][parse_int(i)];
    for (k = 0; k < 16; k++) {
        n = 0;
        key[n++] = 's';
        if (k >= 10)
            key[n++] = '1';
        key[n++] = (char)('0' + k % 10);
        key[n] = 0;
        q->steps[k] = (a = attr(s, key)) ? parse_float(a) : 0.0f;
    }
    q->loop_start = (int8_t)((a = attr(s, "loop_start")) ? parse_int(a) : 0);
    q->loop_end = (int8_t)((a = attr(s, "loop_end")) ? parse_int(a) : 15);
    if ((a = attr(s, "trigmask"))) {
        uint32_t lo, hi;
        parse_u64(a, &lo, &hi);
        q->trigmask = lo;
        q->trigmask_hi = (uint16_t)hi;
    }
}

static void element(sfm_fxp_t *s)
{
    sfm_patch_t *p = s->p;
    const char *a;
    if (s->in_params) {
        if (name_is(s, "modrouting"))
            modrouting(s);
        else
            param_elem(s);
        return;
    }
    if (name_is(s, "patch")) {
        p->revision = (a = attr(s, "revision")) ? parse_int(a) : 0;
    } else if (name_is(s, "meta")) {
        if (attr(s, "name") && attr(s, "name")[0])
            copy_str(p->name, attr(s, "name"), sizeof p->name);
        copy_str(p->category, attr(s, "category"), sizeof p->category);
        copy_str(p->author, attr(s, "author"), sizeof p->author);
    } else if (name_is(s, "parameters")) {
        s->in_params = !s->selfclose;
    } else if (name_is(s, "sequence")) {
        sequence(s);
    } else if (name_is(s, "entry")) {   /* <customcontroller>: the macros */
        int i = (a = attr(s, "i")) ? parse_int(a) : -1;
        if (i >= 0 && i < 8) {
            p->macro[i] = (a = attr(s, "v")) ? parse_float(a) : 0.0f;
            if ((a = attr(s, "bipolar")) && a[0] == '1')
                p->macro_bip |= (uint8_t)(1u << i);
            if ((a = attr(s, "label")))
                copy_str(p->macro_label[i], a, sizeof p->macro_label[i]);
        }
    } else if (attr(s, "extra_n") && attr(s, "scene") && attr(s, "osc")) {   /* <extraoscdata>: Alias's partials */
        int sc = parse_int(attr(s, "scene")), o = parse_int(attr(s, "osc")), n = parse_int(attr(s, "extra_n")), h;
        float d[16];
        char an[16] = "extra_data_";
        if (sc >= 0 && sc < 2 && o >= 0 && o < 3 && n > 0) {   /* (none: Surge keeps the defaults) */
            n = n > 16 ? 16 : n;
            for (h = 0; h < n; h++) {
                an[11] = (char)(h < 10 ? '0' + h : '1'), an[12] = (char)(h < 10 ? 0 : '0' + h - 10), an[13] = 0;
                d[h] = (a = attr(s, an)) ? parse_float(a) : 0.0f;
            }
            sfm_alias_amps(d, n, p->alias_amp[sc][o]);
        }
    } else if (name_is(s, "monoVoicePrority_0") || name_is(s, "monoVoicePrority_1")) {
        p->mono_prio[s->name[17] - '0'] = (uint8_t)((a = attr(s, "v")) ? parse_int(a) : 1);
    } else if (name_is(s, "monoVoiceEnvelope_0") || name_is(s, "monoVoiceEnvelope_1")) {
        p->mono_env[s->name[18] - '0'] = (uint8_t)((a = attr(s, "v")) ? parse_int(a) : 0);
    }
}

static void end_element(sfm_fxp_t *s)
{
    if (name_is(s, "parameters"))
        s->in_params = 0, s->cur = -1;
    else if (name_is(s, "patch"))
        s->done = 1;
    else if (s->in_params && !name_is(s, "modrouting"))
        s->cur = -1;
}

/* an attribute value's character, with XML's five entities decoded */
static void val_char(sfm_fxp_t *s, char c)
{
    char *v = s->av[s->na];
    if (s->vlen < FXP_VAL - 1)
        v[s->vlen++] = c;
    v[s->vlen] = 0;
    if (c == ';') {
        static const struct { const char *e; char c; } ent[] = {
            { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' }
        };
        int i, k, l;
        for (i = 0; i < 5; i++) {
            for (l = 0; ent[i].e[l]; l++)
                ;
            if (s->vlen < l)
                continue;
            for (k = 0; k < l && v[s->vlen - l + k] == ent[i].e[k]; k++)
                ;
            if (k == l) {
                s->vlen -= l;
                v[s->vlen++] = ent[i].c;
                v[s->vlen] = 0;
                break;
            }
        }
    }
}

static void xml_char(sfm_fxp_t *s, char c)
{
    int ws = c == ' ' || c == '\t' || c == '\r' || c == '\n';
    switch (s->state) {
    case X_TEXT:
        if (c == '<')
            s->state = X_OPEN;
        break;
    case X_OPEN:
        s->nlen = 0;
        s->na = 0;
        s->selfclose = 0;
        if (c == '?' || c == '!') {
            s->state = X_SKIP;
        } else if (c == '/') {
            s->state = X_CLOSE;
        } else {
            s->name[s->nlen++] = c;
            s->name[s->nlen] = 0;
            s->state = X_NAME;
        }
        break;
    case X_SKIP:
        if (c == '>')
            s->state = X_TEXT;
        break;
    case X_CLOSE:
        if (c == '>') {
            end_element(s);
            s->state = X_TEXT;
        } else if (!ws && s->nlen < FXP_NAME - 1) {
            s->name[s->nlen++] = c;
            s->name[s->nlen] = 0;
        }
        break;
    case X_NAME:
        if (ws) {
            s->state = X_ATTRS;
        } else if (c == '/') {
            s->selfclose = 1;
            s->state = X_ATTRS;
        } else if (c == '>') {
            element(s);
            s->state = X_TEXT;
        } else if (s->nlen < FXP_NAME - 1) {
            s->name[s->nlen++] = c;
            s->name[s->nlen] = 0;
        }
        break;
    case X_ATTRS:
        if (c == '/') {
            s->selfclose = 1;
        } else if (c == '>') {
            element(s);
            if (s->selfclose && s->in_params && !name_is(s, "modrouting"))
                s->cur = -1;            /* a parameter with no modroutings */
            s->state = X_TEXT;
        } else if (!ws) {
            if (s->na >= FXP_ATTRS) {   /* too many: the rest are read and dropped */
                s->na = FXP_ATTRS - 1;
            }
            s->alen = 0;
            s->an[s->na][s->alen++] = c;
            s->an[s->na][s->alen] = 0;
            s->state = X_ANAME;
        }
        break;
    case X_ANAME:
        if (c == '=') {
            s->state = X_EQ;
        } else if (!ws && s->alen < 15) {
            s->an[s->na][s->alen++] = c;
            s->an[s->na][s->alen] = 0;
        }
        break;
    case X_EQ:
        if (c == '"' || c == '\'') {
            s->quote = c;
            s->vlen = 0;
            s->av[s->na][0] = 0;
            s->state = X_AVAL;
        }
        break;
    case X_AVAL:
        if (c == s->quote) {
            s->na++;
            s->state = X_ATTRS;
        } else {
            val_char(s, c);
        }
        break;
    }
}

static uint32_t le32(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }

/* ---------------------------------------------------------------- wavetables (Wavetable::BuildWT) */
void sfm_fxp_tables(sfm_fxp_t *s, int16_t *buf, uint32_t words, uint32_t max0)
{
    s->wt_buf = buf;
    s->wt_cap = words;
    s->wt_max0 = max0;
}

int sfm_fxp_has_tables(const sfm_fxp_t *s)
{
    int i;
    for (i = 0; i < 6; i++)
        if (s->wt_len[i])
            return 1;
    return 0;
}

static void wt_begin(sfm_fxp_t *s)    /* its header is in: whether it is kept, and which of its frames */
{
    const uint8_t *h = s->wt_h;
    int sc = s->wt_i / 3, o = s->wt_i % 3;
    uint32_t room = s->wt_cap > s->wt_used ? s->wt_cap - s->wt_used : 0u, f;
    s->wt_n = le32(h + 4);
    s->wt_f = (uint32_t)h[8] | (uint32_t)h[9] << 8;
    s->wt_flags = (uint16_t)((uint32_t)h[10] | (uint32_t)h[11] << 8);
    s->wt_k = 0, s->wt_v = 0, s->wt_vn = 0, s->wt_step = 1;
    s->wt_keep = s->wt_buf && s->done && s->wt_n >= 4u && s->wt_n <= 4096u && !(s->wt_n & (s->wt_n - 1u)) &&
                 s->wt_f >= 1u && s->wt_f <= 512u &&
                 SFM_OSC_TABLE((int)s->p->v[SFM_SC(sc) + S_OSC + o * O_N + O_TYPE]) && sfm_osc_heard(s->p, sc, o);
    if (!s->wt_keep)
        return;
    for (;;) {                          /* the frames kept, so that they and half again fit (sfm_wt_fit) */
        f = (s->wt_f + s->wt_step - 1u) / s->wt_step;
        if (s->wt_n * f + (s->wt_n * f >> 1) <= room)
            break;
        if ((s->wt_flags & WTF_SAMPLE) || f <= 2u) {
            s->wt_keep = 0;
            return;
        }
        s->wt_step <<= 1;
    }
}

static void wt_end(sfm_fxp_t *s)      /* its samples are in: shrunk to fit, its mipmaps' room kept */
{
    int16_t *t = s->wt_buf + s->wt_used;
    int size = (int)s->wt_n, frames = (int)((s->wt_f + s->wt_step - 1u) / s->wt_step);
    uint32_t words;
    sfm_wt_t *w = &s->p->wt[s->wt_i / 3][s->wt_i % 3];
    uint32_t crc;
    s->wt_keep = 0;
    /* its name taken at SFM_WT_ID0, then shrunk on (sfm_wt_fit's steps run in order: the same as shrinking at once) */
    if (!sfm_wt_fit(t, &size, &frames, s->wt_flags, s->wt_max0 > SFM_WT_ID0 ? s->wt_max0 : SFM_WT_ID0))
        return;
    crc = sfm_wt_crc(t, (uint32_t)size * (uint32_t)frames);
    if (!sfm_wt_fit(t, &size, &frames, s->wt_flags, s->wt_max0))
        return;
    words = sfm_wt_words(size, frames);
    if (s->wt_used + words > s->wt_cap)
        return;
    w->crc = crc;
    w->size = (uint16_t)size, w->frames = (uint16_t)frames;
    w->flags = (uint16_t)(s->wt_flags & (WTF_SAMPLE | WTF_LOOP));
    w->off = SFM_WT_NONE;
    w->src = t;
    s->wt_used += (words + 3u) & ~3u;   /* (as sfm_poll lays them out: so that it builds them where they are) */
}

static void wt_byte(sfm_fxp_t *s, uint8_t c)
{
    uint32_t at;
    while (s->wt_i < 6 && s->wt_at >= s->wt_len[s->wt_i])
        s->wt_i++, s->wt_at = 0;
    if (s->wt_i >= 6)
        return;
    at = s->wt_at++;
    if (at < 12u) {
        s->wt_h[at] = c;
        if (at == 11u)
            wt_begin(s);
        return;
    }
    if (!s->wt_keep)
        return;
    s->wt_v |= (uint32_t)c << (8 * s->wt_vn++);
    if (s->wt_vn == ((s->wt_flags & WTF_INT16) ? 2 : 4)) {
        uint32_t fr = s->wt_k / s->wt_n, i = s->wt_k % s->wt_n;
        int16_t q;
        if (!(s->wt_flags & WTF_INT16)) {   /* a float: Surge's float2i15_block */
            union { uint32_t u; float f; } x;
            float v;
            x.u = s->wt_v;
            v = x.f * 16384.0f;
            v = v != v ? 0.0f : v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v;
            q = (int16_t)(int)v;
        } else if (s->wt_flags & WTF_INT16_16) {
            q = (int16_t)((int16_t)s->wt_v >> 1);   /* the full 16 bits (i162float_block): to 1/16384 */
        } else {
            q = (int16_t)s->wt_v;
        }
        if (fr % s->wt_step == 0u)
            s->wt_buf[s->wt_used + fr / s->wt_step * s->wt_n + i] = q;
        s->wt_v = 0, s->wt_vn = 0;
        if (++s->wt_k == s->wt_n * s->wt_f)
            wt_end(s);
    }
}

int sfm_fxp_feed(sfm_fxp_t *s, const uint8_t *b, uint32_t n)
{
    uint32_t i;
    if (s->err)
        return s->err;
    for (i = 0; i < n; i++) {
        uint8_t c = b[i];
        uint32_t at = s->pos++;
        if (at == 0 && c == '<') {      /* the XML alone (a Surge .xml, or a test) */
            s->xml_at = 0;
            s->xml_len = 0xFFFFFFFFu;
        }
        if (s->xml_len == 0) {          /* still in the header */
            if (at < sizeof s->head)
                s->head[at] = c;
            if (at == sizeof s->head - 1) {
                const uint8_t *h = s->head;
                if (h[0] != 'C' || h[1] != 'c' || h[2] != 'n' || h[3] != 'K' || h[8] != 'F' || h[9] != 'P' ||
                    h[10] != 'C' || h[11] != 'h' || h[60] != 's' || h[61] != 'u' || h[62] != 'b' || h[63] != '3') {
                    s->err = FXP_ERR_HEADER;
                    return s->err;
                }
                s->xml_at = 92;
                s->xml_len = le32(h + 64);
                {
                    int k;
                    for (k = 0; k < 6; k++)
                        s->wt_len[k] = le32(h + 68 + 4 * k);
                }
                if (s->xml_len == 0 || s->xml_len > (1u << 22)) {
                    s->err = FXP_ERR_HEADER;
                    return s->err;
                }
                {                       /* the program name, for a patch whose <meta> has none */
                    int k;
                    for (k = 0; k < 28 && h[28 + k] && k < 31; k++)
                        s->p->name[k] = (char)h[28 + k];
                    s->p->name[k] = 0;
                }
            }
            continue;
        }
        if (at >= s->xml_at && at - s->xml_at < s->xml_len) {
            if (!s->done)
                xml_char(s, (char)c);
        } else if (at >= s->xml_at && s->xml_len != 0xFFFFFFFFu) {
            wt_byte(s, c);
        }
    }
    return s->done ? FXP_DONE : FXP_MORE;
}

int sfm_fxp_end(sfm_fxp_t *s)
{
    if (s->err)
        return s->err;
    if (!s->done && s->pos == 0)
        return FXP_ERR_XML;
    if (!s->done && s->state != X_TEXT)
        return FXP_ERR_XML;
    sfm_patch_migrate(s->p);
    sfm_patch_limits(s->p);
    return FXP_DONE;
}
