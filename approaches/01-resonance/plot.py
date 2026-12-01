#!/usr/bin/env python3
"""Plot a resonance run: python plot.py PREFIX   (reads PREFIX.csv and PREFIX.spectra.csv,
writes PREFIX.png). Needs numpy and matplotlib.

Top: detection score z over time with the threshold, what the detector said (orange) and your
Enter-key marks (green). Middle: change in dB at each probe frequency vs the empty-room
baseline, over time. Bottom: room response in the empty room vs while "present"."""
import csv
import sys

import numpy as np
import matplotlib
matplotlib.use("Agg" if "--no-show" in sys.argv else matplotlib.get_backend())
import matplotlib.pyplot as plt


def spans(t, flag):
    """(start, end) time spans where flag is true."""
    out, start = [], None
    for ti, f in zip(t, flag):
        if f and start is None:
            start = ti
        if not f and start is not None:
            out.append((start, ti)); start = None
    if start is not None:
        out.append((start, t[-1]))
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not args:
        print(__doc__); sys.exit(1)
    prefix = args[0]
    rows = list(csv.DictReader(open(prefix + ".csv")))
    mon = [r for r in rows if r["phase"] == "monitor"]
    with open(prefix + ".spectra.csv") as f:
        rd = csv.reader(f)
        head = next(rd)
        freqs = np.array([float(x) for x in head[2:]])
        st, sp, sl = [], [], []
        for r in rd:
            st.append(float(r[0])); sp.append(r[1]); sl.append([float(x) for x in r[2:]])
    st, sl, sp = np.array(st), np.array(sl), np.array(sp)

    fig, ax = plt.subplots(3, 1, figsize=(11, 10), gridspec_kw={"height_ratios": [1, 1.3, 1]})
    if mon:
        t = np.array([float(r["t_s"]) for r in mon])
        z = np.array([float(r["z"]) for r in mon])
        thr = np.array([float(r["threshold"]) for r in mon])
        pres = np.array([int(r["present"]) for r in mon])
        truth = np.array([int(r["truth"]) for r in mon])
        for a, b in spans(t, truth):
            ax[0].axvspan(a, b, color="tab:green", alpha=0.15, lw=0)
        for a, b in spans(t, pres):
            ax[0].axvspan(a, b, ymin=0.92, ymax=1.0, color="tab:orange", alpha=0.9, lw=0)
        ax[0].plot(t, z, ".-", color="tab:blue", label="z (change vs empty room)")
        ax[0].plot(t, thr, "--", color="tab:red", label="threshold")
        ax[0].set_yscale("symlog", linthresh=1)
        ax[0].legend(loc="upper left", fontsize=8)
    ax[0].set_ylabel("score z")
    ax[0].set_title(f"{prefix}: green = your marks (someone in), orange bar = detector said PRESENCE")

    calib = sp == "calib"
    if calib.any():
        norm = sl - sl.mean(axis=1, keepdims=True)
        base = norm[calib].mean(axis=0)
        delta = norm - base
        lim = max(0.5, np.percentile(np.abs(delta[~calib]), 98) if (~calib).any() else 1)
        im = ax[1].imshow(delta.T, aspect="auto", origin="lower", cmap="RdBu_r", vmin=-lim, vmax=lim,
                          extent=[st[0], st[-1], freqs[0], freqs[-1]], interpolation="nearest")
        fig.colorbar(im, ax=ax[1], label="dB vs baseline", pad=0.01)
        ax[1].axvline(st[calib][-1], color="k", lw=0.8)
        ax[1].text(st[calib][-1], freqs[-1], " calibration ends", va="top", fontsize=8)
        ax[1].set_ylabel("frequency (Hz)")

        ax[2].plot(freqs, sl[calib].mean(axis=0), color="tab:gray", label="empty room (baseline)")
        if mon:
            tm = {round(float(r["t_s"]), 3): int(r["present"]) for r in mon}
            pmask = np.array([tm.get(round(x, 3), 0) == 1 for x in st])
            if pmask.any():
                ax[2].plot(freqs, sl[pmask].mean(axis=0), color="tab:orange", label="while PRESENCE")
        ax[2].legend(fontsize=8)
    ax[2].set_xlabel("frequency (Hz)")
    ax[2].set_ylabel("mic level (dBFS)")
    ax[1].set_xlabel("time (s)")
    fig.tight_layout()
    fig.savefig(prefix + ".png", dpi=110)
    print("wrote", prefix + ".png")
    if "--no-show" not in sys.argv:
        plt.show()


if __name__ == "__main__":
    main()
