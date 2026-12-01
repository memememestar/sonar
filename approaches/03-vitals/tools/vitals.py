#!/usr/bin/env python3
"""Offline analysis for approach #3 (breathing by echo phase tracking). Same pipeline as core/sc_vitals.c.

  python tools/vitals.py rec.wav                  # stereo WAV from VitalScope / `vitals --record` (L mic, R tones)
  python tools/vitals.py rec.wav --tones 1500 1700 --window 40 --start 10
  python tools/vitals.py --demo demo.wav          # write a synthetic scene, then analyse it
  python tools/vitals.py rec.wav --out plot.png   # save the figure instead of showing it

Plots: I/Q of each tone (an arc = something moving), chest-motion trace with breathing / heart bands,
rate spectrum, and a rolling estimate over the whole recording.
Needs numpy, scipy, matplotlib.
"""
import argparse
import sys

import numpy as np
from scipy.io import wavfile

BB_RATE, AN_RATE = 100.0, 10.0
BR, HR = (0.1, 0.7), (0.8, 2.0)
DETECT_DB = 12.0


def read_wav(path):
    sr, x = wavfile.read(path)
    if x.dtype.kind == "i":
        x = x / float(np.iinfo(x.dtype).max)
    x = x.astype(np.float64)
    if x.ndim == 1:
        return sr, x, None
    return sr, x[:, 0], x[:, 1]


def detect_tones(ref, sr, maxn=4):
    n = min(len(ref), 1 << 15)
    p = np.abs(np.fft.rfft(ref[:n] * np.hanning(n))) ** 2
    tones, top = [], p.max()
    for _ in range(maxn):
        b = int(np.argmax(p[1:-1])) + 1
        if p[b] < top * 0.01:
            break
        a, c, d = np.log(p[b - 1:b + 2] + 1e-30)
        o = 0.5 * (a - d) / (a - 2 * c + d) if a - 2 * c + d else 0
        f = (b + o) * sr / n
        tones.append(round(f) if abs(f - round(f)) < 0.4 else f)
        w = int(30 * n / sr)
        p[max(0, b - w):b + w + 1] = 0
        if p.max() == 0:
            break
    return tones


def baseband(mic, sr, f):
    """complex baseband at ~100 Hz, |z| = tone amplitude"""
    D = int(round(sr / BB_RATE))
    n = len(mic) // D * D
    t = np.arange(n) / sr
    z = mic[:n] * np.exp(-2j * np.pi * f * t)
    return 2 * z.reshape(-1, D).mean(axis=1), sr / D


def analyse_tone(z_bb, bb_rate, f, baseline_s=12.0):
    R = int(round(bb_rate / AN_RATE))
    an = bb_rate / R
    z = z_bb[: len(z_bb) // R * R].reshape(-1, R).mean(axis=1)
    N = len(z)
    out = {"level_db": 20 * np.log10(np.abs(z).mean() + 1e-12)}
    # clock drift: common rotation
    dphi = np.angle(np.sum(z[1:] * np.conj(z[:-1])))
    out["drift_ppm"] = dphi * an / (2 * np.pi * f) * 1e6
    z = z * np.exp(-1j * dphi * np.arange(N))
    # circle fit for large arcs
    ang, span, resid = circle_angle(z)
    # baseline (centred moving average, shrinking at the edges)
    H = int(baseline_s * an / 2)
    c = np.concatenate([[0], np.cumsum(z)])
    i = np.arange(N)
    a, b = np.maximum(0, i - H), np.minimum(N - 1, i + H)
    base = (c[b + 1] - c[a]) / (b - a + 1)
    w = z / base - 1
    w -= w.mean()
    out["mod_db"] = 10 * np.log10(np.mean(np.abs(w) ** 2) + 1e-30)
    cov = np.cov(np.vstack([w.real, w.imag]))
    th = 0.5 * np.arctan2(2 * cov[0, 1], cov[0, 0] - cov[1, 1])
    s = w.real * np.cos(th) + w.imag * np.sin(th)
    use_angle = span > 1.2 and resid < 0.2
    if use_angle:
        s = ang
        out["depth_mm"] = span * (343.0 / f) / (4 * np.pi) * 1000
    s = s - np.polyval(np.polyfit(np.arange(N), s, 1), np.arange(N))
    out.update(w=w, s=s, rate=an, method=int(use_angle))
    return out


def circle_angle(z):
    x, y = z.real - z.real.mean(), z.imag - z.imag.mean()
    A = np.column_stack([x, y, np.ones_like(x)])
    sol, *_ = np.linalg.lstsq(A, -(x ** 2 + y ** 2), rcond=None)
    cx, cy = -sol[0] / 2, -sol[1] / 2
    rad = np.sqrt(max(cx ** 2 + cy ** 2 - sol[2], 0))
    resid = np.sqrt(np.mean((np.hypot(x - cx, y - cy) - rad) ** 2)) / rad if rad > 0 else 1
    ang = np.unwrap(np.arctan2(y - cy, x - cx))
    span = np.percentile(ang, 95) - np.percentile(ang, 5)
    return ang, span, resid


NFFT = 4096


def spectrum(s, rate):
    p = np.abs(np.fft.rfft(s * np.hanning(len(s)), NFFT)) ** 2 + 1e-30
    return np.fft.rfftfreq(NFFT, 1 / rate), p


def peak(f, p, lo, hi, excl=0.0):
    m = (f >= lo) & (f <= hi)
    if excl > 0:
        for k in range(2, 9):
            m &= np.abs(f - k * excl) >= 0.06
    idx = np.where(m)[0]
    b = idx[np.argmax(p[idx])]
    a, c, d = 10 * np.log10(p[b - 1:b + 2])
    o = np.clip(0.5 * (a - d) / (a - 2 * c + d), -0.5, 0.5) if a - 2 * c + d else 0
    return (b + o) * (f[1] - f[0]), p[b]


def estimate(tone_results):
    best = None
    for k, t in enumerate(tone_results):
        f, p = spectrum(t["s"], t["rate"])
        med = np.median(p[(f >= 0.05) & (f <= 4.0)])
        fb, pk = peak(f, p, *BR)
        t.update(f=f, p=p, med=med, breath_hz=fb, snr=10 * np.log10(pk / med))
        if best is None or t["snr"] > tone_results[best]["snr"]:
            best = k
    t = tone_results[best]
    fh, ph = peak(t["f"], t["p"], *HR, excl=t["breath_hz"] if t["snr"] >= DETECT_DB else 0)
    return best, fh, 10 * np.log10(ph / t["med"])


def bandpass(s, rate, lo, hi):
    X = np.fft.rfft(s, NFFT)
    f = np.fft.rfftfreq(NFFT, 1 / rate)
    e = 0.05
    g = np.clip(np.minimum((f - (lo - e)) / e, ((hi + e) - f) / e), 0, 1)
    g = 0.5 - 0.5 * np.cos(np.pi * g)
    return np.fft.irfft(X * g, NFFT)[: len(s)]


def make_demo(path, seconds=60, tones=(1500, 1700), amp=0.3, chest_db=-40, rate=15, depth_mm=5, drift_ppm=10, sr=48000):
    t = np.arange(int(seconds * sr)) / sr
    x = depth_mm * 1e-3 * np.sin(2 * np.pi * rate / 60 * t) + 0.3e-3 * np.sin(2 * np.pi * 1.2 * t)
    tau = 2 * (1.0 + x) / 343
    a = amp / len(tones)
    scale = 1 + drift_ppm * 1e-6
    mic, ref = np.zeros_like(t), np.zeros_like(t)
    for k, f in enumerate(tones):
        w = 2 * np.pi * f
        mic += a * 0.5 * np.sin(w * scale * t + 1.3 * (k + 1))
        mic += a * 0.5 * 10 ** (chest_db / 20) * np.sin(w * scale * (t - tau))
        ref += a * np.sin(w * t)
    mic += 0.002 * np.random.default_rng(1).standard_normal(len(t))
    wavfile.write(path, sr, np.column_stack([mic, ref]).astype(np.float32))
    print(f"wrote {path}: {seconds} s, tones {tones} Hz, chest echo {chest_db} dB, {rate}/min, {depth_mm} mm, drift {drift_ppm} ppm")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("wav", nargs="?")
    ap.add_argument("--tones", type=float, nargs="+")
    ap.add_argument("--window", type=float, default=30, help="analysis window, s (default 30)")
    ap.add_argument("--start", type=float, help="window start, s (default: last window of the file)")
    ap.add_argument("--demo", metavar="OUT_WAV", help="write a synthetic recording and analyse it")
    ap.add_argument("--out", help="save figure to this file instead of showing it")
    a = ap.parse_args()
    if a.demo:
        make_demo(a.demo)
        a.wav = a.demo
    if not a.wav:
        ap.error("give a WAV file or --demo")

    sr, mic, ref = read_wav(a.wav)
    tones = a.tones or (detect_tones(ref, sr) if ref is not None else None)
    if not tones:
        sys.exit("mono file: pass --tones")
    print(f"{a.wav}: {len(mic) / sr:.1f} s at {sr} Hz, tones {tones} Hz")

    bbs = [baseband(mic, sr, f) for f in tones]
    bb_rate = bbs[0][1]
    nwin = int(a.window * bb_rate)
    i0 = int(a.start * bb_rate) if a.start is not None else max(0, len(bbs[0][0]) - nwin)
    res = [analyse_tone(z[i0:i0 + nwin], bb_rate, f) for (z, _), f in zip(bbs, tones)]
    best, heart_hz, heart_snr = estimate(res)
    for k, (t, f) in enumerate(zip(res, tones)):
        print(f"{'>' if k == best else ' '} {f:7.1f} Hz: level {t['level_db']:6.1f} dBFS  moving part {t['mod_db']:6.1f} dB  "
              f"breath {t['breath_hz'] * 60:5.1f}/min SNR {t['snr']:5.1f} dB  drift {t['drift_ppm']:5.1f} ppm"
              + (f"  phase-wrap mode, chest motion {t['depth_mm']:.1f} mm" if t["method"] else ""))
    b = res[best]
    detected = b["snr"] >= DETECT_DB
    print(f"breathing: {'DETECTED' if detected else 'not detected'}  {b['breath_hz'] * 60:.1f}/min  (SNR {b['snr']:.1f} dB, threshold {DETECT_DB})")
    print(f"heart (experimental): {heart_hz * 60:.0f}/min  (SNR {heart_snr:.1f} dB{'' if heart_snr >= DETECT_DB else ', not reliable'})")

    # rolling estimate over the whole file (5 s steps)
    roll_t, roll_bpm, roll_snr = [], [], []
    for j in range(int(10 * bb_rate), len(bbs[0][0]) + 1, int(5 * bb_rate)):
        rr = [analyse_tone(z[max(0, j - nwin):j], bb_rate, f) for (z, _), f in zip(bbs, tones)]
        k, _, _ = estimate(rr)
        roll_t.append(j / bb_rate); roll_bpm.append(rr[k]["breath_hz"] * 60); roll_snr.append(rr[k]["snr"])

    import matplotlib
    if a.out:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig = plt.figure(figsize=(13, 8))
    gs = fig.add_gridspec(3, 3)
    ax = fig.add_subplot(gs[0, :2])
    tt = (np.arange(len(b["s"])) - len(b["s"])) / b["rate"]
    sm = np.abs(b["s"]).max() or 1
    ax.plot(tt, b["s"] / sm, color="0.6", lw=0.8, label="raw")
    ax.plot(tt, bandpass(b["s"], b["rate"], *BR) / sm, color="tab:cyan", lw=2, label="breathing band")
    ax.plot(tt, 4 * bandpass(b["s"], b["rate"], *HR) / sm, color="tab:pink", lw=0.8, label="heart band x4")
    ax.set_title(f"chest motion, {tones[best]:.0f} Hz tone  ({'rad' if b['method'] else 'relative units'})")
    ax.set_xlabel("s"); ax.legend(loc="upper right", fontsize=8)
    ax = fig.add_subplot(gs[0, 2])
    for k, t in enumerate(res):
        w = t["w"] / (np.abs(t["w"]).max() or 1)
        ax.plot(w.real, w.imag, lw=0.7, label=f"{tones[k]:.0f} Hz")
    ax.set_aspect("equal"); ax.set_title("I/Q of moving part (normalised)"); ax.legend(fontsize=8)
    ax = fig.add_subplot(gs[1, :2])
    for k, t in enumerate(res):
        m = t["f"] <= 3
        ax.plot(t["f"][m] * 60, 10 * np.log10(t["p"][m] / t["p"].max()), lw=1.5 if k == best else 0.8, label=f"{tones[k]:.0f} Hz")
    ax.axvspan(BR[0] * 60, BR[1] * 60, color="tab:cyan", alpha=0.1)
    ax.axvspan(HR[0] * 60, HR[1] * 60, color="tab:pink", alpha=0.1)
    ax.axvline(b["breath_hz"] * 60, color="tab:cyan", ls="-" if detected else "--")
    ax.set_ylim(-50, 3); ax.set_xlabel("per minute"); ax.set_ylabel("dB"); ax.set_title("rate spectrum"); ax.legend(fontsize=8)
    ax = fig.add_subplot(gs[1, 2])
    ax.bar([f"{f:.0f}" for f in tones], [t["snr"] for t in res], color=["tab:cyan" if k == best else "0.6" for k in range(len(tones))])
    ax.axhline(DETECT_DB, color="k", ls="--", lw=0.8); ax.set_title("breathing SNR per tone (dB)")
    ax = fig.add_subplot(gs[2, :])
    ax.plot(roll_t, roll_bpm, "o-", color="tab:cyan", ms=3, label="breaths/min")
    ax2 = ax.twinx()
    ax2.plot(roll_t, roll_snr, color="0.5", lw=0.8, label="SNR dB"); ax2.axhline(DETECT_DB, color="0.5", ls="--", lw=0.6)
    ax.set_xlabel("time in recording (s)"); ax.set_ylabel("breaths/min"); ax2.set_ylabel("SNR dB")
    ax.set_title(f"rolling estimate ({a.window:.0f} s window)")
    fig.suptitle(f"{a.wav}: breathing {'DETECTED' if detected else 'not detected'} {b['breath_hz'] * 60:.1f}/min, SNR {b['snr']:.1f} dB")
    fig.tight_layout()
    if a.out:
        fig.savefig(a.out, dpi=110)
        print(f"figure saved to {a.out}")
    else:
        plt.show()


if __name__ == "__main__":
    main()
