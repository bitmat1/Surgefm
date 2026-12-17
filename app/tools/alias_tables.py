#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes app/dsp/sfm_alias.h: the Alias oscillator's tables (Surge's AliasOscillator.cpp): its 8-bit sine, and the
seven "TX" waves it builds at init from SineOscillator::valueFromSinAndCos (modes 28, 2, 29, 4, 30, 6, 31), in float
as Surge does. Surge XT is Copyright 2018-2024 its authors."""
import os
import numpy as np

f32 = np.float32
SINE = """7F 82 85 88 8B 8F 92 95 98 9B 9E A1 A4 A7 AA AD B0 B3 B6 B8 BB BE C1 C3 C6 C8 CB CD D0 D2 D5 D7
D9 DB DD E0 E2 E4 E5 E7 E9 EB EC EE EF F1 F2 F4 F5 F6 F7 F8 F9 FA FB FB FC FD FD FE FE FE FE FE
FF FE FE FE FE FE FD FD FC FB FB FA F9 F8 F7 F6 F5 F4 F2 F1 EF EE EC EB E9 E7 E5 E4 E2 E0 DD DB
D9 D7 D5 D2 D0 CD CB C8 C6 C3 C1 BE BB B8 B6 B3 B0 AD AA A7 A4 A1 9E 9B 98 95 92 8F 8B 88 85 82
7F 7C 79 76 73 6F 6C 69 66 63 60 5D 5A 57 54 51 4E 4B 48 46 43 40 3D 3B 38 36 33 31 2E 2C 29 27
25 23 21 1E 1C 1A 19 17 15 13 12 10 0F 0D 0C 0A 09 08 07 06 05 04 03 03 02 01 01 00 00 00 00 00
00 00 00 00 00 00 01 01 02 03 03 04 05 06 07 08 09 0A 0C 0D 0F 10 12 13 15 17 19 1A 1C 1E 21 23
25 27 29 2C 2E 31 33 36 38 3B 3D 40 43 46 48 4B 4E 51 54 57 5A 5D 60 63 66 69 6C 6F 73 76 79 7C""".split()


def m28(s, c):
    sw = f32(1) if s >= 0 else f32(-1)
    pm = f32(1) if f32(s * c) < 0 else f32(-1)
    return f32(sw + f32(pm * c))


def mode(m, s, c):
    if m == 2:
        return s if s >= 0 else f32(0)
    if m in (4, 6):
        v = f32(f32(2) * f32(s * c)) if s >= 0 else f32(0)
        return abs(v) if m == 6 else v
    if m == 28:
        return m28(s, c)
    if m == 29:
        fh = f32(1) if s >= 0 else f32(0)
        q2 = s >= 0 and c <= 0
        return f32(fh + f32(fh * f32(c * f32(-1 + 2 * (1 if q2 else 0)))))
    if m in (30, 31):
        s2, c2 = f32(f32(2) * f32(s * c)), f32(f32(1) - f32(f32(2) * f32(s * s)))
        v = m28(s2, c2) if s >= 0 else f32(0)
        return abs(v) if m == 31 else v


def main():
    dph = f32(2.0 * np.pi / 255)
    rows = []
    for i in range(7):
        wf = i // 2 + 28 if i % 2 == 0 else i + 1
        t = []
        for k in range(256):
            x = f32(f32(k) * dph)
            r = mode(wf, f32(np.sin(x)), f32(np.cos(x)))
            t.append(int((float(r) + 1) * 0.5 * 255))
        rows.append(t)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "dsp", "sfm_alias.h")
    fmt = lambda t: ",\n".join("    " + ", ".join("0x%02X" % v for v in t[j:j + 16]) for j in range(0, 256, 16))  # noqa: E731
    with open(out, "w") as f:
        f.write("/* SPDX-License-Identifier: GPL-3.0-or-later */\n/* The Alias oscillator's tables (Surge's "
                "AliasOscillator.cpp), written by app/tools/alias_tables.py: do not edit. */\n")
        f.write("static const uint8_t alias_sine[256] = {\n" + fmt([int(v, 16) for v in SINE]) + "\n};\n")
        f.write("static const uint8_t alias_tx[7][256] = {\n" + ",\n".join("  {\n" + fmt(t) + "\n  }" for t in rows)
                + "\n};\n")


main()
