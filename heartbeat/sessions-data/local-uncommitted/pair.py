#!/usr/bin/env python3
"""Line up a HeartScope CSV (heartbeat --csv) with a watch CSV (garmin_hr.py --csv).

HeartScope's estimate at time T describes the last window_s seconds (default 20 s), so each
row is paired with the watch's mean bpm over that same window [T - window_s, T], plus the
watch's latest value at T. Rows without enough watch data in the window are dropped.

  python3 pair.py heartscope.csv garmin.csv paired.csv [--lag 0]

--lag L shifts the watch clock by L seconds (positive = watch values arrive late), for
checking how much the watch's own smoothing delays it.

paired.csv columns:
  unix_s, window_s, quality (0 none/1 weak/2 good), hs_bpm, hs_bpm_spectrum, hs_bpm_autocorr,
  snr_db, regularity, motion, breathing, ref_bpm (window mean), ref_bpm_now, ref_sd, ref_n,
  diff (hs_bpm - ref_bpm, empty when HeartScope gave no reading)
A short summary is printed; the full statistics (Bland-Altman etc.) are done later from paired.csv.
"""
import argparse, bisect, csv, math, sys


def read(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def stats(d):
    n = len(d)
    if n < 2:
        return None
    m = sum(d) / n
    sd = math.sqrt(sum((x - m) ** 2 for x in d) / (n - 1))
    return n, m, sd, sum(abs(x) for x in d) / n


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("heartscope"); ap.add_argument("watch"); ap.add_argument("out")
    ap.add_argument("--lag", type=float, default=0.0)
    ap.add_argument("--min-coverage", type=float, default=0.5, help="watch values needed, per second of window")
    a = ap.parse_args()

    hs = read(a.heartscope)
    if hs and "unix_s" not in hs[0]:
        sys.exit("HeartScope CSV has no unix_s column: record it with this version of heartbeat (live --csv, or --file with --t0).")
    ref = sorted((float(r["unix_s"]) - a.lag, float(r["bpm"])) for r in read(a.watch))
    rt = [t for t, _ in ref]
    if not ref:
        sys.exit("watch CSV is empty")

    cols = ["unix_s", "window_s", "quality", "hs_bpm", "hs_bpm_spectrum", "hs_bpm_autocorr", "snr_db",
            "regularity", "motion", "breathing", "ref_bpm", "ref_bpm_now", "ref_sd", "ref_n", "diff"]
    rows, skipped = [], 0
    for r in hs:
        t = float(r["unix_s"]); w = float(r.get("window_s") or 20)
        if t <= 0:
            skipped += 1; continue
        lo, hi = bisect.bisect_left(rt, t - w), bisect.bisect_right(rt, t)
        vals = [b for _, b in ref[lo:hi]]
        if len(vals) < a.min_coverage * w:
            skipped += 1; continue
        m = sum(vals) / len(vals)
        sd = math.sqrt(sum((v - m) ** 2 for v in vals) / max(1, len(vals) - 1))
        q = int(r["quality"]); bpm = float(r["bpm"])
        rows.append({"unix_s": r["unix_s"], "window_s": w, "quality": q, "hs_bpm": f"{bpm:.2f}" if q else "",
                     "hs_bpm_spectrum": r["bpm_spectrum"], "hs_bpm_autocorr": r["bpm_autocorr"],
                     "snr_db": r["snr_db"], "regularity": r["regularity"], "motion": r["motion"],
                     "breathing": r["breathing"], "ref_bpm": f"{m:.2f}", "ref_bpm_now": f"{vals[-1]:.0f}",
                     "ref_sd": f"{sd:.2f}", "ref_n": len(vals), "diff": f"{bpm - m:.2f}" if q else ""})
    with open(a.out, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols); w.writeheader(); w.writerows(rows)

    print(f"{len(rows)} paired rows written to {a.out} ({skipped} HeartScope rows had no watch data or no clock)")
    if rows:
        got = [r for r in rows if r["quality"]]
        print(f"HeartScope gave a reading in {len(got)}/{len(rows)} rows ({100 * len(got) / len(rows):.0f}%)")
        for label, sel in (("good + weak", got), ("good only", [r for r in got if r["quality"] == 2])):
            s = stats([float(r["diff"]) for r in sel])
            if s:
                n, m, sd, mae = s
                print(f"  {label:11s}: n={n}  mean diff {m:+.1f} bpm  SD {sd:.1f}  mean |error| {mae:.1f} bpm"
                      f"  (rows overlap, so n is not independent samples)")


if __name__ == "__main__":
    main()
