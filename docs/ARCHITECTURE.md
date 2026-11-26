# Architecture

## Repository layout

```
sonar/
├── README.md              project overview and links
├── CONTRIBUTING.md        how we work together
├── docs/                  team documentation
├── mac/                   native macOS app
│   ├── CMakeLists.txt     builds: sccore (C library), test_core, SoundScope.app
│   ├── core/              plain C11, no Qt: all DSP and audio
│   │   ├── sc_dsp.[ch]      FFT, windowed spectrum, peak finder, chirp, matched filter, echo picking
│   │   ├── sc_ping.[ch]     ping job: queue chirp → capture window → analyse
│   │   ├── sc_wav.[ch]      streaming float32 WAV writer and reader
│   │   ├── sc_audio.[ch]    device list, capture ring buffer, playback, tone (miniaudio → CoreAudio)
│   │   ├── miniaudio.h      vendored audio library (public domain / MIT-0), v0.11.21. Do not edit.
│   │   └── miniaudio_impl.c the one file that compiles miniaudio
│   ├── app/               Qt 6 glue (C++) and UI (QML)
│   │   ├── main.cpp         creates the window, registers QML types
│   │   ├── analyzer.[h,cpp] QObject that wraps the C core and exposes properties to QML
│   │   ├── views.[h,cpp]    SpectrumView / SpectrogramView / EchoView (QQuickPaintedItem)
│   │   ├── qml/Main.qml     the whole UI, tooltips and help window
│   │   └── Info.plist.in    bundle info, including the microphone usage text
│   └── tests/test_core.c  unit tests for the C core
├── web/                   single-file web app (HTML + JS, no build)
├── tools/analyze.py       offline analysis in Python (same DSP)
└── examples/              synthetic demo ping and its plot
```

## Why C core + Qt UI

- All signal and audio code is **plain C with no Qt dependency**, so it can be reused in an Android (NDK) app, an iOS app, or an embedded device with a dedicated mic. miniaudio already supports CoreAudio, AAudio/OpenSL, ALSA/PulseAudio and WASAPI.
- QML can't call C directly, so `mac/app/` is a **thin C++ layer**. Keep logic out of it where possible.
- The same algorithms exist in three places: `mac/core` (C), `web/index.html` (JavaScript) and `tools/analyze.py` (Python). Results should agree. **If you change an algorithm, change it in all three or note the difference.**

## Data flow (Mac app)

```
 mic ──► miniaudio capture callback ──► ring buffer (sc_audio)
                                            │
             QTimer every 16 ms (Analyzer::tick)
                                            │
          ┌─────────────────────────────────┼──────────────────────────┐
          ▼                                 ▼                          ▼
  sc_spectrum_process              WAV writer (if recording)    ping job (if pinging)
  (Hann + FFT + dB + smooth)                                    sc_ping_ready? → sc_ping_finish
          │                                                     (matched filter, echo picking)
          ▼                                                            │
  SpectrumView / SpectrogramView                                       ▼
                                                                    EchoView + pingText

 speaker ◄── miniaudio playback callback ◄── sc_audio_play (chirp) / sc_audio_tone
```

Key points:
- The audio callback only copies samples into the ring buffer. All analysis runs on the UI thread's timer, reading from the buffer by absolute frame number.
- `sc_audio_play` returns the **capture frame number** at the moment the chirp was queued. The ping job reads the capture window starting just before that frame, so playback and capture are aligned without needing to know the device latency.
- The ping analysis finds the direct path as the global maximum of the matched-filter envelope and reports echoes relative to it (`sc_find_echoes`, minimum 0.15 m, at least 10 dB above the median floor).

## Where to change things

| I want to… | Edit |
|---|---|
| change a DSP algorithm | `mac/core/sc_dsp.c` (+ `web/index.html`, `tools/analyze.py`), add a test in `mac/tests/test_core.c` |
| change ping timing or echo rules | `mac/core/sc_ping.c` |
| add a setting or a button | property or `Q_INVOKABLE` in `mac/app/analyzer.h/.cpp`, control in `mac/app/qml/Main.qml` |
| change how a plot looks | `mac/app/views.cpp` |
| change help text or tooltips | `mac/app/qml/Main.qml` (help pages are at the bottom of the file) |
| support another platform | reuse `mac/core/` as-is; write a new UI layer |

## Tests

`mac/tests/test_core.c` checks, with no audio hardware: FFT round trip, a 19 kHz tone found at the right frequency and level, synthetic echoes found at 1.200 m and 3.001 m, and a WAV write/read round trip. Run with `ctest --test-dir build --output-on-failure`.
