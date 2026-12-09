#!/usr/bin/env python3
"""Plot a dopmulti CSV: per-pair Doppler speeds over time, and the solved walking track.

    ./build/dopmulti scene.txt --csv run.csv
    python tools/dopmulti_plot.py run.csv --scene scene.txt [--truth truth.csv] --out run.png
"""
import argparse, csv, math
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

ap = argparse.ArgumentParser()
ap.add_argument("csv"); ap.add_argument("--scene"); ap.add_argument("--truth"); ap.add_argument("--out", default="dopmulti.png")
a = ap.parse_args()

rows = list(csv.DictReader(open(a.csv)))
pairs = [k[2:] for k in rows[0] if k.startswith("v_s")]
t = [float(r["t"]) for r in rows]

fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14, 5.5), gridspec_kw={"width_ratios": [1.4, 1]})
for p in pairs:
    ys = [float(r["v_" + p]) if r["mov_" + p] == "1" else math.nan for r in rows]
    ax1.plot(t, ys, ".", ms=3, label=p.replace("s", "speaker ").replace("m", " / phone "))
ax1.axhline(0, color="0.6", lw=0.8)
ax1.set_ylim(-2, 2)   # a few stray peaks can be far off; keep the walking range readable
ax1.set_xlabel("time (s, phone 1 clock)"); ax1.set_ylabel("pair speed (m/s, + = path shrinking)")
ax1.set_title("Each speaker/phone pair's Doppler reading"); ax1.legend(fontsize=7, ncol=2); ax1.grid(alpha=0.3)

if a.scene:
    for line in open(a.scene):
        f = line.split("#")[0].split()
        if len(f) >= 4 and f[0] in ("speaker", "mic"):
            x, y = float(f[2]), float(f[3])
            ax2.plot(x, y, "s" if f[0] == "speaker" else "^", color="C3" if f[0] == "speaker" else "C0", ms=9)
            ax2.annotate(f[1], (x, y), textcoords="offset points", xytext=(4, -12), fontsize=8)
ax2.axhline(0, color="k", lw=3, alpha=0.4)
ax2.text(0.01, 0.02, "wall (y = 0)", transform=ax2.get_yaxis_transform(), fontsize=8)
if a.truth:
    tr = list(csv.DictReader(open(a.truth)))
    ax2.plot([float(r["x"]) for r in tr], [float(r["y"]) for r in tr], "-", color="0.5", lw=6, alpha=0.3, label="true path")
fx = [(float(r["t"]), float(r["x"]), float(r["y"]), float(r["vx"]), float(r["vy"])) for r in rows if r["x"]]
if fx:
    sc = ax2.scatter([f[1] for f in fx], [f[2] for f in fx], c=[f[0] for f in fx], s=8, cmap="viridis", label="solved position")
    for f in fx[::10]:
        ax2.arrow(f[1], f[2], f[3] * 0.8, f[4] * 0.8, width=0.02, color="C1", alpha=0.8, length_includes_head=True)
    fig.colorbar(sc, ax=ax2, label="time (s)")
ax2.set_aspect("equal"); ax2.set_xlabel("x along the wall (m)"); ax2.set_ylabel("y through the wall (m)")
ax2.set_title("Solved velocity (arrows) and rough position"); ax2.legend(fontsize=8, loc="upper left"); ax2.grid(alpha=0.3)
fig.tight_layout(); fig.savefig(a.out, dpi=110)
print("wrote", a.out)
