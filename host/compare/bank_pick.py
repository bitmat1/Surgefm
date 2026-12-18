#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Chooses the built-in bank from bank_scores.sh's reports and cost_test's timings.

  bank_pick.py COSTS.tsv [N] [--list OUT.txt]

A patch's sound score: over the test phrase's four parts, its level difference from Surge (dB, either way) plus its
log-mel distance beyond Surge's own run to run (dB); lower is closer. Patches with a LIMITED flag (beyond the
effects'), the tutorials and the vocoder's (an audio input), and those with no report are left out. The N (64): the closest 3 of each category, then
the 10 polyphonic patches (8 voices sounding) that cost least a voice, all scoring GOOD or better, then one of each oscillator
type the list lacks, then the closest of the rest, at most 8 a category. Prints the list with each one's score, its
voice cost on this machine (ranked) and the voices the firmware's guess (sfm_voice_guess) gives it on the FM-1."""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_table   # noqa: E402

ROOT = "build/surge/resources/data/patches_factory/"
TYPES = ["Classic", "Sine", "Wavetable", "S&H noise", "Audio in", "FM3", "FM2", "Window", "Modern", "String",
         "Twist", "Alias"]
LIM_FX = 1 << 3  # sfm_patch.h's LIM_FX
GOOD = 3.5       # a score this close or closer: a category's or a cheap polysynth's pick


def osc_types(path):
    x = open(path, "rb").read()
    t = set()
    for s in "ab":
        for o in "123":
            m = re.search(rb"<%s_osc%s_type[^/]*value=\"(\d+)\"" % (s.encode(), o.encode()), x)
            if m:
                t.add(int(m.group(1)))
    return t


def main(a):
    costs, n, out = a[0], 64, None
    if len(a) > 1 and a[1].isdigit():
        n = int(a[1])
    if "--list" in a:
        out = a[a.index("--list") + 1]
    lim_fx = LIM_FX
    pats = []
    for line in open(costs):
        p, lim, base, voice, guess, v = line.rstrip("\n").split("\t")
        rel = p.replace(ROOT, "")
        cat, name = rel.split("/")[0], os.path.basename(p)[:-4]
        if cat in ("Tutorials", "Vocoder") or int(lim) & ~lim_fx:   # (the vocoder's needs an audio input)
            continue
        rep = os.path.join("build/compare/bank", cat + "_" + name.replace(" ", "_"), "report.txt")
        if not os.path.exists(rep):
            continue
        parts, _ = test_table.parse(rep)
        if len(parts) < 4:
            continue
        score = sum(abs(lv) + max(0.0, lm) for lv, lm in parts[:4]) / 4
        g = float(guess)
        pats.append(dict(path=p, cat=cat, name=name, score=score, voice=float(voice), voices=int(v),
                         fm1=min(8, max(1, int(85 / g))) if g > 0 else 8, types=osc_types(p)))
    pats.sort(key=lambda d: d["score"])
    cats = sorted({d["cat"] for d in pats})
    pick, why = [], {}

    def take(d, reason):
        if d not in pick and len(pick) < n:
            pick.append(d)
            why[d["path"]] = reason

    for c in cats:                                  # the closest 3 of each category (close enough: GOOD)
        for d in [d for d in pats if d["cat"] == c and d["score"] <= GOOD][:3]:
            take(d, "closest")
    poly = sorted([d for d in pats if d["score"] <= GOOD and d["voices"] >= 8 and
                   d["cat"] in ("Pads", "Polysynths", "Keys", "Chords", "Plucks")], key=lambda d: d["voice"])
    for d in poly[:10]:                             # cheap polyphonic ones
        take(d, "poly, cheap")
    for t in (2, 5, 6, 7, 8, 9, 10, 11):            # an oscillator type the list lacks
        if not any(t in d["types"] for d in pick):
            for d in pats:
                if t in d["types"]:
                    take(d, "shows " + TYPES[t])
                    break
    for d in pats:                                  # the closest of the rest, 8 a category at most
        if len(pick) >= n:
            break
        if d["score"] <= GOOD and sum(1 for e in pick if e["cat"] == d["cat"]) < 8:
            take(d, "close")
    rank = {d["path"]: i + 1 for i, d in enumerate(sorted(pats, key=lambda d: d["voice"]))}
    pick.sort(key=lambda d: (d["cat"], d["name"]))
    print(f"{len(pats)} candidates; {len(pick)} picked\n")
    print(f"{'category':11} {'patch':28} {'score':>5}  {'cost rank':>9}  {'FM-1 voices':>11}  types / why")
    for d in pick:
        ty = ",".join(TYPES[t] for t in sorted(d["types"]) if t not in (0,))
        print(f"{d['cat']:11} {d['name'][:28]:28} {d['score']:5.1f}  {rank[d['path']]:5}/{len(pats):<3}  "
              f"{d['fm1']:>11}  {ty or '-'} / {why[d['path']]}")
    if out:
        with open(out, "w") as f:
            for d in sorted(pick, key=lambda d: d["path"]):
                f.write(d["path"] + "\n")


if __name__ == "__main__":
    main(sys.argv[1:])
