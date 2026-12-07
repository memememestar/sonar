# HeartScope vs. Garmin: real sessions (2026-12-07, MacBook Air)

These were recorded with `reference/compare_session.sh` (it is still only on the Mac, uncommitted;
copied to `local-uncommitted/`). It runs the CLI `heartbeat` live with `--tones 16000,16500`
(the launcher's default) and default `--amp 0.2` and `--window 20`. A Garmin Forerunner logs over BLE alongside it.

| folder | condition | length | Garmin bpm min / mean / max |
|---|---|---|---|
| `20261207-174109-first-try-unlabeled` | first try, not labelled (mic level ~7 dB lower than the others) | 30.0 s | 53 / 56.4 / 65 |
| `20261207-174219-normal-breathing` | normal breathing | 30.0 s | 56 / 59.2 / 61 |
| `20261207-174313-breath-held` | breath held | 30.6 s | 56 / 58.8 / 65 |

In every row HeartScope reported `quality = 0` and `bpm = 0`.

Files per session:
- `heartscope-16bit.wav`: the `--record` file converted from float32 to 16-bit PCM, 48 kHz, stereo.
  It is a plain `x*32767` with no gain change. L (ch1) is the mic, R (ch2) is the tones sent to the speaker (the reference).
  Levels: the mic RMS is about -38 dBFS (-45 dBFS in the first try) and the reference RMS is -20 dBFS.
  The float originals stay on the Mac.
- `heartscope.csv`: one estimate per second (`unix_s` is the wall clock, so it lines up with Garmin).
- `garmin.csv`, `garmin.log`: the watch readings (no RR intervals were broadcast).
- `paired.csv`: the output of `pair.py`.

Devices on the Mac: MacBook Air Microphone (the default input; the other inputs are an iPhone mic and an Aggregate Device).
MacBook Air Speakers is the only output. Output volume was 44 % when this was collected (it may have been different during the runs), and input volume was 71 %.
The numbers typed at the mic and speaker prompts were not logged.

`local-uncommitted/heartbeat.c-vs-branch.diff` is the Mac's uncommitted change to `cli/heartbeat.c`,
which adds the `unix_s` and `window_s` columns and `--t0`.
