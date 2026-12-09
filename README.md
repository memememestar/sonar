<p align="center"><img src="docs/images/boomber_logo.png" alt="BOOMBER" width="360"></p>

<h3 align="center">Detecting motion behind a wall with a laptop speaker and microphone</h3>

<p align="center">
<img alt="C11" src="https://img.shields.io/badge/core-C11-blue">
<img alt="Qt 6 / QML" src="https://img.shields.io/badge/UI-Qt%206%20%2F%20QML-41cd52">
<img alt="macOS | Windows | Linux" src="https://img.shields.io/badge/platforms-macOS%20%7C%20Windows%20%7C%20Linux-lightgrey">
</p>

**BOOMBER** is a hackathon project (Lev Tech, December 2026; challenge set by Elbit Systems: *"acoustic sensing through walls"*).
It turns an ordinary computer into a **continuous-wave Doppler sonar**: the speaker plays one steady tone, the microphone listens,
and the app reports whether something is **moving**, in which **direction** (toward or away), and how **fast**, with no special hardware.

The engine is **DopplerScope**: real-time DSP written in plain C, with a Qt/QML desktop UI.

![DopplerScope full view: a simulated person walks toward the mic, away, and toward again](docs/images/dopplerscope_full.png)

**The live demo at the hackathon:** DopplerScope running on a MacBook Air (its built-in microphone and speakers), with the demo rig next to it.

![Live demo setup at the hackathon](docs/images/demo_setup.jpg)

| Judges' view (DopplerScope Simple) | Multi-phone simulator (DopplerSim, WebAssembly) |
|---|---|
| ![Simple view](docs/images/dopplerscope_simple.png) | ![DopplerSim](docs/images/dopplersim.png) |

Pitch deck (Hebrew): [docs/presentation/BOOMBER_pitch_he.pdf](docs/presentation/BOOMBER_pitch_he.pdf)

## How it works

```
speaker ──► steady tone f0 ──► wall / room / person ──► microphone
                                                          │
             IQ demodulation at f0  (tone → 0 Hz, person's echo → ±fd)
                                                          │
             CIC + FIR decimation   48 kHz → ~200 Hz
                                                          │
             clutter removal        (static wall echo and direct sound vanish)
                                                          │
             Doppler FFT, 1.28 s    peak ≥ 15 dB above noise → MOTION
                                                          │
             sign of fd → TOWARD / AWAY,   |fd| → speed
```

A person moving at radial speed `v` shifts the echo by `fd = 2·v·f0 / c`; at 1500 Hz, 1 m/s gives about 8.7 Hz.
Because the demodulated signal is complex (I + jQ), positive and negative shifts are distinct, which is what gives direction.
Speed resolution is 0.09 m/s. Full derivation and parameters: [approaches/02-doppler/README.md](approaches/02-doppler/README.md).

## What we built

* **Real-time DSP core in C11** (`approaches/02-doppler/src/sc_doppler.c`): IQ demodulator, multistage decimator, clutter filter, FFT-based detector with an adaptive noise floor. Portable, no dependencies beyond a vendored [miniaudio](https://miniaud.io/) for audio I/O.
* **DopplerScope desktop app** (Qt 6 / QML, C++ bridge): live speed waterfall, detected-speed trace and Doppler spectrum, plus a **Simulate** mode with a "pretend person" so it can be demonstrated anywhere.
* **Three front ends on one engine**: *Full* (engineer view), *Simple* (big TOWARD / AWAY arrow and speed for a non-technical audience), *Dual* (both windows at once on two screens, one shared detector). Settings change live while running.
* **Command-line tool** `doppler`: live, from WAV, or synthetic, with CSV logging for experiments.
* **Multi-sensor extension** (`dopmulti`, `dopsim`): several unsynchronised phones are aligned afterwards by a hand clap; two speakers on different tones give a bistatic estimate of walking direction and rough position. The same C engine is compiled to **WebAssembly** for a browser simulator that runs offline.
* **Cross-platform builds**: CMake everywhere, GitHub Actions CI for Windows, unit tests runnable with `ctest`.

## Status: what was actually tested

I want to be precise about this:

* **Simulation and unit tests:** the DSP is verified against synthetic signals (`ctest` in each approach folder): known speeds and directions are recovered within the 0.09 m/s resolution.
* **Live hardware:** the apps run live on a MacBook Air with its built-in speaker and microphone, and were used for the hackathon's live demo.
* **Not proven:** reliable detection *through* real walls in arbitrary buildings. The simulator does not model room reverberation, building vibration or the microphone's own processing, so real-world range is lower than the simulated numbers. The multi-phone mode was validated in simulation only.

This is a hackathon prototype, not a product.

## Quick start

```bash
# macOS (Linux is the same without brew)
brew install cmake qt
cd approaches/02-doppler
cmake -S . -B build && cmake --build build -j
ctest --test-dir build --output-on-failure      # synthetic tests, no hardware needed
./build/doppler --synth walk.wav && ./build/doppler --wav walk.wav   # command-line demo

cd gui
cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)" && cmake --build build -j
open build/DopplerScope.app                      # tick "Simulate" to try it without a speaker
```

Windows: see [WINDOWS.md](WINDOWS.md). Step-by-step live test: [LIVE_DEMO_SETUP.md](approaches/02-doppler/LIVE_DEMO_SETUP.md).

## How we got here: four approaches

The challenge suggested acoustic SAR imaging. Instead of betting on one idea, we built four detection methods as separate, testable tools, then picked the one that worked best with consumer hardware. Each has its own app with a Simulate mode, a CLI, tests and a test procedure.

| # | Approach | Idea | App |
|---|---|---|---|
| 1 | [Room resonance](approaches/01-resonance/) | A person in a room shifts its 40–100 Hz acoustic modes | ResonanceScope |
| 2 | [**CW Doppler**](approaches/02-doppler/) | **Frequency shift of the echo from a moving person (chosen)** | **DopplerScope** |
| 3 | [Micro-motion / breathing](approaches/03-vitals/) | Phase of a reflected tone tracks sub-millimetre chest motion | VitalScope |
| 4 | [Chirp ranging + SAR](approaches/04-sar/) | Matched-filter echo ranging, then back-projection into a top-down image | SARScope |

Doppler won because it needs only one speaker and one mic, works at audible frequencies that pass through thin partitions, and gives an answer people understand (moving / toward / away / speed). The others were limited by hardware: laptop speakers cannot play 40–100 Hz, and breathing and imaging need far more signal than a wall lets through.

| ResonanceScope | VitalScope | SARScope |
|---|---|---|
| ![](docs/images/resonancescope.png) | ![](docs/images/vitalscope.png) | ![](docs/images/sarscope.png) |

## Repository layout

| Path | Contents |
|---|---|
| [`approaches/02-doppler/`](approaches/02-doppler/) | **BOOMBER / DopplerScope**: C core (`src/`), Qt app (`gui/`), tests, multi-phone tools (`phones/`, `web-sim/`) |
| [`approaches/01-resonance/`](approaches/01-resonance/), [`03-vitals/`](approaches/03-vitals/), [`04-sar/`](approaches/04-sar/) | The other three approaches |
| [`mac/`](mac/) | SoundScope: the original shared audio/DSP core (FFT, chirp, WAV, audio I/O) and analyzer app every approach reuses |
| [`web/`](web/), [`tools/`](tools/), [`examples/`](examples/) | Browser version of the analyzer, offline Python analysis, sample recordings |
| [`docs/`](docs/) | [How it works](docs/HOW_IT_WORKS.md), [architecture](docs/ARCHITECTURE.md), [setup](docs/SETUP.md), [the original SoundScope README](docs/SOUNDSCOPE.md) |

## My role (Meir Weinstadt)

I started the project without Claude Pro. In the preliminary discussion meetings, I told the team that I could lead the development using Claude and that they could count on me.

Leibale and Eytan (the electro-optics students), who already had a basic knowledge of waves (mainly light waves), did the research. I took the four main paths they came up with and turned them into prototypes, which then became our product.

Along the way, I learned a ton about using AI to write apps and features, about working with Git, and about working in a team. I even understood the physics and the algorithms behind it (with some hand-waving).

It was a ton of fun working on this project for those couple of days, and if you are reading this, I hope it will be like that at your company ;)

With peace,<br>
Meir Weinstadt

## Team

Built in a five-person team: Meir Weinstadt, Eytan Halber, Mendel Darf, Leibale Bar Natan, Chaim Shlomo Stauber.
Development was done with AI coding agents (Claude) as pair programmers; design decisions, testing and the live demo were ours.

## License

Copyright © 2026 Meir Weinstadt and the BOOMBER team. All rights reserved. The code is shared for viewing; please ask before reusing it.
