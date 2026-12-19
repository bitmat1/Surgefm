# SPDX-License-Identifier: GPL-3.0-or-later
"""make_test_presets.py OUTDIR: Surge's Init Saw with one feature changed each, saved as .fxp by Surge itself (surgepy),
to compare SurgeFM with Surge feature by feature (test_presets.sh). Run with build/surge-build's surgepy on PYTHONPATH."""
import os
import sys

import surgepy

INIT = "/Library/Application Support/Surge XT/patches_factory/Templates/Init Saw.fxp"

# Surge's enums (SurgeStorage.h, FilterConfiguration.h, Effect.h), as SurgeFM's sfm_patch.h has them
OSC = dict(classic=0, sine=1, wavetable=2, shnoise=3, fm3=5, fm2=6, window=7, modern=8, string=9, twist=10, alias=11)
FT = dict(lp12=1, lp24=2, ladder=3, hp12=4, hp24=5, bp12=6, notch=7, comb=8, snh=9)
WS = dict(soft=1, hard=2, asym=3, sine=4, digital=5)
FBC = dict(serial1=0, serial2=1, serial3=2, dual1=3, dual2=4, stereo=5, ring=6, wide=7)
FX = dict(neuron=15, chow=18, delay=1, reverb1=2, phaser=3, rotary=4, distortion=5, eq=6, freqshift=7, conditioner=8, chorus=9,
          reverb2=11, flanger=12, ringmod=13, geq=16, resonator=17, exciter=19, combulator=21, treemonster=24, waveshaper=25, mstool=26)


def variants():
    """name, [(path, value)]: a path is a list of keys into getPatch()"""
    o1 = ["scene", 0, "osc", 0]
    f1, f2 = ["scene", 0, "filterunit", 0], ["scene", 0, "filterunit", 1]
    v = [("osc_classic_saw", [])]
    v += [("osc_classic_square", [(o1 + ["p", 0], 1.0)])]                     # shape: square
    v += [("osc_classic_unison5", [(o1 + ["p", 6], 5.0), (o1 + ["p", 5], 0.2)])]   # 5 voices, detune 0.2
    for t in ("sine", "wavetable", "shnoise", "fm2", "fm3", "modern"):
        v += [("osc_" + t, [(o1 + ["type"], float(OSC[t]))])]
    v += [("osc_sine_feedback", [(o1 + ["type"], float(OSC["sine"])), (o1 + ["p", 1], 0.5)])]
    v += [("osc_sine_unison3", [(o1 + ["type"], float(OSC["sine"])), (o1 + ["p", 6], 3.0)])]
    wi = [(o1 + ["type"], float(OSC["window"]))]     # Window: p0 morph, p1 formant, p2 window, p3/p4 cuts
    v += [("osc_window", wi)]
    v += [("osc_window_formant", wi + [(o1 + ["p", 1], 12.0)])]
    v += [("osc_window_saw", wi + [(o1 + ["p", 2], 5.0)])]
    v += [("osc_window_morph", wi + [(o1 + ["p", 0], 0.5)])]
    v += [("osc_window_formant_down", wi + [(o1 + ["p", 1], -12.8)])]
    v += [("osc_window_unison2", wi + [(o1 + ["p", 6], 2.0), (o1 + ["p", 5], 0.03)])]
    v += [("osc_window_unison3", wi + [(o1 + ["p", 6], 3.0), (o1 + ["p", 5], 0.2)])]
    st = [(o1 + ["type"], float(OSC["string"]))]     # String: p0 exciter, p1 level, p2/p3 decays, p4 detune,
    v += [("osc_string", st)]                         # p5 balance, p6 stiffness
    v += [("osc_string_sine", st + [(o1 + ["p", 0], 2.0)])]
    v += [("osc_string_stiff", st + [(o1 + ["p", 6], 0.5)])]
    v += [("osc_string_soft", st + [(o1 + ["p", 6], -0.5)])]
    v += [("osc_string_long", st + [(o1 + ["p", 2], 1.0), (o1 + ["p", 3], 0.98), (o1 + ["p", 5], 0.5)])]
    v += [("osc_string_bowed", st + [(o1 + ["p", 0], 7.0), (o1 + ["p", 1], 0.6)])]
    v += [("osc_string_pink", st + [(o1 + ["p", 0], 8.0), (o1 + ["p", 1], 0.7), (o1 + ["p", 6], -0.3)])]
    v += [("osc_string_lowexc", st + [(o1 + ["p", 1], 0.3), (o1 + ["p", 4], 0.5)])]
    tw = [(o1 + ["type"], float(OSC["twist"]))]       # Twist: p0 engine, p1-p3 harmonics, timbre, morph (-1..1),
    lpg = [(o1 + ["p", 5], "on"), (o1 + ["p", 5], 0.5), (o1 + ["p", 6], 0.5)]   # p4 aux mix, p5-p6 the LPG
    hm = lambda h, t, m: [(o1 + ["p", 1], h), (o1 + ["p", 2], t), (o1 + ["p", 3], m)]
    v += [("osc_twist", tw)]
    v += [("osc_twist_ws", tw + [(o1 + ["p", 0], 1.0)] + hm(0.2, 0.4, -0.3))]
    v += [("osc_twist_fm", tw + [(o1 + ["p", 0], 2.0)] + hm(0.1, 0.3, 0.2))]
    v += [("osc_twist_formant", tw + [(o1 + ["p", 0], 3.0)] + hm(-0.2, 0.3, 0.5))]
    v += [("osc_twist_harmonic", tw + [(o1 + ["p", 0], 4.0)] + hm(0.3, -0.2, 0.4))]
    v += [("osc_twist_chords", tw + [(o1 + ["p", 0], 6.0)] + hm(0.1, 0.2, 0.0))]
    v += [("osc_twist_speech", tw + [(o1 + ["p", 0], 7.0)] + hm(-0.5, 0.0, 0.3))]
    v += [("osc_twist_swarm", tw + [(o1 + ["p", 0], 8.0)] + hm(-0.3, 0.2, 0.4))]
    v += [("osc_twist_noise", tw + [(o1 + ["p", 0], 9.0)] + hm(0.0, 0.3, 0.2))]
    v += [("osc_twist_particle", tw + [(o1 + ["p", 0], 10.0)] + hm(-0.4, 0.2, 0.3))]
    v += [("osc_twist_string", tw + [(o1 + ["p", 0], 11.0)] + hm(-0.2, 0.3, 0.4))]
    v += [("osc_twist_stereo", tw + [(o1 + ["p", 0], 1.0), (o1 + ["p", 4], "ext"), (o1 + ["p", 4], 0.3)])]
    v += [("osc_twist_lpg", tw + lpg)]
    for e, n in ((11, "string"), (12, "modal"), (13, "kick"), (14, "snare"), (15, "hihat"), (2, "fm")):
        v += [(f"osc_twist_{n}_lpg", tw + [(o1 + ["p", 0], float(e))] + hm(0.0, 0.2, 0.3) + lpg)]
    al = [(o1 + ["type"], float(OSC["alias"]))]      # Alias: p0 wave, p1 wrap, p2 mask, p3 threshold, p4 bits
    v += [("osc_alias_sine", al)]
    v += [("osc_alias_ramp_mask", al + [(o1 + ["p", 0], 1.0), (o1 + ["p", 2], 0.3), (o1 + ["p", 3], 0.6)])]
    v += [("osc_alias_pulse", al + [(o1 + ["p", 0], 2.0), (o1 + ["p", 1], 0.3), (o1 + ["p", 3], 0.5)])]
    v += [("osc_alias_noise", al + [(o1 + ["p", 0], 3.0), (o1 + ["p", 3], 0.2)])]
    v += [("osc_alias_tx4", al + [(o1 + ["p", 0], 12.0)])]
    v += [("osc_alias_additive", al + [(o1 + ["p", 0], 17.0)])]
    v += [("osc_alias_crush", al + [(o1 + ["p", 4], 4.0)])]
    v += [("osc_alias_unison3", al + [(o1 + ["p", 6], 3.0), (o1 + ["p", 5], 0.2)])]
    for t in ("lp12", "lp24", "ladder", "hp12", "hp24", "bp12", "notch", "comb", "snh"):
        v += [("filt_" + t, [(f1 + ["type"], float(FT[t])), (f1 + ["cutoff"], -12.0), (f1 + ["resonance"], 0.6)])]
    v += [("filt_lp24_envmod", [(f1 + ["type"], float(FT["lp24"])), (f1 + ["cutoff"], -30.0),
                                (f1 + ["envmod"], 48.0)])]
    v += [("filt_two_serial", [(f1 + ["type"], float(FT["lp12"])), (f2 + ["type"], float(FT["hp12"])),
                               (f2 + ["cutoff"], -24.0)])]
    for t in ("soft", "hard", "asym", "sine", "digital"):
        v += [("ws_" + t, [(["scene", 0, "wsunit", "type"], float(WS[t])), (["scene", 0, "wsunit", "drive"], 12.0)])]
    for t in ("dual1", "stereo", "ring", "wide"):
        v += [("route_" + t, [(["scene", 0, "filterblock_configuration"], float(FBC[t])),
                              (f1 + ["type"], float(FT["lp12"])), (f2 + ["type"], float(FT["bp12"]))])]
    v += [("route_serial2_feedback", [(["scene", 0, "filterblock_configuration"], float(FBC["serial2"])),
                                      (["scene", 0, "feedback"], 0.5), (f1 + ["type"], float(FT["lp12"]))])]
    v += [("mix_noise", [(["scene", 0, "mute_noise"], 0.0), (["scene", 0, "level_noise"], 0.7)])]
    v += [("mix_ring12", [(["scene", 0, "mute_ring_12"], 0.0), (["scene", 0, "mute_o2"], 0.0),
                          (["scene", 0, "osc", 1, "pitch"], 7.0)])]
    v += [("env_analog", [(["scene", 0, "adsr", 0, "mode"], 1.0), (["scene", 0, "adsr", 0, "a"], -2.0),
                          (["scene", 0, "adsr", 0, "r"], 0.0)])]
    v += [("env_slow", [(["scene", 0, "adsr", 0, "a"], 0.0), (["scene", 0, "adsr", 0, "d"], 0.0),
                        (["scene", 0, "adsr", 0, "s"], 0.5), (["scene", 0, "adsr", 0, "r"], 1.0)])]
    for t in ("delay", "reverb1", "reverb2", "chorus", "phaser", "flanger", "distortion", "eq", "rotary",
              "freqshift", "conditioner", "ringmod", "geq", "waveshaper", "resonator", "treemonster", "combulator", "exciter", "neuron", "chow"):
        v += [("fx_" + t, [(["fx", 0, "type"], float(FX[t]))])]
    for name, sid, n in airwindows():   # each Airwindows algorithm SurgeFM plays, its parameters at 0.7
        v += [("fx_aw_" + name.lower(), [(["fx", 0, "type"], 14.0), (["fx", 0, "p", 0], float(sid))] +
               [(["fx", 0, "p", i + 1], 0.7) for i in range(n)])]
    return v


def airwindows():
    """(name, Surge's id, its parameters) of each algorithm app/tools/airwin_port.py ports"""
    import re
    src = "build/surge/libs/airwindows/src/"
    reg = open(src + "AirWinBaseClass_pluginRegistry.cpp").read()
    reg = reg[reg.index("std::string gnPitch"):]
    names = [n.split("::")[0] for n in re.findall(r"reg\.emplace_back\(create<([\w:]+)>, id\+\+", reg)]
    port = open("app/tools/airwin_port.py").read()
    algos = re.findall(r'"(\w+)"', port[port.index("ALGOS = ["):port.index("]", port.index("ALGOS = ["))])
    out = []
    for a in algos:
        h = open(src + a + ".h").read()
        out.append((a, names.index(a), int(re.search(r"kNumParameters\s*=\s*(\d+)", h).group(1))))
    return out


def param(patch, path):
    p = patch
    for k in path:
        p = p[k]
    return p


def main(out):
    os.makedirs(out, exist_ok=True)
    s = surgepy.createSurge(44100)
    for name, sets in variants():
        s.loadPatch(INIT)
        for _ in range(4):
            s.process()
        patch = s.getPatch()
        for stage in (0, 1, 2):         # types first: a new type sets its own parameters' defaults as the engine runs;
            for path, val in sets:      # then an effect's first parameter (Airwindows: its algorithm, its defaults)
                if (0 if path[-1] == "type" else 1 if path[-2:] == ["fx", 0][:0] + ["p", 0] else 2) == stage:
                    if val == "on":     # (a deactivatable parameter turned on, an extendable one extended)
                        s.setDeactivated(param(patch, path), False)
                    elif val == "ext":
                        s.setExtend(param(patch, path), True)
                    else:
                        s.setParamVal(param(patch, path), val)
            for _ in range(8):
                s.process()
            patch = s.getPatch()        # (the parameters' names and ranges as the new types have them)
        s.savePatch(os.path.join(out, name + ".fxp"))
        shown = ", ".join(f"{param(patch, p).getName() if hasattr(param(patch, p), 'getName') else p[-1]}="
                          f"{s.getParamDisplay(param(patch, p))}" for p, _ in sets)
        print(f"{name}: {shown}")
    sys.stdout.flush()
    os._exit(0)


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "build/testpresets")
