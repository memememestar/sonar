# Sonar: seeing through walls with sound

Hackathon project: use ordinary speakers and microphones (a Mac, an iPhone) as an **acoustic radar**. We play a known sound, record the echoes, and turn their arrival times into distances. The long-term goal is to detect objects behind thin walls by moving the sensor and combining many measurements (acoustic synthetic-aperture "SAR").

The main tool right now is **SoundScope**, a test bench that does two things:

1. **Live sound analyzer**: shows which frequencies the microphone hears (spectrum and spectrogram).
2. **Chirp sonar ("ping")**: plays a frequency sweep, cross-correlates the recording with it, and plots an **echo profile** (reflection strength vs. distance).

![SoundScope on macOS](mac/docs-screenshot.png)

## What's in this repo

| Folder | What it is | Start here if… |
|---|---|---|
| [`mac/`](mac/) | Native macOS app. Signal processing and audio in plain **C** (`mac/core/`), UI in **Qt 6 / QML** (`mac/app/`). Can use an iPhone as the mic over Continuity. | you have a Mac and want the most capable tool |
| [`web/`](web/) | The same idea as a single self-contained web page (`index.html`, no build step). Runs in Safari or Chrome on a phone. | you want to test on a phone, Android, or any laptop |
| [`tools/`](tools/) | `analyze.py`: offline Python analysis of recorded WAV files (echo profile, transfer function, time gating). | you want to dig into recorded data |
| [`approaches/`](approaches/) | Separate experiments for each through-wall method (resonance, Doppler, micro-motion, imaging), each testable on its own. | you are working on one detection method |
| [`examples/`](examples/) | A synthetic ping recording (echoes at 1.2 m and 3.0 m) and its analysis plot. | you want to see what a good result looks like |
| [`approaches/03-vitals/`](approaches/03-vitals/) | **Approach #3**: detect a still, breathing person from the phase of a reflected tone. Own Mac app (VitalScope), CLI, Python tool and a real-world test procedure. | you want to test breathing / micro-motion detection |
| [`approaches/04-sar/`](approaches/04-sar/) | Approach #4 test bench: acoustic VNA (S21, range profile) and SAR backprojection imaging, as a command-line tool with simulation and a real-world test procedure. | you want to try through-wall imaging |
| [`docs/`](docs/) | Team documentation (below). | everyone |

## Documentation

Read these in order if you're new:

1. **[How it works](docs/HOW_IT_WORKS.md)**: the physics and signal processing, from FFT to matched filter to echo distance, and why walls are hard.
2. **[Setup](docs/SETUP.md)**: build the Mac app, run the web app, install the Python tools.
3. **[Usage guide](docs/USAGE.md)**: every control in the app, recommended settings, and first experiments to run.
4. **[Architecture](docs/ARCHITECTURE.md)**: code layout, data flow, and where to change things.
5. **[Contributing](CONTRIBUTING.md)**: branches, pull requests, coding style, and how to record experiments.

## Quick start (Mac)

```bash
brew install qt cmake          # also needs Xcode Command Line Tools
cd mac
cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build -j
ctest --test-dir build
open build/SoundScope.app
```

Allow microphone access, choose a mic, press **Start**, then **Ping**. Press **Help** (or F1) in the app for a built-in guide.

## Quick start (Python, no hardware)

```bash
pip install numpy scipy matplotlib
python tools/analyze.py examples/demo_ping.wav
```

## Status

- Mac app builds and runs on macOS (Apple Silicon, Qt 6 from Homebrew). Core unit tests pass.
- Web app tested on Linux; needs HTTPS to get mic access on a phone.
- Not yet validated: iPhone mic over Continuity at ultrasonic frequencies, and real through-wall measurements. See the open questions in [How it works](docs/HOW_IT_WORKS.md#open-questions).
