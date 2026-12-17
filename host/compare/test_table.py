# SPDX-License-Identifier: GPL-3.0-or-later
"""test_table.py DIR PRESET.fxp...: one line a preset from compare_preset.sh's reports (DIR/NAME.txt): per part of the
phrase (held, chord, soft, run), the level difference (dB) and the log-mel distance beyond Surge's own run to run
(dB); then the spectrum bands that differ most. A part over 3 dB in either is marked."""
import os
import re
import sys


def parse(path):
    parts, bands = [], []
    for line in open(path, errors="replace"):
        m = re.match(r"(C3 held \+ release|C-E-G chord|C5 soft|run): level ([+-][\d.]+) dB.*log-mel ([\d.]+) dB "
                     r"\(Surge vs itself ([\d.]+)\)", line)
        if m:
            parts.append((float(m.group(2)), float(m.group(3)) - float(m.group(4))))
        m = re.match(r"\s+spectrum vs reference: (.*)", line)
        if m and "within" not in m.group(1):
            bands.append(m.group(1))
        if line.startswith("== ") and "host against surge" not in line and parts:
            break
    return parts, bands


def main(d, presets):
    print(f"{'preset':26} {'held':>11} {'chord':>11} {'soft':>11} {'run':>11}   (level dB / log-mel dB beyond Surge's own)")
    for p in presets:
        n = os.path.basename(p)[:-4]
        r = os.path.join(d, n + ".txt")
        if not os.path.exists(r):
            continue
        parts, bands = parse(r)
        if len(parts) < 4:
            print(f"{n:26} (no comparison: {r})")
            continue
        cells = []
        bad = False
        for lv, lm in parts[:4]:
            mark = "*" if abs(lv) > 3 or lm > 3 else " "
            bad |= mark == "*"
            cells.append(f"{lv:+5.1f}/{lm:4.1f}{mark}")
        worst = max(bands, key=lambda b: max(int(x) for x in re.findall(r"\+(\d+) dB", b) or [0])) if bands else ""
        print(f"{n:26} {' '.join(cells)}  {worst[:60] if bad else ''}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])
