# Approach 4: acoustic VNA + SAR imaging

This folder is a self-contained test bench for approach #4 from the plan: measure the acoustic
transfer function (S21) with a chirp like a vector network analyser, turn it into a range profile,
then move the sensor along a line and combine the profiles into a 2D image with backprojection
(synthetic aperture, "SAR").

It is separate from the other approaches on purpose, so it can be tested on its own first and
compared or combined later. It reuses the audio, chirp and WAV code from `mac/core/` and adds:

| File | What it does |
|---|---|
| `core/sc_vna.[ch]` | S21 = RX(f) / TX(f) over the sweep band, alignment on the direct speaker→mic arrival (sub-sample, so the unknown Continuity latency drops out), normalisation, complex range profile (pulse compression) |
| `core/sc_sar.[ch]` | Delay-and-sum backprojection for a speaker and mic at fixed offsets moving along a line, plus a BMP writer |
| `tools/sarscan.c` | Command-line tool: `devices`, `ping`, `scan`, `analyze`, `image`, `simulate` |
| `tests/test_sar.c` | Unit tests with synthetic data (no audio hardware) |
| `python/plot_sar.py` | Plots the CSV output with axes (B-scan, image, S21, range profile) |

No Qt is needed. It builds on macOS and Linux with only CMake and a C compiler.


## Windowed app (SARScope)

`gui/` holds **SARScope**, a Qt/QML app in the SoundScope style: device pickers, a **Simulate** mode that needs no hardware, and live plots. It uses the same C core as the command-line tool.

```bash
cd approaches/04-sar/gui
cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"   # Windows: see WINDOWS.md
cmake --build build -j
open build/SARScope.app
```

How to test it, step by step: [LIVE_DEMO_SETUP.md](LIVE_DEMO_SETUP.md). Windows build guide: [WINDOWS.md](../../WINDOWS.md).

## Build

```bash
cd approaches/04-sar
cmake -S . -B build
cmake --build build -j
ctest --test-dir build          # VNA + SAR unit tests
./build/sarscan                 # option list
pip install numpy matplotlib    # only for the plots
```

The first time `sarscan` uses the microphone, macOS asks for permission for **Terminal** (or
iTerm). If you denied it once: System Settings › Privacy & Security › Microphone.

## How it works, in short

1. **VNA step.** Play a linear chirp from `f0` to `f1`, record it, and divide the spectrum of the
   recording by the spectrum of the chirp. That is S21(f): amplitude and phase of everything between
   the speaker and the mic. The inverse FFT of S21 is the impulse response, which is the range
   profile: one peak per reflector, at delay `2·d / c`. Range resolution is `c / (2·(f1 − f0))`,
   about 2.9 cm for 2–8 kHz.
2. **Alignment.** The first strong peak is the direct speaker→mic path. Every capture is shifted so
   it sits at t = 0 (found to well under a microsecond) and scaled so it has amplitude 1 and phase 0.
   This removes the device latency, which changes from ping to ping with an iPhone mic, and any
   volume drift.
3. **Clutter removal.** The direct path and the echo from a flat wall parallel to the scan line look
   the same at every position. Subtracting the mean over all positions (`--meansub`) removes them.
   Subtracting a scan of the empty scene at the same positions (`--bg`) removes everything static.
4. **Backprojection.** For each pixel, compute the speaker→pixel→mic delay at each position, read the
   complex range profile there, restore the carrier phase, and sum. Real reflectors add up in phase;
   everything else averages out. Cross-range resolution is about `λ·R / (2·L)` for aperture length L.

## Simulation first (no hardware)

```bash
./build/sarscan simulate --dir sim          # 51 positions, 2 cm steps, wall at 0.6 m, targets behind it
./build/sarscan image --dir sim             # raw: the wall dominates
python python/plot_sar.py sim --targets "0.25,1.4;0.75,2.0" --wall 0.6
./build/sarscan image --dir sim --meansub   # wall removed: both targets appear
python python/plot_sar.py sim --targets "0.25,1.4;0.75,2.0" --wall 0.6
```

The simulated targets are about 70 dB below the direct path (two passes through a wall that
transmits 30% of the amplitude at 2 kHz and less at higher frequencies, plus spreading loss).

| Raw backprojection | With `--meansub` |
|---|---|
| ![raw](docs/sim_raw.png) | ![meansub](docs/sim_meansub.png) |

In the mean-subtracted B-scan (left of the second plot) the targets are barely visible in any single
position. Only after backprojection over 51 positions do they stand out. Both targets are found to
the centimetre, also with 1 cm random position errors (`--pos-err 0.01`) and with 6 cm steps.

Useful simulation options: `--targets "x,y,amp;..."`, `--wall 0` (no wall), `--wall-t 0.1` (thicker
wall), `--noise 3e-3`, `--pos-err 0.005`, `--step 0.05 --n 21`, `--empty` (background scan for `--bg`).

## Real-world test procedure

Write down for every test: date, room, wall type and thickness, mic and speaker used, band, step,
number of positions, true target positions (with a tape measure), and a photo of the setup. Keep the
scan folder; it holds every raw capture, so it can be reprocessed later with better algorithms.

### Equipment

* MacBook Air (speaker) and either its built-in mic or the iPhone mic over Continuity.
* A tape measure taped to the floor or a table edge, with marks every 2 cm, and a straight edge to
  slide the laptop along. Mark a fixed point on the laptop (for example its left edge) to line up.
* Test targets: a large flat board or tray (strong), a metal pot or a 1.5 L water bottle (point-like),
  a person (weak and moving).

Start with the **built-in Mac mic**: speaker and mic are then fixed in one body and the latency is
stable. Switch to the iPhone mic once that works; tape the iPhone to the laptop so they move together.

### Geometry

x runs along the scan line, y points away from the laptop towards the wall. The scan position is your
mark on the laptop. Measure where the speaker and the mic are relative to that mark and pass it:

```bash
--spk-dx 0.05 --spk-dy 0.0 --mic-dx 0.25 --mic-dy 0.0     # example values in metres; measure yours
```

A few centimetres of error here only shifts the image a little. Point the laptop's speakers at the
wall (screen facing the wall, or the laptop side-on, whichever puts the speakers closest).

### Test 0: does the chain work? (5 minutes)

```bash
./build/sarscan devices
./build/sarscan ping --mic MacBook --avg 4 --out t0
```

Pass if: the direct arrival SNR is above about 40 dB, the direct delay is about the same for all four
pings, and the coherence of the averaged direct path is above 0.9. With the iPhone mic, expect a
direct delay of 50–200 ms that changes between pings; that is fine, alignment removes it. If you see
a clipping warning, lower the volume; if "very quiet", raise it.

### Test 1: VNA ranging in open air (15 minutes)

Put the board 0.5, 1.0 and 1.5 m in front of the laptop, nothing else close by.

```bash
./build/sarscan ping --avg 8 --out t1_050       # repeat for each distance
python python/plot_sar.py t1_050
```

Pass if: the board's echo appears within ±3 cm of the true distance (distance is measured beyond the
direct path, so add half the speaker-to-mic distance if you want board-to-laptop). Also try
`--f0 2000 --f1 20000` for 1 cm resolution, and put two objects 10 cm apart in range to see them
separated. The S21 plot shows a ripple whose period is `c / (2·distance)`; that is the board.

### Test 2: SAR in open air (20 minutes)

No wall yet. Place two bottles or pots at known positions about 1–2 m away, at least 40 cm apart
sideways. First scan the empty scene, then the scene with targets, with the same positions.

```bash
./build/sarscan scan --dir t2_empty --n 41 --step 0.02 --avg 4
./build/sarscan scan --dir t2       --n 41 --step 0.02 --avg 4
./build/sarscan image --dir t2 --bg t2_empty
./build/sarscan image --dir t2 --meansub --out t2_ms    # compare: no empty scan needed
python python/plot_sar.py t2 --targets "0.3,1.2;0.7,1.8"
```

At each position the tool asks you to move to the next mark and press Enter. Keep still and quiet
during the pings (about 1 s per ping). Press `r` to redo a position if the coherence is low.
41 positions × 4 pings take about 5 minutes.

Pass if: each target shows up as a blob within about 5 cm of its true position. Ghost copies to the
sides mean the step is too big for the band; use a smaller step or a lower `--f1`.

### Test 3: through a wall (30 minutes)

Use a thin interior wall or door first (drywall, wooden door), then thicker walls. Put the laptop
10–30 cm from the wall and scan parallel to it. Lower frequencies get through walls better, so start
with 1–5 kHz and a longer chirp for more energy:

```bash
COMMON="--f0 1000 --f1 5000 --len 0.2 --range 4 --n 41 --step 0.025 --avg 8"
./build/sarscan scan --dir t3_empty $COMMON           # nothing behind the wall
./build/sarscan scan --dir t3_target $COMMON          # large board / metal cabinet / person standing still
./build/sarscan image --dir t3_target --bg t3_empty
./build/sarscan image --dir t3_target --meansub --out t3_ms
python python/plot_sar.py t3_target --wall 0.2 --targets "0.5,1.5"
```

Pass if: the target appears behind the wall line in the `--bg` image and not in an image made from
two empty scans (`sarscan image --dir t3_empty --bg t3_empty2`), which tells you what the noise floor
looks like. If nothing shows up, try a stronger target (a large board), more averaging, or a thinner
wall, and note the result: a clean negative is also a result.

### What to report back

For each test: pass or fail, the PNG plots, the measured vs. true distances, the SNR and coherence
numbers that `sarscan` printed, and anything odd (clipping, Continuity dropouts, echoes that should
not be there).

## Known limits

* **Spatial sampling.** For ghost-free images the step must stay below about λ/4 at `f1` (λ/2 if the
  targets are within ±30° of straight ahead). At 8 kHz λ is 4.3 cm, so 1–2 cm steps. `scan` prints
  the ratio before you start.
* **Manual positioning.** Each mark should be within a few millimetres, as `--pos-err` in the
  simulation shows. A motorised rail would make this faster and more precise.
* **Multipath.** Echoes that bounce off the floor, ceiling and side walls show up as false targets.
  Background subtraction helps only for things that do not change.
* **Wall model.** Straight rays and an optional constant extra delay (`--wall-delay-us`). Fine for
  thin walls; thick walls need refraction and a measured wall response.
* **Speaker and mic response.** Normalising on the direct path removes gain drift, but not the
  different directivity of the speaker and mic at different angles.
* **Static scenes only.** A person must stand still during the whole scan.
