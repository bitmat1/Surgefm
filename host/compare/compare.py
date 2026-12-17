#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The measures of docs/TESTING.md section 1, part by part of the test phrase (phrase.py), as text; and one picture
of the spectrograms side by side, with each one's spectrum against the reference's (the filter's response).

  compare.py REF.wav B.wav [C.wav] [--base REF_b.wav] [--names surge,host,fm1] [--png OUT.png]

REF is Surge's render; B, C the FM-1's code on the Mac and the FM-1 itself. --base: Surge's second render, whose
differences from REF are the random parts (noise, random LFOs, drift): differences no larger are not real. Each file
is aligned at its first sound (the FM-1's USB audio comes late). numpy and matplotlib only.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import phrase   # noqa: E402
import wavio    # noqa: E402

SR = phrase.SR
NFFT, HOP = 2048, 512


def load(path):
    x, rate = wavio.read(path)
    if rate != SR:
        raise SystemExit(f"{path}: {rate} Hz, not {SR}")
    m = x.mean(axis=1) if x.shape[1] > 1 else x[:, 0]
    return m.astype(np.float64)


def onset(x):
    """the first sample within 40 dB of the peak (its sound's start)"""
    pk = np.max(np.abs(x)) or 1.0
    i = np.argmax(np.abs(x) > pk * 0.01)
    return int(i)


def align(xs):
    """each at its first sound: the reference's onset kept, the others moved to it; all to the reference's length"""
    o0 = onset(xs[0])
    n = len(xs[0])
    out = []
    for x in xs:
        d = onset(x) - o0
        y = x[d:] if d >= 0 else np.concatenate([np.zeros(-d), x])
        y = y[:n] if len(y) >= n else np.concatenate([y, np.zeros(n - len(y))])
        out.append(y)
    return out


def stft(x):
    w = np.hanning(NFFT)
    n = 1 + max(0, (len(x) - NFFT) // HOP)
    fr = np.stack([x[i * HOP:i * HOP + NFFT] * w for i in range(n)])
    return np.abs(np.fft.rfft(fr, axis=1)) ** 2          # power [frames, bins]


def mel_bank(n_mels=64):
    def hz2mel(f):
        return 2595 * np.log10(1 + f / 700)

    def mel2hz(m):
        return 700 * (10 ** (m / 2595) - 1)
    f = np.fft.rfftfreq(NFFT, 1 / SR)
    pts = mel2hz(np.linspace(hz2mel(30), hz2mel(SR / 2), n_mels + 2))
    fb = np.zeros((n_mels, len(f)))
    for k in range(n_mels):
        lo, c, hi = pts[k:k + 3]
        fb[k] = np.clip(np.minimum((f - lo) / (c - lo), (hi - f) / (hi - c)), 0, None)
    return fb


FB = mel_bank()
FREQ = np.fft.rfftfreq(NFFT, 1 / SR)


def db(p):
    return 10 * np.log10(np.maximum(p, 1e-12))


def pitch_cents(seg, note):
    """the strongest peak near the note's fundamental (or its octave): cents from equal temperament"""
    if note is None or len(seg) < 8192:
        return None
    f0 = 440 * 2 ** ((note - 69) / 12)
    n = 1 << int(np.log2(len(seg)))
    n = min(n, 1 << 16)
    sp = np.abs(np.fft.rfft(seg[:n] * np.hanning(n)))
    fq = np.fft.rfftfreq(n, 1 / SR)
    best = None
    for h in (1, 2, 3):
        band = (fq > f0 * h * 0.94) & (fq < f0 * h * 1.06)
        if not band.any():
            continue
        i = np.argmax(np.where(band, sp, 0))
        if 0 < i < len(sp) - 1 and sp[i] > 0:
            a, b, c = np.log(sp[i - 1:i + 2] + 1e-20)
            p = 0.5 * (a - c) / (a - 2 * b + c) if a - 2 * b + c else 0
            f = (i + p) * SR / n / h
            if best is None or sp[i] > best[1]:
                best = (f, sp[i])
    return None if best is None else 1200 * np.log2(best[0] / f0)


def clicks(x):
    """jumps the signal's own slope does not explain: the second difference over 12x its running median"""
    d2 = np.abs(np.diff(x, 2))
    if not len(d2):
        return 0
    k = 256
    med = np.array([np.median(d2[i:i + k]) for i in range(0, len(d2), k)]).repeat(k)[:len(d2)]
    thr = np.maximum(med * 12, 1e-3)
    hits = np.flatnonzero(d2 > thr)
    return int(np.sum(np.diff(hits) > 64) + (len(hits) > 0)) if len(hits) else 0


def third_octave(p_ref, p_b):
    """the ratio of B's average spectrum to the reference's, in 1/3 octaves from 40 Hz: [(Hz, dB)]"""
    out = []
    f = 40.0
    while f < 18000:
        band = (FREQ >= f / 2 ** (1 / 6)) & (FREQ < f * 2 ** (1 / 6))
        if band.any():
            out.append((f, db(p_b[band].sum()) - db(p_ref[band].sum())))
        f *= 2 ** (1 / 3)
    return out


def measures(ref, x, part, note):
    a, b = int(part[1] * SR), int(part[2] * SR)
    r, y = ref[a:b], x[a:b]
    pr, py = stft(r), stft(y)
    er, ey = db(pr.sum(1)), db(py.sum(1))
    lr, ly = db(pr @ FB.T), db(py @ FB.T)
    keep = er > er.max() - 60                             # (the frames that sound)
    sr_, sy = pr.mean(0), py.mean(0)
    cen = lambda s: float((FREQ * s).sum() / max(s.sum(), 1e-20))   # noqa: E731
    hf = lambda s: float(db(s[FREQ > 16000].sum()) - db(s.sum()))   # noqa: E731
    rms = lambda s: 10 * np.log10(np.mean(s ** 2) + 1e-20)          # noqa: E731
    env_c = float(np.corrcoef(er[keep], ey[keep])[0, 1]) if keep.sum() > 3 and np.std(ey[keep]) > 0 else float("nan")
    resp = third_octave(sr_, sy)
    return {
        "level": rms(y) - rms(r),
        "env": env_c,
        "mel": float(np.mean(np.abs(np.clip(lr, lr.max() - 80, None) - np.clip(ly, lr.max() - 80, None))[keep])),
        "cen": (cen(sr_), cen(sy)),
        "hf": (hf(sr_), hf(sy)),
        "cents": (pitch_cents(r, note), pitch_cents(y, note)),
        "clicks": (clicks(r), clicks(y)),
        "resp": resp,
    }


def resp_text(resp, level):
    """the filter: the 1/3-octave bands where B differs from the reference by over 4 dB, the level taken out"""
    out = [(f, d - level) for f, d in resp if abs(d - level) > 4]
    if not out:
        return "within 4 dB"
    runs, cur = [], [out[0]]
    for e in out[1:]:
        if e[0] / cur[-1][0] < 1.3 and np.sign(e[1]) == np.sign(cur[-1][1]):
            cur.append(e)
        else:
            runs.append(cur)
            cur = [e]
    runs.append(cur)
    return ", ".join(f"{r[0][0]:.0f}-{r[-1][0]:.0f} Hz {max((d for _, d in r), key=abs):+.0f} dB" for r in runs[:4])


def fmt(v, f="{:+.1f}"):
    return "-" if v is None or (isinstance(v, float) and np.isnan(v)) else f.format(v)


def main(a):
    names, png, base = None, None, None
    files = []
    i = 0
    while i < len(a):
        if a[i] == "--names":
            names = a[i + 1].split(","); i += 2
        elif a[i] == "--png":
            png = a[i + 1]; i += 2
        elif a[i] == "--base":
            base = a[i + 1]; i += 2
        else:
            files.append(a[i]); i += 1
    if len(files) < 2:
        raise SystemExit(__doc__)
    names = names or [os.path.splitext(os.path.basename(f))[0] for f in files]
    xs = [load(f) for f in files]
    if base:
        xs.append(load(base))
    xs = align(xs)
    if base:
        bx = xs.pop()
    ref = xs[0]
    print(f"reference: {names[0]} ({files[0]})")
    for k in range(1, len(xs)):
        print(f"\n== {names[k]} against {names[0]}")
        for p, part in enumerate(phrase.PARTS):
            m = measures(ref, xs[k], part, phrase.PART_NOTE[p])
            noise = f" (Surge vs itself {measures(ref, bx, part, None)['mel']:.1f})" if base else ""
            print(f"{part[0]}: level {fmt(m['level'])} dB, envelope r {fmt(m['env'], '{:.2f}')}, "
                  f"log-mel {m['mel']:.1f} dB{noise}")
            print(f"  brightness {m['cen'][0]:.0f} -> {m['cen'][1]:.0f} Hz, above 16 kHz {m['hf'][0]:.0f} -> "
                  f"{m['hf'][1]:.0f} dB, pitch {fmt(m['cents'][0])} -> {fmt(m['cents'][1])} cents, clicks "
                  f"{m['clicks'][0]} -> {m['clicks'][1]}")
            print(f"  spectrum vs reference: {resp_text(m['resp'], m['level'])}")
    png = png or os.path.splitext(files[1])[0] + "_compare.png"
    picture(xs, names, png)
    print(f"\npicture: {png}")


def picture(xs, names, png):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    n = len(xs)
    fig, ax = plt.subplots(2, n, figsize=(5 * n, 7), gridspec_kw={"height_ratios": [3, 1.3]}, squeeze=False)
    p0 = stft(xs[0])
    top = db(p0).max()
    for k, x in enumerate(xs):
        p = stft(x)
        t = np.arange(p.shape[0]) * HOP / SR
        a = ax[0][k]
        a.pcolormesh(t, FREQ / 1000, db(p).T, vmin=top - 90, vmax=top, shading="auto", cmap="magma")
        a.set_yscale("symlog", linthresh=1.0)
        a.set_ylim(0.03, SR / 2000)
        a.set_title(names[k])
        a.set_xlabel("s")
        a.set_ylabel("kHz")
        for _, s, e in phrase.PARTS:
            a.axvline(s, color="w", lw=0.5, alpha=0.5)
        b = ax[1][k]
        for _, s, e in phrase.PARTS:
            i0, i1 = int(s * SR / HOP), int(e * SR / HOP)
            r = third_octave(p0[i0:i1].mean(0), p[i0:i1].mean(0))
            b.semilogx([f for f, _ in r], [d for _, d in r], lw=1)
        b.axhline(0, color="k", lw=0.5)
        b.set_ylim(-30, 30)
        b.set_xlabel("Hz")
        b.set_ylabel(f"dB vs {names[0]}")
        b.legend([p[0] for p in phrase.PARTS], fontsize=6)
    fig.tight_layout()
    fig.savefig(png, dpi=90)


if __name__ == "__main__":
    main(sys.argv[1:])
