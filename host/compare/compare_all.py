#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Many presets against Surge at once, as numbers only (compare_preset.sh does one, with a picture and a report).

  compare_all.py run ENGINE_TEST OUT.tsv [PATCH.fxp ...]    each patch rendered by ENGINE_TEST (a build of
        host/engine_test.c) against Surge's render of it: a line each, by part of the phrase. With no patches: the
        factory patches (not Templates, MPE) and the test presets (build/testpresets). Surge's two renders are kept in
        build/compare/bank/CATEGORY_NAME/ (as bank_scores.sh's) and used again; SurgeFM's are not kept.
  compare_all.py diff OLD.tsv NEW.tsv [--all]               what changed between two runs: the totals, the patches whose
        score moved most. A score: the mean over the parts of |level dB| + the log-mel distance beyond Surge's own.

A change to the engine: run it with the engine_test built before and after, then diff. COMPARE_JOBS: how many at a time
(default: the cores less two). About a minute and a half for all of them once Surge's renders are there.
"""
import csv
import glob
import multiprocessing as mp
import os
import subprocess
import sys
import tempfile
import warnings

warnings.filterwarnings("ignore", category=RuntimeWarning)   # (a silent part's correlation: numpy divides by 0)
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
sys.path.insert(0, HERE)
COLS = ["name", "score"] + [f"{m}{p}" for p in range(4) for m in ("lv", "mel", "clk")]


def surge_dir(fxp):
    cat = os.path.basename(os.path.dirname(fxp))
    name = f"{cat}_{os.path.splitext(os.path.basename(fxp))[0].replace(' ', '_')}"
    return name, os.path.join(ROOT, "build", "compare", "bank", name)


def one(job):
    engine, fxp = job
    import compare
    import phrase
    name, d = surge_dir(fxp)
    a, b = os.path.join(d, "surge.wav"), os.path.join(d, "surge_b.wav")
    if not (os.path.exists(a) and os.path.exists(b)):
        os.makedirs(d, exist_ok=True)
        subprocess.run([sys.executable, os.path.join(HERE, "render_surge.py"), fxp, a, "--twice"], check=False,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if not (os.path.exists(a) and os.path.exists(b)):
        return [name, "no surge render"]
    with tempfile.TemporaryDirectory() as t:
        w = os.path.join(t, "host.wav")
        r = subprocess.run([engine, "--wav", w, "--phrase", fxp], stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL, check=False)
        if r.returncode or not os.path.exists(w):
            return [name, "no host render"]
        ref, x, base = compare.align([compare.load(a), compare.load(w), compare.load(b)])
    row, score = [], 0.0
    for part in phrase.PARTS:
        m = compare.measures(ref, x, part, None)
        own = compare.measures(ref, base, part, None)["mel"]
        mel = max(m["mel"] - own, 0.0)
        row += [f"{m['level']:.2f}", f"{mel:.2f}", str(m["clicks"][1] - m["clicks"][0])]
        score += min(abs(m["level"]), 40.0) + mel
    return [name, f"{score / len(phrase.PARTS):.2f}"] + row


def run(engine, out, fxps):
    if not fxps:
        base = os.path.join(ROOT, "build", "surge", "resources", "data", "patches_factory")
        fxps = [f for f in glob.glob(os.path.join(base, "**", "*.fxp"), recursive=True)
                if "/Templates/" not in f and "/MPE/" not in f]
        fxps += glob.glob(os.path.join(ROOT, "build", "testpresets", "*.fxp"))
    engine = os.path.abspath(engine)
    jobs = int(os.environ.get("COMPARE_JOBS", max(1, (os.cpu_count() or 4) - 2)))
    with mp.Pool(jobs) as pool:
        rows = sorted(pool.imap_unordered(one, [(engine, f) for f in sorted(fxps)], chunksize=2))
    with open(out, "w", newline="") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(COLS)
        w.writerows(rows)
    s = sorted(float(r[1]) for r in rows if len(r) > 2)
    print(f"{len(s)} compared, {len(rows) - len(s)} not; score median {s[len(s) // 2]:.2f}, "
          f"mean {sum(s) / len(s):.2f}, worst tenth from {s[len(s) * 9 // 10]:.2f}")


def read(path):
    with open(path, newline="") as f:
        return {r["name"]: r for r in csv.DictReader(f, delimiter="\t") if r["lv0"]}


def diff(old, new, everything):
    a, b = read(old), read(new)
    both = sorted(set(a) & set(b))
    d = sorted((float(b[n]["score"]) - float(a[n]["score"]), n) for n in both)
    better, worse = [x for x in d if x[0] < -0.3], [x for x in d if x[0] > 0.3]
    same = sum(all(a[n][c] == b[n][c] for c in COLS[1:]) for n in both)
    mean = lambda t: sum(float(t[n]["score"]) for n in both) / len(both)   # noqa: E731
    print(f"{len(both)} patches: mean score {mean(a):.2f} -> {mean(b):.2f}; {len(better)} closer to Surge, "
          f"{len(worse)} further (by over 0.3), {same} the same to every digit")
    n = len(d) if everything else 12
    for title, part in (("closer", better[:n]), ("further", worse[::-1][:n])):
        if part:
            print(title + ":")
        for x, name in part:
            print(f"  {name:44} {float(a[name]['score']):6.2f} -> {float(b[name]['score']):6.2f}  level by part "
                  + " ".join(f"{a[name][f'lv{p}']}>{b[name][f'lv{p}']}" for p in range(4)))


if __name__ == "__main__":
    if len(sys.argv) >= 4 and sys.argv[1] == "run":
        run(sys.argv[2], sys.argv[3], sys.argv[4:])
    elif len(sys.argv) >= 4 and sys.argv[1] == "diff":
        diff(sys.argv[2], sys.argv[3], "--all" in sys.argv)
    else:
        raise SystemExit(__doc__)
