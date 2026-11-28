# Setup

There are three ways to work on the project. You only need the one that fits what you're doing.

## A. Mac app (`mac/`)

**Needs:** macOS 13+ (Apple Silicon or Intel), Xcode Command Line Tools, Homebrew, Qt 6, CMake 3.21+.

```bash
xcode-select --install            # skip if already installed (check: xcode-select -p)
brew install qt cmake
git clone https://github.com/memememestar/sonar.git
cd sonar/mac
cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build -j
ctest --test-dir build            # C core unit tests, no audio hardware needed
open build/SoundScope.app
```

Notes:
- **Start the app with `open`** (or by double-clicking), so macOS asks for microphone permission for SoundScope itself. If you run the binary from Terminal, the permission is asked for Terminal instead.
- Denied the permission by accident? Go to System Settings › Privacy & Security › Microphone and enable SoundScope, then restart the app.
- After editing QML or C++, just run `cmake --build build -j` again. The QML is compiled into the app as a resource, so it needs a rebuild too.
- To build **only the C core and tests** (no Qt needed): `cmake -S . -B build -DSOUNDSCOPE_BUILD_APP=OFF`.
- To make a standalone `.app` you can copy to another Mac:
  `"$(brew --prefix qt)/bin/macdeployqt" build/SoundScope.app -qmldir=app/qml`

### Using an iPhone as the microphone

1. Mac and iPhone signed in to the **same Apple ID**, Wi-Fi and Bluetooth on, iPhone nearby (iOS 16+ / macOS 13+).
2. In SoundScope press **Refresh**. The iPhone appears in the **Mic** list as "…iPhone Microphone", and the app pre-selects it.
3. Press **Start** and check the sample rate in the status line.

## B. Web app (`web/`)

A single HTML file with no build step and no dependencies.

- **On a laptop:** `cd web && python3 -m http.server 8000`, then open http://localhost:8000.
- **On a phone:** browsers only allow mic access over **HTTPS**. Options:
  - GitHub Pages (needs a public repo or a paid plan; see [`web/README.md`](../web/README.md#running-on-an-iphone)).
  - Netlify Drop: drag the `web/` folder onto https://app.netlify.com/drop.
  - A tunnel from your laptop: `cloudflared tunnel --url http://localhost:8000`.

## C. Python analysis tools (`tools/`)

```bash
python3 -m venv .venv && source .venv/bin/activate
pip install numpy scipy matplotlib
python tools/analyze.py examples/demo_ping.wav             # echo profile + transfer function
python tools/analyze.py --demo /tmp/demo.wav               # generate a new synthetic ping
python tools/analyze.py ping.wav --gate 0.8 1.6            # time-gate to 0.8–1.6 m
python tools/analyze.py rec.wav --save out.png             # write the figure to a file
```

Recordings from the Mac app are saved to `~/Music/SoundScope/`. The web app saves them through the browser's download or share sheet.

## Troubleshooting

| Symptom | Fix |
|---|---|
| `Could not find a package configuration file provided by "Qt6"` | Pass `-DCMAKE_PREFIX_PATH="$(brew --prefix qt)"`, or run `brew install qt`. |
| CMake cache errors after moving the folder | Delete `build/` and configure again. |
| Spectrum is a flat line at the bottom | Microphone permission denied (see above), or the wrong mic is selected. |
| iPhone not in the Mic list | Unlock the iPhone, check same Apple ID / Wi-Fi / Bluetooth, press Refresh. |
| Ping shows no clear 0 m peak | Turn up the volume, select the right speaker, try the "Audible 2–20 kHz" preset. |
