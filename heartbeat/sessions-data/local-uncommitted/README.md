# Garmin reference: compare HeartScope with a watch

Records the heart rate a Garmin watch broadcasts at the same time as HeartScope, on the same
Mac clock, so the two can be compared statistically later (Bland-Altman, mean error, correlation).

## On the watch (Forerunner 255 / 255 Music)

Hold **UP** > **Watch Settings** (or **Settings**) > **Sensors & Accessories** > **Wrist Heart Rate** >
**Broadcast Heart Rate**. The watch then sends its heart rate over Bluetooth LE and ANT+ until you
press the button to stop it. Keep the watch within a few metres of the Mac. Put it on the
wrist snugly, a finger's width above the wrist bone.

## One session (recommended)

```bash
cd heartbeat
reference/compare_session.sh --seconds 180          # plus any heartbeat option, e.g. --mic 1
```

It connects to the watch first (the first run installs the Python `bleak` package into
`reference/.venv`; macOS asks once to allow Bluetooth for Terminal: say yes), then starts
HeartScope live. Ctrl-C ends the session early. Everything goes to `sessions/<date-time>/`:

| file | what |
|---|---|
| `heartscope.csv` | one HeartScope estimate per second, with `unix_s` (wall clock) and `window_s` |
| `heartscope.wav` | the raw recording, so it can be re-analysed after the algorithm improves |
| `garmin.csv` | every value from the watch: `unix_s,bpm,rr_ms,contact,source` |
| `paired.csv` | each HeartScope row next to the watch's mean over the same window |

Re-analyse a saved session after changing the algorithm (the `--t0` value is printed at the end
of each live run):

```bash
build/heartbeat --file sessions/X/heartscope.wav --t0 <unix time> --csv sessions/X/heartscope2.csv
python3 reference/pair.py sessions/X/heartscope2.csv sessions/X/garmin.csv sessions/X/paired2.csv
```

## The pieces on their own

```bash
python3 reference/garmin_hr.py --scan                    # is the watch visible?
python3 reference/garmin_hr.py --csv garmin.csv          # log until Ctrl-C
python3 reference/garmin_hr.py --ant --csv garmin.csv    # ANT+ USB stick instead (pip install openant)
python3 reference/garmin_hr.py --demo --csv test.csv     # fake data, no watch
python3 reference/pair.py heartscope.csv garmin.csv paired.csv [--lag 3]
```

For ANT+ with the session script: `GARMIN_ARGS=--ant reference/compare_session.sh`.

## Things to keep in mind for the statistics

- **The watch is a reference, not ground truth.** Wrist optical HR is usually within a few bpm at
  rest, but it is smoothed and lags a few seconds. For the presentation, call it "agreement with a
  consumer wrist monitor". A chest strap or pulse oximeter would be a stronger reference.
- HeartScope's value at time T describes the last 20 s, so `pair.py` averages the watch over the
  same 20 s. `--lag` shifts the watch clock to check whether the watch's delay changes the result.
- Rows one second apart share most of their window, so they are **not independent**. For
  Bland-Altman, use one value per non-overlapping window (every 20th row) or one per session.
- `quality` (0 none, 1 weak, 2 good), `snr_db`, `motion` and `breathing` are kept so the coverage
  ("HeartScope gave a reading X% of the time") and accuracy can be reported per quality level.
- Vary conditions between sessions (distance, breath held vs normal, different people, after
  exercise for a higher rate) so the comparison covers a range of heart rates.

Status: the logger, pairing and session script were tested with simulated data only. The
Bluetooth path follows the standard Heart Rate Service. The ANT+ path (openant) has not been tried
on hardware yet.
