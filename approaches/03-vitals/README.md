# Approach #3: breathing detection by echo phase tracking

This folder is a self-contained test environment for one idea: **detect a living, motionless person (behind a wall) from the tiny phase wobble that breathing puts on a reflected tone.** It is built separately from the other approaches so it can be tested in real life on its own. It reuses the C core in [`../../mac/core`](../../mac/core) (FFT, WAV, miniaudio) without changing it.

![VitalScope with the simulator](docs/vitalscope-sim.png)

## The idea in one paragraph

Play a steady tone. Everything that does not move (the direct speaker-to-mic sound, the wall, furniture) adds a **constant** phasor to the received tone. A breathing chest moves a few millimetres, which changes its round-trip path and turns *its* small echo phasor back and forth:

```
Δφ = 4π · Δx / λ        1.5 kHz (λ ≈ 23 cm), 5 mm chest motion → 0.27 rad
                        18 kHz  (λ ≈ 1.9 cm), 5 mm               → 3.3 rad (wraps)
```

So we demodulate the tone to complex baseband (I/Q), remove the static part, and look for a slow periodic signal at 6–42 per minute (breathing) and, experimentally, 48–120 per minute (heartbeat).

## Pipeline (`core/sc_vitals.c`)

| Step | What | Why |
|---|---|---|
| 1 | Mix the mic signal with each tone, average to 100 Hz complex baseband | I/Q of each tone; 1–4 tones at once |
| 2 | Decimate to 10 Hz, estimate the common rotation and undo it | Mac speaker + iPhone mic run on different clocks; a 20 ppm mismatch rotates the phasor every ~30 s, which would look like breathing. The app shows the measured drift in ppm. |
| 3 | `w = z / baseline(z) − 1`, baseline = 12 s centred moving average | Removes the static echoes (wall, direct path) and expresses the moving part relative to them |
| 4 | Project `w` on its principal axis (small arcs), or fit a circle to `z` and use the unwrapped angle (big arcs, > 1.2 rad) | Small-arc projection is robust at low frequency; the circle fit handles ultrasound where the phase wraps, and then gives chest motion in mm |
| 5 | Spectrum of the motion signal: peak in 0.1–0.7 Hz, SNR = peak / median power (0.05–4 Hz) | Breathing rate and confidence. **Detected = SNR ≥ 12 dB** |
| 6 | Heart peak in 0.8–2 Hz, skipping breathing harmonics | Experimental; needs a strong echo |
| 7 | Pick the tone with the best SNR | Frequency diversity: one tone may sit in a multipath null |

## What's here

| Path | What |
|---|---|
| `core/sc_vitals.[ch]` | The DSP above, plus a synthetic scene generator. Plain C11, portable (Android/iOS later). |
| `core/vt_audio.[ch]` | Continuous multi-tone playback + mic streaming (miniaudio). Separate from `sc_audio` so the main app is untouched. |
| `app/` | **VitalScope**, Qt/QML Mac app: live breathing rate, confidence, chest-motion trace, rate spectrum, I/Q plot, recording, built-in simulator. |
| `cli/vitals.c` | Command-line tool: live, offline analysis of WAV files, synthetic demo recordings. |
| `tools/vitals.py` | Same pipeline in NumPy with plots, for digging into recordings. |
| `tests/test_vitals.c` | 13 synthetic checks (rates, drift, weak echo, empty room, ultrasound). |


## Step-by-step test guide

How to test VitalScope live, step by step: [LIVE_DEMO_SETUP.md](LIVE_DEMO_SETUP.md). Windows build guide: [WINDOWS.md](../../WINDOWS.md).

## Build (Mac)

```bash
brew install qt cmake                      # once; also: xcode-select --install
cd approaches/03-vitals
cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build -j
ctest --test-dir build                     # synthetic tests
open build/VitalScope.app                  # allow microphone access
```

No Qt? `cmake -S . -B build -DVITALS_BUILD_APP=OFF` builds just the CLI and tests.

Quick check without any hardware: tick **Simulate** in the app and press **Start**, or:

```bash
./build/vitals --demo demo.wav --seconds 60 --chest-db -45 --drift 20
./build/vitals --file demo.wav
pip install numpy scipy matplotlib && python tools/vitals.py demo.wav
```

## Using it

1. Choose **Mic** and **Speaker**. Start with the Mac's own mic and speakers (one clock, no call processing). Then try the iPhone over Continuity.
2. Tones: **Same room** preset (18 + 18.6 kHz, inaudible, very sensitive) or **Through wall** preset (1.5 + 1.7 kHz, audible, gets through walls).
3. **Start**. The first estimate comes after 8 s and gets better up to the window length (30 s). The person must stay still and breathe normally.
4. Read: **DETECTED / NOT DETECTED**, rate per minute, confidence bar (needs 12 dB). In the per-tone lines: *level* should be between −40 and −6 dBFS (raise **Volume** if lower, lower it if near 0). *Moving part* tells you how strong the moving echo is compared with the static echo. *Drift* is the clock mismatch.
5. **Record** saves a stereo WAV (left: mic, right: the tones played) in `~/Music/VitalScope/`. Analyse it later with `./build/vitals --file x.wav` or `python tools/vitals.py x.wav`.

CLI equivalent: `./build/vitals --list`, then `./build/vitals --mic 1 --spk 0 --tones 18000,18600 --record run1.wav --csv run1.csv`.

## Real-world test procedure

Do the stages in order. Each one answers a question, and later stages only make sense if the earlier ones work. Log every run in the table below (or in `experiments/<date>-vitals/`).

**Setup for all stages:** Mac on a solid table, speaker and mic pointing the same way, both fixed (tape the iPhone down). No fans, music or people walking around if possible. Keep the volume moderate: 1.5 kHz is audible and annoying, and never put your ear next to the speaker at high volume. Have a second person count breaths (or breathe to a metronome) as ground truth.

### Stage 0: does it build and run? (5 min)
* `ctest --test-dir build` passes. **Simulate** → Start shows about 15/min, DETECTED.
* Move the simulator's chest-echo slider down: detection should be lost somewhere around −60 dB. Untick **Person present**: NOT DETECTED.

### Stage 1: empty room baseline, false alarms (5 min)
* Nobody in front of the speaker (leave the room, or point the setup at an empty corner). Run 2 minutes with each preset.
* **Pass:** stays NOT DETECTED (SNR below 12 dB) for the whole run. Note the drift reading (Mac mic: about 0 ppm; iPhone: whatever it shows).
* If it reports breathing in an empty room, something in the room is moving (fan, curtain, vibration). Fix that first.

### Stage 2: same room, ultrasound, 50 cm (10 min)
* **Same room** preset. Person sits still 50 cm in front of the speaker/mic, facing it, chest exposed (no thick coat).
* Breathe normally 60 s, then paced breathing at **10/min** (in 3 s, out 3 s) for 60 s, then **20/min** for 60 s, then **hold breath** 20 s.
* **Pass:** reported rate within ±2/min of the counted rate; SNR well above 12 dB; SNR drops while holding breath. The app may say *phase wraps* and give chest motion in mm (expect 2–10 mm).
* Repeat at 1 m and 2 m to find the range limit.

### Stage 3: same room, through-wall tones (10 min)
* **Through wall** preset, same as stage 2. This tells you how much sensitivity the low frequency costs before any wall is involved.

### Stage 4: through a barrier (20 min per barrier)
* Order: open doorway → closed interior door → drywall/plaster → brick/block → concrete.
* Speaker and mic on one side, 5–20 cm from the barrier, pointing at it. Person sits still 50 cm–1 m behind it.
* Runs per barrier: person breathing normally 60 s; person holding breath 20 s; **nobody behind the barrier** 60 s (control). Try both presets, and try raising the volume.
* **Pass:** DETECTED with the correct rate with the person there, and NOT DETECTED in the control run.

### Stage 5: iPhone over Continuity (10 min)
* Repeat stage 2 with the iPhone as the mic. Watch the *level* (Continuity call processing may suppress a steady tone) and the *drift* (ppm). If the level collapses or jumps, note it: that decides whether the iPhone mic is usable for this approach.

### Results log

| Date | Stage | Mic / speaker | Tones, volume | Geometry (distance, barrier) | Counted rate | Reported rate | SNR dB | Level dBFS | Drift ppm | Notes / WAV |
|---|---|---|---|---|---|---|---|---|---|---|
| | | | | | | | | | | |

## What to expect, and the known weak points

* **Static scene only.** Any large motion (the person shifting, someone walking by) swamps the signal. The app flags *Large motion*; wait until it clears.
* **One person.** Two breathing people at similar distance blur into one or two peaks.
* **Vibration.** Building vibration, HVAC and a wobbly table produce phase changes of the same size as breathing. The empty-room run (stage 1) tells you how bad it is.
* **Low frequency is weak.** At 1.5 kHz a 5 mm breath is only 0.27 rad on the chest echo, and the chest echo is far weaker than the wall echo. In simulation the limit is a chest echo about 60 dB below the static echo with a 30 s window. Longer windows help.
* **Heartbeat** is shown but is only trustworthy with a strong echo (same room, ultrasound, close). Treat it as a stretch goal.
* **No range.** A pure tone can't tell where the person is. Combining this with the chirp ping (range gating: track the phase only at the person's distance) is the obvious next step and is also the best way to reject the wall echo.

## Ideas for combining with the other approaches later

* Range-gated phase: use repeated chirps (approach #4) and track the phase of one range bin over time, so the wall echo and the person separate by distance.
* Use Doppler (approach #2) to tell "someone moving" from "someone still and breathing", and switch to this method when motion stops.
