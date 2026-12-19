#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""fm1_profile.py [PATCH ...] [--voices 1,4,8] [--hold S] [--out FILE]: where the FM-1's CPU goes (phase 6, step 1).

For each patch and each voice count: the patch loaded, that many notes held (S seconds, 8 by default: two of the
debug log's 3-second windows), then the last full window's lines read: a block's parts ("blk": the scenes, the first
core's voices, its wait for the second core, the effects, the output), a voice's parts ("voice ...": the copy and
routes, pitch, envelopes, LFOs, oscillators, mixer, filter set, gains, filter block), each oscillator type's and
effect slot's longest block, and the live readout (render %, its peak, core 2 %). Also a row with no note (0 voices).
All in % of a 32-sample block (5.8 ms); voice parts are per voice on the first core.

PATCH: a number in the patch list (0..63 the built-in bank, 64.. the sent one) or a name in web/factory_bank.js.
With none: Pad 6 (pad), Digibass (wavetable bass), Fundament (wavetable lead), Quantization Choice (Window); add a
Twist patch sent from the librarian by its number. Plays notes: ask the owner first (it is loud).
Writes a TSV (--out, build/compare/profile.tsv by default) and prints the table. Close web/debug.html meanwhile."""
import os
import re
import sys
import time

import mido

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fm1_debug import FM1  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
DEFAULT = ["Pad 6", "Digibass", "Fundament", "Quantization Choice"]
KEYS = [48, 55, 60, 64, 67, 72, 76, 79, 84, 52, 59, 71]
VPART = ["copy", "pitch", "env", "lfo", "osc", "mix", "fset", "gain", "fblk"]
OSC = ["classic", "sine", "wavetable", "s&h", "audio", "fm3", "fm2", "window", "modern", "string", "twist", "alias"]


def bank_names():
    t = open(os.path.join(ROOT, "web", "factory_bank.js")).read()
    return [os.path.basename(p)[:-4] for p in re.findall(r'"([^"]+\.fxp)"', t)]


def parse(lines):
    """the last full 3-second window's numbers from the log's lines"""
    r = {"fx": {}, "osc": {}}
    for _, t in lines:
        w = t.split()
        if t.startswith("blk scn"):
            r["blk"] = [int(w[2]), int(w[4]), int(w[6]), int(w[8])]
        elif t.startswith("blk out"):
            r["out"] = int(w[2])
        elif t.startswith("voice copy"):
            r["v0"] = [int(w[2]), int(w[4]), int(w[6]), int(w[8])]
        elif t.startswith("voice osc"):
            r["v1"] = [int(w[2]), int(w[4]), int(w[6])]
        elif t.startswith("voice gain"):
            r["v2"] = [int(w[2]), int(w[4])]
        elif t.startswith("fx slot"):
            r["fx"][int(w[2])] = (int(w[4]), int(w[5].rstrip("%")))
        elif t.startswith("osc type"):
            r["osc"][int(w[2])] = float(w[3].rstrip("%"))
        elif t.startswith("voice rest avg"):
            r["rest"] = float(w[3].rstrip("%"))
        elif t.startswith("window set") or t.startswith("string set"):
            r["parts"] = t
        elif t.startswith("win n") or t.startswith("win m"):
            r["parts2"] = r.get("parts2", "") + " " + t
        elif t.startswith("twist avg"):
            r["twist"] = (int(w[2]) / 10, int(w[4]) / 10)
        elif t.startswith("xrun") or t.startswith("overload"):
            r.setdefault("over", []).append(t)
    return r


def measure(f, patch, nv, hold):
    keys = KEYS[:nv]
    for n in keys:
        f.out.send(mido.Message("note_on", note=n, velocity=100))
    t0 = time.time()
    lines, live = [], []
    while time.time() - t0 < hold:
        lines += [(t - (t0 - f.t0), x) for t, x in f.log_once(show=False)]
        a = f.live_raw()
        if a and time.time() - t0 > 1.0:
            live.append(a)
        time.sleep(0.2)
    for n in keys:
        f.out.send(mido.Message("note_off", note=n))
    r = parse([(t, x) for t, x in lines if t > 3.2])   # (a later window's line replaces an earlier one's)
    r["over"] = [t for _, t in lines if t.startswith("xrun") or t.startswith("overload")]
    if live:
        r["render"] = sum(a[0] for a in live) / len(live)
        r["peak"] = max(a[1] for a in live)
        r["core2"] = sum(a[2] for a in live) / len(live)
        r["voices"] = max(a[3] for a in live)
        r["shed"] = live[-1][5] | live[-1][6] << 7
    time.sleep(2.5)                          # the release
    f.log_once(show=False)
    return r


def row(name, nv, r):
    b = r.get("blk", [0, 0, 0, 0]) + [r.get("out", 0)]
    v = r.get("v0", [0] * 4) + r.get("v1", [0] * 3) + r.get("v2", [0] * 2)
    fx = sum(p for _, p in r["fx"].values())
    return [name, nv, r.get("voices", 0), round(r.get("render", 0), 1), r.get("peak", 0), round(r.get("core2", 0), 1),
            *(x / 10 for x in b), *(x / 10 for x in v),
            " ".join(f"{OSC[t] if t < len(OSC) else t}:{p}" for t, p in sorted(r["osc"].items())),
            " ".join(f"s{s}/t{ty}:{p}" for s, (ty, p) in sorted(r["fx"].items())), fx,
            r.get("shed", 0), len(r["over"]), r.get("parts", "") + " " + r.get("parts2", "")]


HEAD = ["patch", "keys", "voices", "render%", "peak%", "core2%", "scenes", "voices1", "wait2", "fx", "out",
        *("v_" + p for p in VPART), "osc types (longest %)", "fx slots (longest %)", "fx sum", "shed", "overloads", "osc parts"]


def main(a):
    vs, hold, out, pats = [1, 4, 8], 8.0, os.path.join(ROOT, "build", "compare", "profile.tsv"), []
    i = 0
    while i < len(a):
        if a[i] == "--voices": vs = [int(x) for x in a[i + 1].split(",")]; i += 2
        elif a[i] == "--hold": hold = float(a[i + 1]); i += 2
        elif a[i] == "--out": out = a[i + 1]; i += 2
        elif a[i] in ("-h", "--help"): raise SystemExit(__doc__)
        else: pats.append(a[i]); i += 1
    names = bank_names()
    todo = []
    for p in pats or DEFAULT:
        if p.isdigit():
            todo.append((int(p), names[int(p)] if int(p) < len(names) else f"#{p}"))
        elif p in names:
            todo.append((names.index(p), p))
        else:
            raise SystemExit(f"{p}: not in web/factory_bank.js (give its number)")
    f = FM1()
    f.log_once(show=False)
    rows = []
    for num, name in todo:
        f.out.send(mido.Message("control_change", control=0, value=num // 128))
        f.out.send(mido.Message("control_change", control=32, value=0))
        f.out.send(mido.Message("program_change", program=num % 128))
        time.sleep(3.0)
        loaded = [t for _, t in f.log_once(show=False) if t.startswith("load")]
        if loaded:
            name = loaded[-1].split(" ", 2)[-1] or name
        print(f"-- {num} {name}", flush=True)
        for nv in [0] + vs:
            if nv == 0:                       # no note: the effects' and scenes' own cost
                f.log_once(show=False)
                t0, lines, live = time.time(), [], []
                while time.time() - t0 < 3.5:
                    lines += f.log_once(show=False)
                    x = f.live_raw()
                    if x: live.append(x)
                    time.sleep(0.2)
                r = parse(lines)
                r["over"] = []
                if live:
                    r["render"] = sum(x[0] for x in live) / len(live); r["peak"] = max(x[1] for x in live)
                    r["core2"] = sum(x[2] for x in live) / len(live)
            else:
                r = measure(f, num, nv, hold)
            rows.append(row(name, nv, r))
            print("  " + "  ".join(f"{h}={x}" for h, x in zip(HEAD[1:], rows[-1][1:]) if x not in ("", 0, 0.0)),
                  flush=True)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w") as fo:
        fo.write("\t".join(HEAD) + "\n")
        for r in rows:
            fo.write("\t".join(str(x) for x in r) + "\n")
    print(f"wrote {out}")


if __name__ == "__main__":
    main(sys.argv[1:])
    sys.stdout.flush()
    os._exit(0)
