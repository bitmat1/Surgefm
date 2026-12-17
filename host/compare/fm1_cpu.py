#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The FM-1's CPU on chosen patches (phase 2's measures, docs/NEXT.md): each patch chosen (a number: program change
of the whole list, bank * 128 + program; a .fxp: sent over SysEx, played without saving), N notes held for HOLD
seconds, the live readout (app.c SysEx 0B) read twice a second: the render's peak % of a block (the first core, the
second's wait included), the second core's peak %, voices, voices shed.

  fm1_cpu.py [--notes N] [--hold S] PATCH ...      e.g. fm1_cpu.py 120 165 "build/measure/Bass 2 Reverb2.fxp"
"""
import os
import sys
import time

import mido

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from fxp2syx import frames   # noqa: E402

SF = [0x7D, 0x53, 0x46]
CHORD = [36, 48, 55, 60, 64, 67, 72, 76, 79, 84, 88, 91]


def main(a):
    notes, hold = 8, 4.0
    if "--notes" in a:
        k = a.index("--notes"); notes = int(a[k + 1]); del a[k:k + 2]
    if "--hold" in a:
        k = a.index("--hold"); hold = float(a[k + 1]); del a[k:k + 2]
    inp = mido.open_input([n for n in mido.get_input_names() if "fm" in n.lower() or "surge" in n.lower()][0])
    out = mido.open_output([n for n in mido.get_output_names() if "fm" in n.lower() or "surge" in n.lower()][0])

    def live():
        while inp.poll():
            pass
        out.send(mido.Message("sysex", data=SF + [0x0B]))
        end = time.time() + 1.0
        while time.time() < end:
            m = inp.poll()
            if m is None:
                time.sleep(0.002)
                continue
            d = list(m.data) if m.type == "sysex" else []
            if d[:5] == SF + [0x7F, 0x0B]:
                x = d[6:]
                return {"c0": x[1], "c1": x[2], "v": x[4], "shed": x[5] | x[6] << 7, "patch": x[7] | x[8] << 7,
                        "cpu2": x[11] & 1}
        return None

    def name_of(p):
        return os.path.basename(p)[:-4] if p.endswith(".fxp") else f"patch {p}"

    seen, end = 0, time.time() + 1.5            # another reader (web/debug.html) resets the peaks between ours
    while time.time() < end:
        m = inp.poll()
        if m is None:
            time.sleep(0.005)
        elif m.type == "sysex" and list(m.data[:5]) == SF + [0x7F, 0x0B]:
            seen += 1
    if seen:
        raise SystemExit("fm1_cpu: something else reads the live readout (web/debug.html?): close it first")
    print(f"{'patch':28} {'idle%':>6} {'render%':>8} {'core2%':>7} {'voices':>6} {'shed':>5}")
    for p in a:
        if p.endswith(".fxp"):
            for f in frames(open(p, "rb").read(), 0):
                out.send(mido.Message("sysex", data=f[1:-1]))
                time.sleep(0.03)
        else:
            i = int(p)
            out.send(mido.Message("control_change", control=0, value=i // 128))
            out.send(mido.Message("control_change", control=32, value=0))
            out.send(mido.Message("program_change", program=i % 128))
        time.sleep(2.5)
        live()
        time.sleep(1.0)
        idle = live()
        s0 = idle["shed"]
        for n in CHORD[:notes]:
            out.send(mido.Message("note_on", note=n, velocity=100))
        pk = {"c0": 0, "c1": 0, "v": 0}
        end = time.time() + hold
        while time.time() < end:
            time.sleep(0.5)
            r = live()
            if r:
                for k in pk:
                    pk[k] = max(pk[k], r[k])
                last = r
        for n in CHORD[:notes]:
            out.send(mido.Message("note_off", note=n))
        time.sleep(1.5)
        print(f"{name_of(p)[:28]:28} {idle['c0']:6d} {pk['c0']:8d} {pk['c1'] if last['cpu2'] else -1:7d} {pk['v']:6d} "
              f"{last['shed'] - s0:5d}", flush=True)


if __name__ == "__main__":
    main(sys.argv[1:])
    sys.stdout.flush()
    os._exit(0)
