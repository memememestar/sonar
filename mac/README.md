# SoundScope for macOS (C core + Qt Quick/QML UI)

Native Mac app for the acoustic-SAR hackathon. It takes audio from any macOS input device, including an **iPhone microphone over Continuity**, and splits it into frequencies:

* Live FFT spectrum in dBFS (Hann window, 1k–32k points, log/linear axis, smoothing, peak hold, hover cursor)
* Scrolling spectrogram up to Nyquist (24 kHz at 48 kHz)
* Recording to raw 32-bit float WAV (`~/Music/SoundScope/`)
* Tone generator, and a **chirp ping**: plays a linear chirp on the chosen speaker, records it, cross-correlates (matched filter) and plots echoes by one-way distance. "Save last ping" writes a stereo WAV (L = mic, R = reference chirp) for `../tools/analyze.py`.

## Layout

```
core/            plain C11, no Qt: everything that touches signal or audio
  sc_dsp.[ch]      FFT, windowed spectrum, peak finder, chirp, matched filter, echo picking
  sc_ping.[ch]     ping job: queue chirp, capture window, analyse
  sc_wav.[ch]      streaming float32 WAV writer + reader
  sc_audio.[ch]    device list, capture ring buffer, playback (miniaudio → CoreAudio)
  miniaudio.h      vendored audio library (public domain / MIT-0), v0.11.21
app/             Qt 6 bridge (C++, only glue) and the QML UI
  analyzer.*       QObject wrapper exposing the core to QML
  views.*          spectrum / spectrogram / echo plots (QQuickPaintedItem)
  qml/Main.qml     the window
tests/test_core.c  unit tests for the C core (no audio hardware needed)
../tools/analyze.py   offline analysis in Python (same DSP), shared with the web app
```

QML cannot call C directly, so there is a thin C++ layer in `app/`. All DSP and audio code is C and builds without Qt, so the same core can go into an Android (NDK) app or a dedicated-mic device later. miniaudio already supports Android (AAudio/OpenSL), Linux, Windows and iOS.

## Build on the Mac

```bash
brew install qt cmake                 # one time (Xcode Command Line Tools also needed: xcode-select --install)
cd mac
cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build -j
ctest --test-dir build                # C core tests
open build/SoundScope.app
```

Start it with `open` (or double-click) so macOS asks for microphone permission for SoundScope itself. If you run the binary from Terminal instead, the permission is asked for Terminal. If you denied it once: System Settings › Privacy & Security › Microphone.

To make a standalone app you can copy to another Mac: `"$(brew --prefix qt)/bin/macdeployqt" build/SoundScope.app -qmldir=app/qml`.

## Using the iPhone microphone

1. Mac and iPhone on the same Apple ID, Wi-Fi and Bluetooth on, iPhone nearby (macOS 13+ / iOS 16+).
2. In SoundScope press **Refresh**; the iPhone appears in the **Mic** list (named like "<your name>'s iPhone Microphone"). The app pre-selects any input with "iPhone" in its name.
3. Press **Start**. The status line shows the real sample rate. The highest frequency you can see is half of it.

Things to check early, because they decide whether Continuity is good enough for the ultrasonic tests:
* **Sample rate**: if the iPhone input comes in below 44.1 kHz, the app warns you and 20 kHz is out of reach. A USB-C measurement mic (on the Mac or the iPhone) avoids this.
* **Voice processing**: Continuity may apply noise suppression meant for calls. Compare a recording of a steady tone or a sweep with the Mac's built-in mic to see whether high frequencies or quiet sounds are being cut.
* **Latency**: Continuity adds delay (often 50–200 ms). The ping handles this (it measures distances relative to the direct speaker→mic arrival and listens for an extra second), and the "direct … ms" readout shows you the delay.

## Ping

Pick the speaker (Mac speakers or any output), set f0/f1/length/range, press **Ping**. 0 m = the direct path from speaker to mic; peaks to the right are reflections at distance c·Δt/2 beyond it. Only echoes at least 10 dB above the noise floor are labelled. Theoretical range resolution is c/(2·bandwidth), about 1 cm for 2–20 kHz; real-world resolution is worse. Don't play a tone while pinging, because it raises the noise floor.

## Offline analysis

```bash
pip install numpy scipy matplotlib
python ../tools/analyze.py ~/Music/SoundScope/ping-....wav          # echo profile, transfer function |H| and phase
python ../tools/analyze.py ping.wav --gate 0.8 1.6                  # keep only reflections 0.8–1.6 m away (VNA-style time gate)
python ../tools/analyze.py ~/Music/SoundScope/rec-....wav           # spectrogram + averaged spectrum
python ../tools/analyze.py --demo demo.wav                          # synthetic ping with echoes at 1.2 m and 3.0 m
```

## Tested

On Linux (Qt 6.4, PulseAudio loopback so the speaker output feeds the mic): core unit tests pass (FFT round trip, 19 kHz tone found at 18,999.9 Hz, synthetic echoes found at 1.200 m and 3.001 m, WAV round trip). The app ran headless: a 15 kHz test tone was shown at 15,000 Hz and −6.0 dBFS (expected −6.0), and the loopback ping found the direct path. Not yet run on macOS or with a real iPhone.
