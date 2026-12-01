#!/usr/bin/env python3
"""Offline CW Doppler analysis of a recording (approach 2), independent of the C code.

    python tools/doppler_plot.py doppler-20261201-201500-f1500.wav          # f0 read from the name
    python tools/doppler_plot.py rec.wav --f0 1500 --vmax 3 --out plot.png

Plots, against time:
  1. Doppler spectrogram as radial speed (+ = toward the mic), in dB relative to the carrier
  2. received carrier level (dBFS): steps = something big moved or the setup was bumped
  3. carrier phase (unwrapped): slow drift = clock/temperature, sudden jumps = audio dropouts
Needs: numpy, scipy, matplotlib.
"""
import argparse, re, sys
import numpy as np
from scipy.io import wavfile
from scipy import signal


def baseband(x, fs, f0, bb=200.0):
    n = np.arange(len(x))
    z = 2 * x * np.exp(-2j * np.pi * f0 * n / fs)
    # decimate to ~1 kHz then ~200 Hz with proper anti-alias filters
    d1 = max(1, int(round(fs / 1000)))
    z = signal.decimate(z, d1, ftype="fir", zero_phase=True) if d1 > 1 else z
    r1 = fs / d1
    d2 = max(1, int(round(r1 / bb)))
    z = signal.decimate(z, d2, ftype="fir", zero_phase=True) if d2 > 1 else z
    return z, r1 / d2


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("wav")
    ap.add_argument("--f0", type=float, help="tone frequency, Hz (default: from '-f1500' in the file name)")
    ap.add_argument("--c", type=float, default=343.0, help="speed of sound, m/s")
    ap.add_argument("--hp", type=float, default=1.0, help="clutter removal cut-off, Hz")
    ap.add_argument("--nfft", type=int, default=256, help="Doppler FFT length (baseband samples)")
    ap.add_argument("--vmax", type=float, default=2.0, help="speed axis limit, m/s")
    ap.add_argument("--range", type=float, default=50.0, help="colour range, dB")
    ap.add_argument("--out", help="save PNG here instead of showing a window")
    a = ap.parse_args()

    f0 = a.f0
    if f0 is None:
        m = re.search(r"-f(\d+(?:\.\d+)?)", a.wav)
        if not m:
            sys.exit("give --f0 (tone frequency) or use a file name containing -f<Hz>")
        f0 = float(m.group(1))

    fs, x = wavfile.read(a.wav)
    x = x.astype(np.float64)
    if x.ndim > 1:
        x = x[:, 0]
    if np.issubdtype(x.dtype, np.integer) or np.abs(x).max() > 1.5:
        x /= 32768.0

    z, bb = baseband(x, fs, f0)
    z = z[int(0.2 * bb):]                      # drop the decimation filters' start-up edge
    # slow running mean = static echo (wall, leakage); subtract it
    alpha = 1 - np.exp(-2 * np.pi * a.hp / bb)
    mean = signal.lfilter([alpha], [1, -(1 - alpha)], z, zi=[z[0] * (1 - alpha)])[0]
    m = z - mean
    t_bb = (np.arange(len(z)) + int(0.2 * bb)) / bb
    carrier_db = 20 * np.log10(np.abs(mean) + 1e-12)

    hop = max(1, int(bb * 0.1))
    f, t, S = signal.stft(m, fs=bb, window="hann", nperseg=a.nfft, noverlap=a.nfft - hop,
                          return_onesided=False, boundary=None, padded=False)
    t = t + t_bb[0]                            # stft times count from the first kept sample
    f = np.fft.fftshift(f)
    S = np.fft.fftshift(S, axes=0)
    v = f * a.c / (2 * f0)
    P = 20 * np.log10(np.abs(S) + 1e-15)
    carr_at_t = np.interp(t, t_bb, carrier_db)
    P_dbc = P - carr_at_t[None, :]

    import matplotlib
    if a.out:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(3, 1, figsize=(11, 8), sharex=True, layout="constrained",
                           gridspec_kw={"height_ratios": [3, 1, 1]})
    keep = np.abs(v) <= a.vmax
    band = keep & (np.abs(f) > 2)
    top = P_dbc[band].max() if band.any() else P_dbc.max()
    im = ax[0].pcolormesh(t, v[keep], P_dbc[keep], shading="nearest", cmap="magma",
                          vmin=top - a.range, vmax=top)
    ax[0].axhline(0, color="w", lw=0.5, alpha=0.5)
    ax[0].set_ylabel("radial speed, m/s\n(+ toward mic)")
    ax[0].set_title(f"CW Doppler, tone {f0:.0f} Hz, {fs} Hz sample rate, "
                    f"resolution {bb / a.nfft * a.c / (2 * f0):.3f} m/s, window {a.nfft / bb:.2f} s")
    fig.colorbar(im, ax=ax, label="dB re carrier (top plot)", pad=0.01, shrink=0.6, anchor=(0, 1))
    ax[1].plot(t_bb, carrier_db, lw=0.8)
    ax[1].set_ylabel("carrier, dBFS")
    ax[2].plot(t_bb, np.unwrap(np.angle(mean)), lw=0.8)
    ax[2].set_ylabel("carrier phase, rad")
    ax[2].set_xlabel("time, s")
    for a_ in ax[1:]:
        a_.grid(alpha=0.3)
    if a.out:
        fig.savefig(a.out, dpi=120)
        print("saved", a.out)
    else:
        plt.show()


if __name__ == "__main__":
    main()
