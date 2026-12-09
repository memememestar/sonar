# Approach 2: CW Doppler motion detection

**Goal:** tell whether something is **moving** behind a wall, which way, and how fast, using a steady tone.
This is one of four separate approaches (resonance, CW Doppler, micro-motion, chirp/SAR imaging). Each is built and tested on its own first; we combine them later.

![Synthetic test: still, walk toward at 1 m/s, walk away, still](docs/demo_walk.png)

## How it works

1. The speaker plays one steady tone, `f0` (default **1500 Hz**). Low enough to get through a wall, high enough to give a usable Doppler shift.
2. Everything that stands still (the wall, furniture, the speaker's direct sound into the mic) comes back at exactly `f0`.
   A person moving at radial speed `v` comes back shifted by

   ```
   fd = 2 · v · f0 / c        1 m/s at 1500 Hz  →  8.7 Hz
   ```
3. **IQ demodulation:** multiply the mic signal by `e^(−j2π·f0·t)`. The tone moves to 0 Hz, and the person's echo moves to `fd`. Because the result is complex (I + jQ), **+fd and −fd are different**: we know if they walk toward or away.
4. Low-pass and decimate 48 kHz → ~1 kHz → **~200 Hz** (a CIC-2 stage, then a 101-tap FIR). The CIC nulls also kill the strong `2·f0` mixing image.
5. **Clutter removal:** subtract a slow running mean (1 Hz high-pass). The wall echo and speaker leakage are constant, so they vanish. Anything that changes stays.
6. **Doppler FFT** over the last 256 samples (1.28 s): resolution **0.09 m/s** at 1500 Hz. The strongest peak outside ±2 Hz gives speed and direction. It counts as **MOTION** if it is ≥ 15 dB above the median noise in the band.

All DSP is in plain C (`src/sc_doppler.c`), reusing the FFT, WAV and audio code from the SoundScope core in `mac/core/` unchanged. No Qt needed.


## Two microphones, and friends' phones

* **Two mics live:** `doppler --mic X --mic2 Y` (two devices, e.g. Mac + iPhone) or `doppler --mic X --stereo`
  (two channels of one stereo device, `--ch 1,2`). Each mic gets its own detector, printed as lines A and B;
  `--rec` saves both as one stereo WAV, `doppler --wav file.wav --two` replays it.
* **Several phones + two speakers, synced by a clap:** `dopmulti`. Gives walking direction and rough position.
  See [README-multi.md](README-multi.md).

## Windowed app (DopplerScope)

`gui/` holds **DopplerScope**, a Qt/QML app in the SoundScope style: device pickers, a **Simulate** mode that needs no hardware, and live plots. It uses the same C core as the command-line tool.

```bash
cd approaches/02-doppler/gui
cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"   # Windows: see WINDOWS.md
cmake --build build -j
open build/DopplerScope.app
```

How to test it, step by step: [LIVE_DEMO_SETUP.md](LIVE_DEMO_SETUP.md). Windows build guide: [WINDOWS.md](../../WINDOWS.md).

### DopplerScope Simple (judges' view)

The same build also makes **DopplerScope Simple** (`qml/Simple.qml`): same detector and the same settings (in a Settings panel), but no graphs. It shows one big **TOWARD / AWAY / STILL** arrow, the **speed** in m/s with a gauge, and a plain status line (READY, CALIBRATING, LISTENING, MOTION DETECTED, NO SIGNAL, TOO LOUD). The full DopplerScope is unchanged.

```bash
open "build/DopplerScope Simple.app"
```

![DopplerScope Simple, simulated walk toward the mic](docs/dopplerscope_simple.png)

**DopplerScope Switch** holds both views in one app: a **Simple view ⇄** button (bottom right of the full view) and a **Full view ⇄** button (top bar of the simple view) swap them. The run keeps going and both views share the same settings.

**DopplerScope Dual** opens both windows at the same time, driven by one detector with one set of settings (mic, speaker, tone, volume, sensitivity, Start/Stop: change it in either window and both follow). With a second screen the simple window opens maximized there, for the judges.

**Settings can change while running** in all three apps. Volume applies at once; mic, speaker, tone, sensitivity and Simulate restart the detector about 0.3 s later (it re-calibrates for about a second).

## Build (Mac)

```bash
brew install cmake                 # plus Xcode Command Line Tools
cd approaches/02-doppler
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure    # synthetic tests, no hardware
```

## Use

```bash
./build/doppler --list                          # see microphones and speakers
./build/doppler                                 # default mic + speaker, 1500 Hz, until Ctrl-C
./build/doppler --mic "MacBook" --rec --csv run1.csv
./build/doppler --mic iPhone --f0 1200 --amp 0.5
```

The first live run asks for microphone permission **for Terminal** (System Settings › Privacy & Security › Microphone).

Each line is one update (every 0.1 s):

```
    time  carrier                                                 speed
                     [<- away             |           toward ->]
    7.1s  -10.5dB  [    .-               |    .-=@@@@@*=:     ]  +1.00 m/s toward snr 60.3  MOTION
   11.2s  -10.5dB  [   :. -*@@@@@=-:     |    .     .    .    ]  -1.00 m/s away   snr 59.8  MOTION
   14.5s  -10.5dB  [   .      .          |        .           ]    -               snr  8.1
```

* **carrier**: how loud the tone arrives. Above −3 dBFS you risk clipping (lower `--amp`). Below −70 dBFS the mic isn't hearing the speaker.
* **waterfall**: ±2 m/s across (`--vmax`), brighter characters = stronger. Read it as a scrolling spectrogram.
* **snr**: how far the strongest moving echo sits above the noise. Around 8–11 dB is just noise.

Offline tools:

```bash
./build/doppler --synth demo-f1500.wav          # synthetic recording: still / toward / away / still
./build/doppler --wav demo-f1500.wav            # run the C detector on any WAV
pip install numpy scipy matplotlib
python tools/doppler_plot.py demo-f1500.wav --out demo.png   # independent Python check + plot
```

`--rec` names files `doppler-<date>-<time>-f<f0>.wav`, so `doppler_plot.py` reads the tone frequency from the name.

## Real-world test procedure

Do the steps in order. Each step only makes sense if the one before it worked. Write results in the table at the end.

**Setup:** Mac on a table, built-in speakers and built-in mic first (same clock, no Continuity effects). Quiet room, no fan or music. Use `--rec --csv stepN.csv` for every run so we can compare later.

| Step | What to do | What you should see | If not |
|---|---|---|---|
| 0. Hardware | `doppler --list`, then run `doppler` and stay still for 20 s | carrier steady between −40 and −10 dBFS, no MOTION, snr ≤ 12 | No tone heard: check volume and device. MOTION while still: a fan or vibration, or try another `--f0` |
| 1. Hand wave, no wall | Wave a hand 30 cm in front of the Mac, then a book | Bright marks both sides of `|`, MOTION, speed ±0.5–2 m/s | Raise `--amp` or the system volume |
| 2. Walk, no wall | Walk toward the Mac from 4 m, then away, at a normal pace | `+0.8…1.4 m/s toward`, then `away`. Nothing when you stop | Wrong sign = mic and speaker swapped roles; that's fine, note it |
| 3. Range, no wall | Repeat step 2 from 2, 4, 6 m | Note the largest distance where MOTION is still steady | |
| 4. Through a door | Mac on one side of a closed interior door, person walks on the other side | Weaker, but still MOTION | Try `--f0 1000` (gets through better), louder volume, Mac 5–10 cm from the door |
| 5. Through a wall | Same as 4 with a drywall/plaster wall, then a block/concrete wall | Note snr and max range for each wall type | Try `--f0 1000` and `1200`; put the Mac against the wall |
| 6. Control | Same as 5 but nobody on the other side, someone walks on **your** side behind the Mac | Shows whether you're detecting the wall-side person or your own room | Important: this is what judges will ask |
| 7. iPhone mic | Repeat 2 and 5 with `--mic iPhone` | Compare with built-in | Continuity may filter steady tones as "noise". If the carrier is unstable or drops, stay with the built-in mic or use a USB mic |

Tips:

* **Who moves matters.** The Mac must stand still. Touching the table shows up as motion.
* **Stand still = invisible.** Zero speed means zero Doppler. That's expected for this approach (approach 3 covers it).
* The readout **lingers about 1 s** after you stop, because the analysis window is 1.28 s long.
* Afterwards run `python tools/doppler_plot.py doppler-....wav` on each recording to see the full spectrogram, carrier level and phase. Steps in the carrier = something was bumped. Jumps in phase = audio dropouts (common with Continuity).

### Results log (fill in)

| Date | Step | Wall | Distance | f0 | Mic | Max snr | MOTION reliable? | Notes |
|---|---|---|---|---|---|---|---|---|
| | | | | | | | | |

## What the tests prove (and don't)

`ctest` runs `tests/test_doppler.c` on synthetic signals (`src/sc_dopsim.c`): a static wall echo, a person standing, walking toward and away, plus white noise.

* No false motion from the wall alone at 48, 44.1 and 16 kHz sample rates.
* Speed within 0.001 m/s and correct direction at 0.5, 1 and 2 m/s, with tones of 1000, 1500 and 2000 Hz.
* With only white noise at −80 dBFS, a 1 m/s walker is detected down to **−90 dB below the wall echo**.

That last number is an upper bound. Real limits come from things the simulation doesn't model: room reverberation, building vibration, the mic's own processing, and the speaker's distortion. Steps 3–5 above measure the real number.

## Known limits of this approach

* **Moving targets only.** A person who stops disappears after about 1 s.
* **No range.** You learn speed and direction, not distance. Combine with the chirp ping (approach 4) for range.
* **One speed at a time** in the readout (the strongest). The waterfall shows several.
* **Your own room counts too.** Anything moving on your side of the wall (you, a curtain, a fan) is detected the same way. Step 6 checks this.
* Not yet run on a Mac or with real hardware: built and tested on Linux with synthetic signals only.

## Files

```
src/sc_doppler.[ch]   detector: mixer, decimation, clutter removal, Doppler FFT, detection
src/sc_dopsim.[ch]    synthetic scene for tests and demos
src/doppler_cli.c     terminal tool: live, --wav, --synth, --list, two mics (--mic2 / --stereo / --two)
src/sc_audio2.[ch]    two-microphone capture (one stereo device or two devices)
src/sc_multi.c ...    several phones + speakers: see README-multi.md
tests/test_doppler.c  ctest suite
tools/doppler_plot.py independent Python analysis and plot
```

## Later: combining with the other approaches

The detector takes plain mic samples and is independent of the audio device, so it can run in the SoundScope app next to the ping (for example a tone at 1.5 kHz plus chirps in another band) by calling `sc_doppler_push` from the same capture buffer. The CSV columns (`t, v_mps, snr_db, motion, carrier_dbfs, phase_rad`) are meant for comparing approaches on the same recordings.
