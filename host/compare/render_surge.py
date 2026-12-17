#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Surge XT itself playing the test phrase (phrase.py), offline, through surgepy (Surge's Python bindings).

  render_surge.py PATCH.fxp OUT.wav [--twice]      --twice: a second render to OUT_b.wav, from a new instance (its
                                                   random parts differ: compare.py tells them from real differences)
surgepy is found on PYTHONPATH, else in build/surge-build/src/surge-python (docs/TESTING.md: "Building surgepy").
"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.append(os.path.join(HERE, "..", "..", "build", "surge-build", "src", "surge-python"))
import phrase   # noqa: E402
import wavio    # noqa: E402


def render(path):
    import surgepy
    s = surgepy.createSurge(phrase.SR)
    if not s.loadPatch(path):
        raise SystemExit(f"surgepy: {path} not loaded")
    bs = s.getBlockSize()
    for _ in range(64):                           # (the patch settles: smoothed parameters)
        s.process()
    total = int(phrase.LENGTH * phrase.SR) // bs
    out = np.zeros((total * bs, 2), np.float32)
    ev = sorted(phrase.EVENTS, key=lambda e: e[0])
    k = 0
    for b in range(total):
        t = b * bs / phrase.SR
        while k < len(ev) and ev[k][0] <= t + 1e-9:
            _, n, v = ev[k]
            if n >= 0:
                s.playNote(0, n, v, 0)
            else:
                s.releaseNote(0, -n, 0)
            k += 1
        s.process()
        o = s.getOutput()
        out[b * bs:(b + 1) * bs, 0] = o[0]
        out[b * bs:(b + 1) * bs, 1] = o[1]
    return out


def main(a):
    if len(a) < 2:
        raise SystemExit(__doc__)
    wavio.write(a[1], render(a[0]))
    print(f"surge: {a[0]} into {a[1]}")
    if "--twice" in a:
        b = os.path.splitext(a[1])[0] + "_b.wav"
        wavio.write(b, render(a[0]))
        print(f"surge: again into {b}")


if __name__ == "__main__":
    main(sys.argv[1:])
