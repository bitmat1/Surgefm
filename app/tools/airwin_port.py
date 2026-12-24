#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes app/dsp/sfm_aw.c: Airwindows algorithms (Surge's libs/airwindows, MIT, Copyright Chris Johnson) translated to
float C for the FM-1: each one's state as a struct (double and long double as float), its constructor's start values,
its setParameter and its processReplacing, with every member reached through the state (w->), the maths through
fmath.h (aw_* below) and every floating literal a float. Phase 7.

    python3 app/tools/airwin_port.py [SURGE_DIR]     (default build/surge)

Only algorithms in ALGOS are written; each is named by Surge's streamed id (its place in
AirWinBaseClass_pluginRegistry.cpp), which a patch stores as the effect's first parameter."""
import os
import re
import sys

FAST = ["Logical4", "ToTape6"]   # (Surge's patches use them most: 115 and 54; minsize cost them 20 %)
ALGOS = ["Logical4", "Capacitor", "ToTape6", "Mojo", "NCSeventeen", "Drive", "DeRez2", "IronOxide5", "Air",
         "DrumSlam", "BitGlitter", "Point", "Pressure4", "ButterComp2", "Density", "ToVinyl4", "GrooveWear",
         "Focus", "Compresaturator", "Pop", "ADClip7",   # (the last three: 80-180 KB of buffers, in the arena)
         "Galactic", "Chamber", "Verbity", "Melt"]
# Cut down: run at 22.05 kHz between the slot's half-band filters (sfm_fx.c airwin_run), the dry mixed there at the full
# rate by the wet parameter ("wet": its index, Galactic's 1 - (1 - E)^3); the arrays of `half_from` values or more
# halved and int16 at 1/q (the arena's zeroing their start: the constructor's loops over them dropped); `edits`: text
# changes to processReplacing first (the lengths and the vibrato in samples halved, the lowpass's per-sample
# coefficient for the same time constant, the dry mix taken out).
DRY = [('if (wet < 1.0) {inputSampleL *= wet; inputSampleR *= wet;}', ''), ('if (dry < 1.0) {drySampleL *= dry; drySampleR *= dry;}', ''), ('inputSampleL += drySampleL;', '(void)drySampleL;'), ('inputSampleR += drySampleR;', '(void)drySampleR;')]  # (the algorithm's own dry mix taken out: the slot mixes)
HALF = {
    "Galactic": dict(wet=4, q=2048.0, half_from=600, edits=[
        ("double size = (D*1.77)+0.1;", "double size = ((D*1.77)+0.1)*0.5;"),
        ("delayM = 256;", "delayM = 128;"),
        ("+1.0)*127;", "+1.0)*63.5;"),
        ("vibM += (oldfpd*drift);", "vibM += (oldfpd*drift*2.0);"),
        ("double lowpass = pow(1.00001-(1.0-B),2.0)/sqrt(overallscale);",
         "double lowpass = pow(1.00001-(1.0-B),2.0); lowpass = 1.0-((1.0-lowpass)*(1.0-lowpass));"),
        ("if (wet < 1.0) {", "if (0) {")]),
    # Chamber, Verbity: Surge's "both at full volume" mix (mix 1: wet 2W, dry 2 - 2W, each at most 1)
    "Chamber": dict(wet=4, mix=1, q=2048.0, half_from=600, edits=[
        ("delayE = 19900*size;", "delayE = 9950*size;"),
        ("double highpass = (pow(C,2.0))/sqrt(overallscale);",
         "double highpass = pow(C,2.0); highpass = 1.0-((1.0-highpass)*(1.0-highpass));"),
        ("double lowpass = (1.0-pow(D,2.0))/sqrt(overallscale);",
         "double lowpass = 1.0-pow(D,2.0); lowpass = 1.0-((1.0-lowpass)*(1.0-lowpass));"),
        ("double interpolate = size*0.381966011250105;",
         "double interpolate = size*0.381966011250105; interpolate *= interpolate;")] + DRY),
    "Verbity": dict(wet=3, mix=1, q=2048.0, half_from=600, edits=[
        ("double size = (A*1.77)+0.1;", "double size = ((A*1.77)+0.1)*0.5;"),
        ("double lowpass = (1.0-pow(C,2.0))/sqrt(overallscale);",
         "double lowpass = 1.0-pow(C,2.0); lowpass = 1.0-((1.0-lowpass)*(1.0-lowpass));"),
        ("double interpolate = pow(C,2.0)*0.618033988749894848204586;",
         "double interpolate = pow(C,2.0)*0.618033988749894848204586; interpolate *= interpolate;"),
        ("thunderL = (thunderL*0.99)", "thunderL = (thunderL*0.9801)"),
        ("thunderR = (thunderR*0.99)", "thunderR = (thunderR*0.9801)")] + DRY),
    # Melt at the full rate, its lines int16 (128 KB; "full": not halved, its own dry mix)
    "Melt": dict(full=True, q=2048.0, half_from=600, edits=[
        ("dL[gcount+16000] = dL[gcount] = inputSampleL;", "dL[gcount+16000] = inputSampleL; dL[gcount] = inputSampleL;"),
        ("dR[gcount+16000] = dR[gcount] = inputSampleR;", "dR[gcount+16000] = inputSampleR; dR[gcount] = inputSampleR;")]),
}
# Left out: BussColors4 (9 patches): its convolutions are 20 KB of code, more than the flash has room for

HERE = os.path.dirname(os.path.abspath(__file__))
SURGE = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "..", "build", "surge")
SRC = os.path.join(SURGE, "libs", "airwindows", "src")
OUT = os.path.join(HERE, "..", "dsp", "sfm_aw.c")
OUTH = os.path.join(HERE, "..", "dsp", "sfm_aw.h")

TYPES = r"(?:long double|double|float|unsigned long|unsigned int|uint32_t|int32_t|VstInt32|long|int|bool)"


def registry():
    s = open(os.path.join(SRC, "AirWinBaseClass_pluginRegistry.cpp")).read()
    s = s[s.index("std::string gnPitch"):]
    return [n.split("::")[0] for n in re.findall(r"reg\.emplace_back\(create<([\w:]+)>, id\+\+", s)]


def shown_names():
    """each id's name as Surge shows it"""
    s = open(os.path.join(SRC, "AirWinBaseClass_pluginRegistry.cpp")).read()
    s = s[s.index("std::string gnPitch"):]
    return re.findall(r'reg\.emplace_back\(create<[\w:]+>,\s*id\+\+,\s*[^,]+,\s*[^,]+,\s*"([^"]+)"', s)


def strip_comments(s):
    s = re.sub(r"/\*.*?\*/", " ", s, flags=re.S)
    return re.sub(r"//[^\n]*", "", s)


def braced(s, i):
    """the text between the brace at or after i and its match"""
    i = s.index("{", i)
    d = 0
    for j in range(i, len(s)):
        if s[j] == "{":
            d += 1
        elif s[j] == "}":
            d -= 1
            if d == 0:
                return s[i + 1:j]
    raise ValueError("unbalanced")


def consts(h):
    """the header's enums and constants (array sizes)"""
    out = {}
    for body in re.findall(r"enum\s*\w*\s*\{([^}]*)\}", h):
        n = 0
        for item in body.split(","):
            item = item.strip()
            if not item:
                continue
            m = re.match(r"(\w+)\s*(?:=\s*(.+))?$", item)
            if not m:
                continue
            if m.group(2):
                try:
                    n = int(eval(m.group(2), {}, dict(out)))
                except Exception:
                    continue
            out[m.group(1)] = n
            n += 1
    for m in re.finditer(r"(?:static\s+)?const(?:expr)?\s+int\s+(\w+)\s*=\s*([^;]+);", h):
        out[m.group(1)] = int(eval(m.group(2), {}, dict(out)))
    for m in re.finditer(r"#define\s+(\w+)\s+(\d+)\s*$", h, re.M):
        out[m.group(1)] = int(m.group(2))
    return out


def members(h, cs):
    """the private members: [(ctype, name, dims)]"""
    body = h[h.index("private:"):]
    body = body[:body.index("};")]
    out = []
    for decl in body.split(";"):
        decl = " ".join(decl.split())
        m = re.match(r"^(static\s+)?(const\s+)?" + r"(" + TYPES + r")\s+(.+)$", decl)
        if not m or m.group(1) or m.group(2):
            continue
        t = m.group(3)
        ct = {"long double": "float", "double": "float", "float": "float", "bool": "int", "VstInt32": "int32_t",
              "long": "int32_t", "unsigned long": "uint32_t", "unsigned int": "uint32_t"}.get(t, t)
        for v in m.group(4).split(","):
            v = v.strip()
            mm = re.match(r"(\w+)\s*((?:\[[^\]]+\])*)\s*(?:=.*)?$", v)
            if not mm:
                continue
            dims = [str(eval(d, {}, dict(cs))) for d in re.findall(r"\[([^\]]+)\]", mm.group(2))]
            out.append((ct, mm.group(1), dims))
    return out


MATH = {"pow": "aw_pow", "sin": "aw_sin", "cos": "aw_cos", "tan": "aw_tan", "asin": "aw_asin", "acos": "aw_acos",
        "atan": "f_atan", "log": "aw_log", "log10": "aw_log10", "exp": "aw_exp", "sqrt": "aw_sqrt", "fabs": "f_abs",
        "floor": "f_floor", "fmin": "f_min", "fmax": "f_max", "tanh": "aw_tanh", "sinh": "aw_sinh"}


def translate(code, mem, cs, locals_ok=True):
    s = strip_comments(code)
    s = s.replace("getSampleRate()", "44100.0")
    s = re.sub(r"\brand\(\)\s*\*\s*UINT32_MAX", "aw_rand32()", s)
    s = re.sub(r"\(\s*double\s*\)\s*RAND_MAX", "AW_RAND_MAX", s)
    s = re.sub(r"\bRAND_MAX\b", "AW_RAND_MAX", s)
    s = re.sub(r"\brand\(\)", "aw_rand()", s)
    s = re.sub(r"\bM_PI_2\b", "1.57079632679", s)
    s = re.sub(r"\bM_PI\b", "3.14159265358979", s)
    s = re.sub(r"\blong double\b", "float", s)
    s = re.sub(r"\bdouble\b", "float", s)
    s = re.sub(r"\bVstInt32\b", "int32_t", s)
    s = re.sub(r"\bbool\b", "int", s)
    s = re.sub(r"\btrue\b", "1", s)
    s = re.sub(r"\bfalse\b", "0", s)
    s = re.sub(r"\bstd::", "", s)
    for k, v in MATH.items():
        s = re.sub(r"(?<![\w.>])" + k + r"\s*\(", v + "(", s)
    # a declaration straight after a case label (C wants a statement there)
    s = re.sub(r"\b((?:case\s+[^:;]+|default)\s*:)(?!:)", r"\1;", s)
    # floating literals as float
    s = re.sub(r"(?<![\w.])((?:\d+\.\d*|\.\d+)(?:[eE][-+]?\d+)?|\d+[eE][-+]?\d+)[lLfF]?(?![\w.])", r"\1f", s)
    # a quantiser that steps down one step at a time (BitGlitter, DeRez2: up to 600 a sample, too slow for the FM-1):
    # the same steps at once, as the count it would have taken
    s = re.sub(r"while\s*\(\s*([\w>-]+)\s*>\s*0\s*\)\s*\{\s*\1\s*-=\s*([\w>.-]+)\s*;\s*\}",
               r"if (\1 > 0) \1 -= aw_steps(\1, \2);", s)
    s = re.sub(r"while\s*\(\s*([\w>-]+)\s*<\s*0\s*\)\s*\{\s*\1\s*\+=\s*([\w>.-]+)\s*;\s*\}",
               r"if (\1 < 0) \1 += aw_steps(-\1, \2);", s)
    # header constants
    for k, v in cs.items():
        s = re.sub(r"\b" + k + r"\b", str(v), s)
    # members through the state, but not where a local of the same name is declared
    names = {n for _, n, _ in mem}
    local = set(re.findall(r"\b(?:float|int|int32_t|uint32_t)\s+(\w+)\s*(?:[=;,\[])", s))
    clash = names & local
    if clash:
        raise ValueError("locals shadow members: %s" % sorted(clash))
    for n in sorted(names, key=len, reverse=True):
        s = re.sub(r"(?<![\w.>])" + n + r"\b(?!\s*\()", "w->" + n, s)
    return s


def q16(s, small, q=0.0):
    """the int16 arrays' writes rounded at q, their reads back to float"""
    ix = r"(\[(?:[^\[\]]|\[[^\[\]]*\])*\])"   # (an index, one level of brackets inside: Melt's position[29])
    for n in small:
        s = re.sub(r"w->%s%s\s*=\s*([^;]*);" % (n, ix),
                   lambda m: "@@%s%s = aw_q16(%s, %.1ff);" % (n, m.group(1), m.group(2), q), s)
        s = re.sub(r"w->%s%s" % (n, ix), lambda m: "((float)w->%s%s * %.9ff)" % (n, m.group(1), 1.0 / q), s)
        s = s.replace("@@%s[" % n, "w->%s[" % n)
    return s


def algo(name, sid):
    h = open(os.path.join(SRC, name + ".h")).read()
    c = open(os.path.join(SRC, name + ".cpp")).read()
    p = open(os.path.join(SRC, name + "Proc.cpp")).read()
    hs = strip_comments(h)
    cs = consts(hs)
    mem = members(hs, cs)
    np_ = int(re.search(r"kNumParameters\s*=\s*(\d+)", hs).group(1))
    # the constructor's body, up to its VST set-up
    i = c.index(name + "::" + name + "(")
    ctor = braced(c, c.index(")", c.index("AudioEffectX", i)))
    ctor = ctor.split("_canDo.insert")[0]
    # setParameter's cases
    sp = braced(c, c.index("::setParameter("))
    cases = []
    for m in re.finditer(r"case\s+kParam(\w)\s*:\s*(.*?)break\s*;", strip_comments(sp), re.S):
        cases.append((ord(m.group(1)) - ord("A"), m.group(2).replace("value", "v")))
    # integral parameters: (index, upper bound)
    integ = None
    if "isParameterIntegral" in c:
        ib = strip_comments(braced(c, c.index("::isParameterIntegral(")))
        ub = strip_comments(braced(c, c.index("::parameterIntegralUpperBound(")))
        m = re.search(r"kParam(\w)", ib)
        u = re.search(r"return\s+(\d+)", ub)
        if m:
            integ = (ord(m.group(1)) - ord("A"), int(u.group(1)))
        else:                           # (ADClip7: "index == 3")
            integ = (int(re.search(r"index\s*==\s*(\d+)", ib).group(1)), int(u.group(1)))
    # processReplacing, without its in/out set-up
    body = braced(p, p.index("::processReplacing("))
    body = re.sub(r"float\s*\*\s*(in1|in2|out1|out2)\s*=\s*(inputs|outputs)\[\d\]\s*;", "", body)
    for a, b in (("inputs[0]", "in1"), ("inputs[1]", "in2"), ("outputs[0]", "out1"), ("outputs[1]", "out2")):
        body = body.replace(a, b)
    body = re.sub(r"//\s*begin 32 bit stereo floating point dither.*?//\s*end 32 bit stereo floating point dither",
                  "", body, flags=re.S | re.I)
    hf = HALF.get(name)
    small = set()
    if hf:
        for a, b in hf["edits"]:
            assert a in body, (name, a)
            body = body.replace(a, b)
        small = {n for _, n, d in mem if d and int(d[0]) >= hf["half_from"]}
        cut = 1 if hf.get("full") else 2
        mem = [(("int16_t" if n in small else t), n, ([str(int(d[0]) // cut + 2)] + d[1:] if n in small else d))
               for t, n, d in mem]
    # (the denormal guard's noise, 1e-17 x fpd: as float it would be audible; zero instead)
    out = []
    out.append("/* ---------------------------------------------------------------- %s (id %d, %s.h, %sProc.cpp) */"
               % (name, sid, name, name))
    out.append("typedef struct {")
    for t, n, dims in mem:
        out.append("    %s %s%s;" % (t, n, "".join("[%s]" % d for d in dims)))
    out.append("} aw_%s_t;" % name)
    out.append("")
    out.append("static void aw_%s_init(void *st)\n{\n    aw_%s_t *w = (aw_%s_t *)st;" % (name, name, name))
    names = {n for _, n, _ in mem}
    keep = []
    for st in strip_comments(ctor).split(";"):   # (a start value for a member the header no longer has: dropped)
        m = re.match(r"\s*(\w+)\s*(?:\[[^\]]*\])?\s*=", st)
        if m and m.group(1) not in names and not re.search(r"\b(?:for|while|if)\b", st):
            continue
        keep.append(st)
    ini = translate(";".join(keep), mem, cs).rstrip()
    if small:
        ini = re.sub(r"for\s*\(int count = 0; count < (\d+); count\+\+\)\s*\{[^}]*\}",
                     lambda m: "" if int(m.group(1)) >= hf["half_from"] - 1 else m.group(0), ini)
    out.append(q16(ini, small))
    out.append("}\n")
    out.append("static void aw_%s_set(void *st, int i, float v)\n{\n    aw_%s_t *w = (aw_%s_t *)st;\n    switch (i) {"
               % (name, name, name))
    for k, stmt in cases:
        out.append("    case %d: %s break;" % (k, translate(stmt, mem, cs).strip()))
    out.append("    default: break;\n    }\n}\n")
    out.append("static void aw_%s_run(void *st, float *in1, float *in2, float *out1, float *out2, int32_t sampleFrames)"
               "\n{\n    aw_%s_t *w = (aw_%s_t *)st;" % (name, name, name))
    out.append(q16(translate(body, mem, cs).rstrip(), small, hf["q"] if hf else 0))
    out.append("}\n")
    # its parameters' names and start values (the constructor's A = ...)
    pn = {}
    gp = strip_comments(braced(c, c.index("::getParameterName(")))
    for m in re.finditer(r'case\s+kParam(\w)\s*:\s*vst_strncpy\s*\(\s*text\s*,\s*"([^"]*)"', gp):
        pn[ord(m.group(1)) - ord("A")] = m.group(2).upper()
    dv = {}
    for m in re.finditer(r"\b([A-J])\s*=\s*([-0-9.eE]+)\s*;", strip_comments(ctor)):
        dv[ord(m.group(1)) - ord("A")] = float(m.group(2))
    names_c = ", ".join('"%s"' % pn.get(i, "-")[:13] for i in range(np_))
    defs_c = ", ".join(("%.6g" % dv.get(i, 0.5)).rstrip(".") + ("" if "." in "%.6g" % dv.get(i, 0.5) else ".0") + "f"
                       for i in range(np_))
    entry = "    {%d, sizeof(aw_%s_t), %d, %d, %d, %d, %d, aw_%s_init, aw_%s_set, aw_%s_run, {%s}, {%s}}," % (
        sid, name, np_, integ[0] if integ else -1, integ[1] if integ else 0,
        hf["wet"] + 1 if hf and not hf.get("full") else 0, hf.get("mix", 0) if hf else 0,
        name, name, name, names_c, defs_c)
    return "\n".join(out), entry


HEAD = """/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Generated by app/tools/airwin_port.py from Surge XT's libs/airwindows: do not edit. Airwindows is
 * Copyright (c) Chris Johnson (airwindows), MIT licence (THIRD-PARTY.md); Surge XT's copy Copyright 2018-2024 its authors.
 * Each algorithm in float (Airwindows computes in double): its state, start values, parameters and samples. */
#include <stdint.h>
#include "fmath.h"
#include "sfm_aw.h"
#if SFM_DEVICE                          /* (flash is short: every function here for size) */
#define AW_OS __attribute__((minsize))
#else
#define AW_OS
#endif

#define AW_RAND_MAX 32767
static uint32_t aw_seed = 22222u;
static int aw_rand(void) { aw_seed = aw_seed * 1103515245u + 12345u; return (int)(aw_seed >> 16 & 0x7FFFu); }
static uint32_t aw_rand32(void) { aw_seed = aw_seed * 1664525u + 1013904223u; return aw_seed | 16386u; }
#define AW_UNUSED __attribute__((unused))
/* (the steps of size d a loop takes to bring x > 0 to 0 or below, times d) */
AW_UNUSED static inline int16_t aw_q16(float x, float q)
{
    x *= q;
    x = x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x;
    return (int16_t)(x < 0.0f ? x - 0.5f : x + 0.5f);
}
static inline float aw_steps(float x, float d) { return -f_floor(-x / d) * d; }
static inline float aw_sin(float x) { return f_clamp(f_sin_turn(x * 0.159154943f), -1.0f, 1.0f); }  /* (1 + sin: an index, never under 0) */
static inline float aw_cos(float x) { return f_cos_turn(x * 0.159154943f); }
static inline float aw_tan(float x) { return f_tan_pi(x * 0.318309886f); }
static inline float aw_sqrt(float x) { return x > 0.0f ? f_sqrt(x) : 0.0f; }
static inline float aw_asin(float x)
{
    x = f_clamp(x, -1.0f, 1.0f);
    return f_abs(x) >= 1.0f ? x * 1.57079633f : f_atan(x / f_sqrt(1.0f - x * x));
}
AW_UNUSED static inline float aw_acos(float x) { return 1.57079633f - aw_asin(x); }
static inline float aw_log(float x) { return f_log2(x) * 0.693147181f; }
AW_UNUSED static inline float aw_log10(float x) { return f_log2(x) * 0.301029996f; }
static inline float aw_exp(float x) { return f_exp2(x * 1.44269504f); }
AW_UNUSED static inline float aw_tanh(float x)
{
    float e = aw_exp(-2.0f * f_abs(x)), t = (1.0f - e) / (1.0f + e);
    return x < 0.0f ? -t : t;
}
AW_UNUSED static inline float aw_sinh(float x) { float e = aw_exp(x); return 0.5f * (e - 1.0f / e); }
/* pow as C's: a negative base with a whole exponent keeps its sign's parity */
static inline float aw_pow(float x, float y)
{
    float r;
    int32_t n;
    if (x == 0.0f)
        return y > 0.0f ? 0.0f : 1.0f;
    if (y == 1.0f)
        return x;
    if (y == 2.0f)
        return x * x;
    if (x > 0.0f)
        return f_exp2(y * f_log2(x));
    n = (int32_t)y;
    if ((float)n != y)
        return 0.0f;
    r = f_exp2(y * f_log2(-x));
    return n & 1 ? -r : r;
}

"""


HEADER = """/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Generated by app/tools/airwin_port.py: do not edit. Airwindows (Surge's libs/airwindows, MIT): the algorithms SurgeFM
 * plays, in float (sfm_aw.c). id: Surge's streamed id, the effect's first parameter in a patch. */
#ifndef SFM_AW_H
#define SFM_AW_H
#include <stdint.h>

typedef struct {
    uint16_t id;                        /* Surge's id */
    uint32_t size;                      /* the state's bytes */
    int8_t np, int_p, int_max;          /* parameters; the one that is whole (-1: none), its largest value */
    int8_t half;                        /* 1 + its wet parameter: run at half the rate, the dry mixed by the slot */
    int8_t mix;                         /* how the slot mixes it: 0 Galactic's 1 - (1 - W)^3, 1 "both full" (2W, 2 - 2W) */
    void (*init)(void *st);             /* the state's start values (on zeroed memory) */
    void (*set)(void *st, int i, float v);   /* parameter i, 0..1 */
    void (*run)(void *st, float *in1, float *in2, float *out1, float *out2, int32_t n);
    const char *pn[10];                 /* its parameters' names (Surge's, upper case) */
    float def[10];                      /* their start values */
} sfm_aw_t;

#define SFM_AW_IDS %d                   /* Surge's ids, 0..SFM_AW_IDS - 1 */
extern const sfm_aw_t sfm_aw_algos[];
extern const int sfm_aw_n;
extern const char *const sfm_aw_names[SFM_AW_IDS];
const sfm_aw_t *sfm_aw_find(int id);    /* 0: not played */

/* the algorithm a patch names is one SurgeFM plays */
static inline int sfm_aw_known(int id)
{
    switch (id) {
%s
        return 1;
    default:
        return 0;
    }
}

#endif
"""


def main():
    reg = registry()
    parts, entries = [HEAD], []
    for a in ALGOS:
        sid = reg.index(a)
        code, e = algo(a, sid)
        parts.append(code)
        entries.append(e)
    shown = shown_names()
    assert len(shown) == len(reg), (len(shown), len(reg))
    parts.append("const sfm_aw_t sfm_aw_algos[] = {\n" + "\n".join(entries) + "\n};\n"
                 "const int sfm_aw_n = (int)(sizeof sfm_aw_algos / sizeof sfm_aw_algos[0]);\n\n"
                 "/* every id's name as Surge shows it (those not played too: a patch may name them) */\n"
                 "const char *const sfm_aw_names[SFM_AW_IDS] = {\n" +
                 "\n".join("    \"%s\"," % n.upper()[:15] for n in shown) + "\n};\n\n"
                 "const sfm_aw_t *sfm_aw_find(int id)\n{\n    for (int i = 0; i < sfm_aw_n; i++)\n"
                 "        if (sfm_aw_algos[i].id == id)\n            return &sfm_aw_algos[i];\n    return 0;\n}\n"
                 "")
    text = "\n".join(parts).replace("\nstatic void aw_", "\nAW_OS static void aw_")
    for a in FAST:                      # the most used of the heavy ones: their sample loop at full speed
        text = text.replace("\nAW_OS static void aw_%s_run(" % a, "\nstatic void aw_%s_run(" % a)
    open(OUT, "w").write(text)
    ids = sorted(reg.index(a) for a in ALGOS)
    open(OUTH, "w").write(HEADER % (len(reg), "\n".join("    case %d: /* %s */" % (i, reg[i]) for i in ids)))
    print("wrote", OUT, len(ALGOS), "algorithms")


main()
