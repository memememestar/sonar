#!/usr/bin/env python3
"""
Offline analysis for SoundScope recordings (and any WAV file).

  python analyze.py recording.wav            # mono: spectrogram + averaged spectrum
  python analyze.py ping-....wav --range 6   # stereo ping (L = mic, R = reference chirp):
                                             #   echo profile (matched filter),
                                             #   impulse response, transfer function |H(f)| and phase
  python analyze.py ping.wav --gate 0.8 1.6  # time-gate the response to 0.8–1.6 m beyond the direct
                                             #   path, like a VNA time gate, and show H(f) of that slice
  python analyze.py --demo demo_ping.wav     # write a synthetic ping with echoes at 1.2 m and 3.0 m

Add --save out.png to write the figure instead of opening a window.
Needs: numpy, scipy, matplotlib  (pip install numpy scipy matplotlib)

The DSP here mirrors the iPhone page: Hann-window FFT for spectra, and an FFT-based
cross-correlation with the reference chirp for ranging, so results can be compared 1:1.
"""
import argparse
import numpy as np
from scipy import signal
from scipy.io import wavfile

C = 343.0  # speed of sound in air, m/s (≈20 °C)


def load(path):
    sr, x = wavfile.read(path)
    if x.dtype.kind == "i":
        x = x / float(np.iinfo(x.dtype).max)
    elif x.dtype.kind == "u":
        x = (x - 128) / 128.0
    return sr, x.astype(np.float64)


def chirp(sr, f0, f1, T, amp=0.9):
    n = int(round(T * sr))
    t = np.arange(n) / sr
    x = amp * np.sin(2 * np.pi * (f0 * t + 0.5 * (f1 - f0) / T * t * t))
    fade = min(n // 2, int(round(0.002 * sr)))
    w = np.ones(n)
    w[:fade] = 0.5 - 0.5 * np.cos(np.pi * np.arange(fade) / fade)
    w[n - fade:] = w[:fade][::-1]
    return x * w


def matched_filter(rx, tx):
    """Envelope of the cross-correlation of rx with tx (index = lag in samples)."""
    n = 1 << int(np.ceil(np.log2(len(rx) + len(tx))))
    X = np.fft.fft(rx, n) * np.conj(np.fft.fft(tx, n))
    g = np.zeros(n)
    g[0] = 1
    g[1:n // 2] = 2
    g[n // 2] = 1                       # analytic signal -> envelope
    env = np.abs(np.fft.ifft(X * g))[: len(rx)]
    return env / np.sum(tx ** 2)


def impulse_response(rx, tx, sr, band):
    """Regularised deconvolution h = IFFT(RX / TX) limited to the chirp band (S21-like)."""
    n = 1 << int(np.ceil(np.log2(len(rx) + len(tx))))
    RX, TX = np.fft.rfft(rx, n), np.fft.rfft(tx, n)
    f = np.fft.rfftfreq(n, 1 / sr)
    inband = (f >= band[0]) & (f <= band[1])
    H = np.zeros_like(RX)
    H[inband] = RX[inband] / TX[inband]
    # gentle taper at band edges to limit ringing
    taper = np.zeros_like(f)
    taper[inband] = signal.windows.tukey(inband.sum(), 0.1)
    h = np.fft.irfft(H * taper, n)
    return f, H, inband, h


def analyse_mono(sr, x, axes):
    ax1, ax2 = axes
    f, t, S = signal.spectrogram(x, sr, window="hann", nperseg=4096, noverlap=3072, scaling="spectrum")
    SdB = 10 * np.log10(S + 1e-20)
    ax1.pcolormesh(t, f / 1000, SdB, shading="auto", cmap="magma", vmin=SdB.max() - 100, vmax=SdB.max())
    ax1.set(xlabel="time (s)", ylabel="frequency (kHz)", title="Spectrogram")
    fw, P = signal.welch(x, sr, window="hann", nperseg=min(16384, len(x)), scaling="spectrum")
    P = 2 * P  # report sine peak amplitude in dBFS, same as the iPhone page
    ax2.semilogx(fw[1:], 10 * np.log10(P[1:] + 1e-20), lw=1)
    ax2.set(xlabel="frequency (Hz)", ylabel="dBFS", title="Averaged spectrum (Welch)", xlim=(20, sr / 2))
    ax2.grid(True, which="both", alpha=0.3)
    k = np.argmax(P[1:]) + 1
    print(f"{len(x) / sr:.2f} s at {sr} Hz; strongest component {fw[k]:.0f} Hz at {10 * np.log10(P[k]):.1f} dBFS")


def analyse_ping(sr, rx, tx, rng, gate, axes):
    ax1, ax2, ax3 = axes
    env = matched_filter(rx, tx)
    jd = int(np.argmax(env))
    m_per_sample = C / 2 / sr
    d = (np.arange(len(env)) - jd) * m_per_sample
    sel = (d >= -0.3) & (d <= rng)
    db = 20 * np.log10(env / env[jd] + 1e-12)
    ax1.plot(d[sel], db[sel], lw=1)
    ax1.set(xlabel="one-way distance beyond direct path (m)", ylabel="dB re direct", ylim=(-70, 3),
            title="Echo profile (matched filter)")
    ax1.grid(alpha=0.3)
    pk, _ = signal.find_peaks(db, height=-45, distance=int(0.05 / m_per_sample))
    pk = [p for p in pk if 0.15 <= d[p] <= rng]
    pk = sorted(pk, key=lambda p: -db[p])[:5]
    for p in pk:
        ax1.annotate(f"{d[p]:.2f} m", (d[p], db[p]), textcoords="offset points", xytext=(0, 5), ha="center", fontsize=8)
    print("direct path at sample", jd, f"({(jd) / sr * 1000:.2f} ms into file)")
    print("strongest echoes (m, dB):", ", ".join(f"{d[p]:.2f} ({db[p]:.1f})" for p in pk) or "none above -45 dB")

    # band of the reference chirp: where its spectrum is within 20 dB of max
    TXs = np.abs(np.fft.rfft(tx))
    fr = np.fft.rfftfreq(len(tx), 1 / sr)
    on = fr[TXs > TXs.max() / 10]
    band = (on.min(), on.max())
    print(f"chirp band ≈ {band[0]:.0f}–{band[1]:.0f} Hz, range resolution ≈ {C / 2 / (band[1] - band[0]) * 100:.1f} cm")

    f, H, inband, h = impulse_response(rx, tx, sr, band)
    if gate:
        # find direct peak in h, then keep only the selected distance slice
        hd = int(np.argmax(np.abs(signal.hilbert(h))))
        g0 = hd + int(gate[0] / m_per_sample)
        g1 = hd + int(gate[1] / m_per_sample)
        hg = np.zeros_like(h)
        seg = h[g0:g1] * signal.windows.tukey(max(g1 - g0, 1), 0.2)
        hg[g0:g0 + len(seg)] = seg
        H = np.fft.rfft(hg)
        title = f"Transfer function, gated {gate[0]}–{gate[1]} m"
    else:
        title = "Transfer function RX/TX (S21-like)"
    Hm = 20 * np.log10(np.abs(H[inband]) + 1e-12)
    ax2.plot(f[inband] / 1000, Hm, lw=1)
    ax2.set(xlabel="frequency (kHz)", ylabel="|H| (dB)", title=title)
    ax2.grid(alpha=0.3)
    ax3.plot(f[inband] / 1000, np.unwrap(np.angle(H[inband])), lw=1)
    ax3.set(xlabel="frequency (kHz)", ylabel="phase (rad, unwrapped)", title="Phase")
    ax3.grid(alpha=0.3)


def demo(path, sr=48000):
    tx = chirp(sr, 2000, 20000, 0.02)
    n = int(0.3 * sr)
    pre = int(0.02 * sr)
    latency = int(0.012 * sr)  # pretend system latency
    rx = np.zeros(n)

    def add(dist_extra, gain):
        k = pre + latency + int(round(2 * dist_extra / C * sr))
        rx[k:k + len(tx)] += gain * tx[: max(0, min(len(tx), n - k))]

    add(0.0, 0.5)    # direct speaker -> mic
    add(1.2, 0.05)   # wall at 1.2 m
    add(3.0, 0.01)   # weak object at 3 m (e.g. behind the wall)
    rx += 0.002 * np.random.default_rng(0).standard_normal(n)
    ref = np.zeros(n)
    ref[pre:pre + len(tx)] = tx
    wavfile.write(path, sr, np.stack([rx, ref], axis=1).astype(np.float32))
    print("wrote", path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("wav", nargs="?")
    ap.add_argument("--range", type=float, default=6.0, help="max one-way distance to plot (m)")
    ap.add_argument("--gate", type=float, nargs=2, metavar=("FROM_M", "TO_M"), help="time gate in metres beyond the direct path")
    ap.add_argument("--save", help="write figure to this PNG instead of showing it")
    ap.add_argument("--demo", metavar="OUT_WAV", help="write a synthetic stereo ping and exit")
    a = ap.parse_args()
    if a.demo:
        demo(a.demo)
        return
    if not a.wav:
        ap.error("give a WAV file (or --demo OUT.wav)")
    import matplotlib
    if a.save:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    sr, x = load(a.wav)
    if x.ndim == 2 and x.shape[1] >= 2 and np.any(x[:, 1]):
        rx, tx_full = x[:, 0], x[:, 1]
        nz = np.nonzero(np.abs(tx_full) > 1e-6)[0]
        tx = tx_full[nz[0]: nz[-1] + 1]
        start = nz[0]
        rx = rx[start:]  # align so lag 0 == chirp start
        fig, axes = plt.subplots(4, 1, figsize=(10, 13), constrained_layout=True)
        f_, t_, S = signal.spectrogram(x[:, 0], sr, window="hann", nperseg=512, noverlap=448, scaling="spectrum")
        SdB = 10 * np.log10(S + 1e-20)
        axes[0].pcolormesh(t_ * 1000, f_ / 1000, SdB, shading="auto", cmap="magma", vmin=SdB.max() - 90, vmax=SdB.max())
        axes[0].set(xlabel="time (ms)", ylabel="kHz", title="Mic spectrogram")
        analyse_ping(sr, rx, tx, a.range, a.gate, axes[1:])
    else:
        if x.ndim == 2:
            x = x[:, 0]
        fig, axes = plt.subplots(2, 1, figsize=(10, 8), constrained_layout=True)
        analyse_mono(sr, x, axes)
    fig.suptitle(a.wav)
    if a.save:
        fig.savefig(a.save, dpi=120)
        print("saved", a.save)
    else:
        plt.show()


if __name__ == "__main__":
    main()
