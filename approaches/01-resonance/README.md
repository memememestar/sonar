# Approach 1: room resonance presence detection (40–100 Hz)

**Question this answers:** can we tell whether someone is in a room, from outside it, by watching how its low-frequency resonances change?

**What it can't do:** say *where* the person is, or track movement. It's a yes/no presence sensor, compared against a measurement of the empty room.

This folder is a self-contained experiment. It reuses the FFT, WAV and miniaudio code from [`mac/core`](../../mac/core) but has its own command-line tool, its own audio loop and its own tests, so it can be built and tested without the Qt app and without touching the other approaches.

## How it works

1. **Probe signal.** The speaker loops a *multisine*: 41 sine tones from 40 to 99 Hz (one every 1.46 Hz), with Schroeder phases so the peak stays low. The signal repeats exactly every 65,536 samples (1.37 s at 48 kHz).
2. **Measurement.** Because the signal is periodic, any 65,536-sample window of the mic in steady state contains exactly one period. One FFT then gives the room's response at the 41 probe frequencies with no windowing error. The FFT bins *between* the tones carry no probe signal, so they measure the background noise and give an SNR. Two periods are averaged per reading, so you get **one reading every 2.7 s**.
3. **Baseline.** With the room empty, it takes 12 readings (about 40 s). For each frequency it stores the mean level and how much it wobbles from reading to reading.
4. **Detection.** Each new reading is compared with the baseline: `z` is the RMS, over all frequencies, of *(change in dB) / (normal wobble at that frequency)*. In an unchanged room `z` stays around 1 or below. The threshold is set automatically from how much the empty-room readings disagree with each other (at least 3). Two readings above threshold in a row switch the state to **PRESENCE**; two clearly below switch it back.
5. **Gain changes are ignored.** By default the average dB change across the band is removed from every reading, so turning the speaker volume up or down does not look like a person. (Use `--no-normalize` to switch this off.)

Why it might work: below ~100 Hz the wavelengths (3.4–8.5 m) are comparable to the room, so the room behaves like a resonator with a few distinct modes. These low frequencies also get through walls far better than higher ones. A person changes the air volume slightly, absorbs some energy and disturbs the pressure pattern, which shifts and damps the modes.

**Honest expectation:** a person is about 0.07 m³ in a ~40 m³ room, so the pure volume effect is tiny (under 0.1 % frequency shift). On the simulated room, the detector needs about a **0.2 % mode shift** (0.14 Hz at 70 Hz) to fire at a 50 dB SNR. Whether real people produce a bigger change than that, through absorption and by being close to a pressure maximum, is exactly what the real-world test has to find out. Doors opening, HVAC and traffic will also move the modes, so the test protocol below includes controls for them.


## Windowed app (ResonanceScope)

`gui/` holds **ResonanceScope**, a Qt/QML app in the SoundScope style: device pickers, a **Simulate** mode that needs no hardware, and live plots. It uses the same C core as the command-line tool.

```bash
cd approaches/01-resonance/gui
cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"   # Windows: see WINDOWS.md
cmake --build build -j
open build/ResonanceScope.app
```

How to test it, step by step: [LIVE_DEMO_SETUP.md](LIVE_DEMO_SETUP.md). Windows build guide: [WINDOWS.md](../../WINDOWS.md).

## Build

On the Mac you only need CMake and the Xcode Command Line Tools (no Qt):

```bash
cd approaches/01-resonance
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure      # simulated-room tests, no hardware needed
./build/resonance                               # help
```

The first live run asks for microphone access **for Terminal** (System Settings › Privacy & Security › Microphone).

## Hardware: the speaker matters most

* **The MacBook Air's own speakers produce almost nothing below ~100 Hz.** Use an external speaker with real bass: a Bluetooth speaker, a soundbar or subwoofer, studio monitors. Bluetooth latency doesn't matter here.
* **Mic:** try both the Mac's built-in mic and the iPhone over Continuity. Call-style voice processing can cut low frequencies, so the `check` command's SNR tells you which one works. A USB measurement mic is best if you have one.
* If you are stuck with laptop speakers, you can still try the method a bit higher, e.g. `--fmin 100 --fmax 250`. The modes there are denser and penetrate walls less, but it tells you whether the pipeline works.

## Real-world test

```bash
./build/resonance devices                                     # find names/numbers
./build/resonance check --spk "JBL" --mic "MacBook"           # set the volume (see below), Ctrl+C
mkdir -p runs
./build/resonance run --spk "JBL" --mic "MacBook" --log runs/t1 --record runs/t1.wav
python3 plot.py runs/t1                                       # pip install numpy matplotlib
```

`--spk` and `--mic` take part of a device name (case-insensitive) or its number from `devices`.

**1. Set the level with `check`.** Turn the speaker up until the SNR is **above 20 dB** and `peak sample` stays **below 0.9**. It also lists the three strongest room modes it hears. Low SNR means the speaker can't make bass or the mic filters it out.

**2. Setup A, same room (start here).** Speaker on the floor in a corner (corners excite every mode), mic anywhere else in the room. Doors and windows shut. Nobody in the room during calibration, including you: start `run` and walk out within a few seconds.

**3. Script for each run** (press **Enter** in the terminal at every entry and exit, which records the ground truth):

| Time | What happens | Press Enter? |
|---|---|---|
| 0:00–0:45 | Calibration, room empty | no |
| 0:45–2:00 | Empty | no |
| 2:00 | Open and close the door **without entering** (control) | no |
| 3:00 | Someone walks in, stands still for 60 s | yes, on entry |
| 4:00 | They walk around for 30 s | no |
| 4:30 | They leave | yes, on exit |
| 4:30–6:00 | Empty | no |
| repeat | 2 more people/positions, then Ctrl+C | |

At Ctrl+C it prints how often the detector agreed with your marks and the mean detection delay.

**4. Setup B, through the wall.** Same as A, but speaker and mic are in the next room or corridor, pressed against the shared wall. The target room stays shut.

**5. Look at the plot** (`runs/t1.png`): top, the score over time with your marks (green) and detections (orange); middle, which frequencies changed (red/blue stripes = modes shifting); bottom, the room's response empty vs. present.

Things to note per run (put them in `experiments/<date>-resonance/`): room size, wall type, speaker and mic, their positions, volume, SNR from `check`, and the agreement % at the end.

### If it doesn't detect

* `z` jumps for the door control as much as for a person → the method is seeing air/door changes rather than people. Try a person standing near a corner, or several people.
* `z` drifts up slowly while empty → temperature/pressure drift. Re-calibrate more often, or try `--adapt 0.02` (slowly follows drift while the room is judged empty).
* SNR below 20 dB → louder speaker, `--avg 4` (one reading per 5.5 s, +3 dB SNR), or a better speaker.
* Want finer frequency resolution to see small shifts → `--nfft-log2 17` (0.73 Hz spacing, 2.7 s periods).

### Offline

```bash
./build/resonance replay runs/t1.wav --log runs/t1-replay      # same analysis on a recording
./build/resonance replay runs/t1.wav --baseline runs/t1.baseline.txt --threshold 4   # try other settings
./build/resonance simulate runs/sim.wav --shift 0.002 --noise 0.05   # synthetic room, person from 60-100 s
./build/resonance replay runs/sim.wav --log runs/sim && python3 plot.py runs/sim
```

Replay needs the same `--fmin/--fmax/--nfft-log2/--every` as the recording if you changed them.

## Outputs

| File | Contents |
|---|---|
| `PREFIX.csv` | One row per reading: time, phase, SNR, noise, level, RMS change (dB), z, threshold, changed, present, your truth mark, frequency that changed most |
| `PREFIX.spectra.csv` | One row per reading: the level at each of the 41 frequencies. Feed this to any later classifier or to the combined system |
| `PREFIX.baseline.txt` | Empty-room mean and spread per frequency, threshold. Reuse with `monitor --baseline` |
| `PREFIX.png` | Plot from `plot.py` |

## Files

| File | What |
|---|---|
| `res_core.[ch]` | Probe signal, analyser, baseline/detector, simulated room. Plain C, no audio I/O |
| `res_audio.[ch]` | Gapless looping playback + mic ring buffer (miniaudio) |
| `resonance.c` | The command-line tool |
| `test_resonance.c` | Tests on the simulated room, plus a sensitivity table |
| `plot.py` | Plots a run |

## Status

Built and tested on Linux: all simulated-room tests pass (no false alarms on the empty room or a 3 dB volume change, a 0.3 % mode shift detected in 9 of 10 readings, presence reported 2 readings, about 5 s, after the change). The live audio path was checked end to end through a PulseAudio loopback. **Not yet run on a Mac or in a real room.**
