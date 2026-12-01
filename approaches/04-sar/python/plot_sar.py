#!/usr/bin/env python3
"""Plot the output of `sarscan image` (image.csv, bscan.csv) and `sarscan ping/analyze --out`
(*_s21.csv, *_profile.csv) with axes.

    python plot_sar.py SCAN_DIR [--db 25] [--targets "0.25,1.4;0.75,2.0"] [--wall 0.6]
    python plot_sar.py PING_DIR            # plots every *_s21.csv / *_profile.csv pair

Writes sar.png (or ping PNGs) next to the data. Needs numpy and matplotlib.
"""
import argparse
import glob
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np


def read_matrix(path):
    with open(path) as f:
        head = f.readline()
    # "# rows: y from Y0 step DY; columns: x from X0 step DX; ..."
    w = head.replace(";", " ").split()
    y0, dy, x0, dx = float(w[4]), float(w[6]), float(w[10]), float(w[12])
    m = np.loadtxt(path, delimiter=",", comments="#", ndmin=2)
    return m, x0, dx, y0, dy


def db(m, rng):
    d = 20 * np.log10(m / (m.max() + 1e-30) + 1e-12)
    return np.clip(d, -rng, 0)


def plot_scan(d, a):
    img, x0, dx, y0, dy = read_matrix(os.path.join(d, "image.csv"))
    bs, bx0, bdx, by0, bdy = read_matrix(os.path.join(d, "bscan.csv"))
    fig, ax = plt.subplots(1, 2, figsize=(13, 6), gridspec_kw={"width_ratios": [1, 1.3]})
    ext = [bx0, bx0 + bdx * (bs.shape[1] - 1), by0, by0 + bdy * (bs.shape[0] - 1)]
    ax[0].imshow(db(bs, a.db), origin="lower", aspect="auto", extent=ext, cmap="inferno")
    ax[0].set(title="B-scan: range profile per position", xlabel="scan position x (m)",
              ylabel="one-way distance beyond direct path (m)")
    ext = [x0, x0 + dx * (img.shape[1] - 1), y0, y0 + dy * (img.shape[0] - 1)]
    im = ax[1].imshow(db(img, a.db), origin="lower", aspect="equal", extent=ext, cmap="inferno")
    ax[1].set(title="Backprojection image", xlabel="x along the scan (m)", ylabel="y away from the sensor (m)")
    if a.wall:
        ax[1].axhline(a.wall, color="c", ls="--", lw=1, label="wall")
    if a.targets:
        for t in a.targets.split(";"):
            x, y = map(float, t.split(",")[:2])
            ax[1].plot(x, y, "o", mfc="none", mec="lime", ms=14, label="true target")
    if a.wall or a.targets:
        h, l = ax[1].get_legend_handles_labels()
        ax[1].legend(dict(zip(l, h)).values(), dict(zip(l, h)).keys(), loc="upper right")
    fig.colorbar(im, ax=ax[1], label="dB")
    fig.tight_layout()
    out = os.path.join(d, "sar.png")
    fig.savefig(out, dpi=a.dpi)
    print("wrote", out)


def plot_pings(d, a):
    for s21 in sorted(glob.glob(os.path.join(d, "*_s21.csv"))):
        tag = s21[:-len("_s21.csv")]
        s = np.loadtxt(s21, delimiter=",", skiprows=1)
        p = np.loadtxt(tag + "_profile.csv", delimiter=",", skiprows=1)
        fig, ax = plt.subplots(3, 1, figsize=(10, 9))
        ax[0].plot(s[:, 0], s[:, 3])
        ax[0].set(title="|S21| (transfer function, aligned on the direct path)", xlabel="Hz", ylabel="dB")
        ax[1].plot(s[:, 0], np.unwrap(s[:, 4]))
        ax[1].set(title="phase of S21 (unwrapped)", xlabel="Hz", ylabel="rad")
        m = p[:, 4] - p[:, 4].max()
        ax[2].plot(p[:, 1], m)
        ax[2].set(title="range profile", xlabel="one-way distance beyond the direct path (m)",
                  ylabel="dB re direct", ylim=(-a.db - 40, 3))
        for x in ax:
            x.grid(alpha=0.3)
        fig.tight_layout()
        fig.savefig(tag + ".png", dpi=100)
        print("wrote", tag + ".png")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dir")
    ap.add_argument("--db", type=float, default=25)
    ap.add_argument("--targets", help='true positions to mark, "x,y;x,y"')
    ap.add_argument("--wall", type=float, help="wall distance to mark, m")
    ap.add_argument("--dpi", type=int, default=110)
    a = ap.parse_args()
    if os.path.exists(os.path.join(a.dir, "image.csv")):
        plot_scan(a.dir, a)
    else:
        plot_pings(a.dir, a)


if __name__ == "__main__":
    main()
