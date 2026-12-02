# Building the sonar apps on Windows

There are four apps, one per approach. Each one has a **Simulate** mode, so you can try it without any special hardware.

| App | What it does | Folder to build |
|---|---|---|
| **ResonanceScope** | Is someone in the room? (low hum, 40–100 Hz) | `approaches/01-resonance/gui` |
| **DopplerScope** | Is something moving, toward or away, and how fast? | `approaches/02-doppler/gui` |
| **VitalScope** | Breathing rate of a person sitting still | `approaches/03-vitals` |
| **SARScope** | Top-down picture of objects behind a wall | `approaches/04-sar/gui` |

Each approach folder (e.g. `approaches/02-doppler/`) has a `LIVE_DEMO_SETUP.md` that explains how to test it for real.

---

## Fastest way: ready-to-run apps in the `windows/` folder

All four apps are already built for Windows in [`windows/`](windows/README.md). No installs needed:

1. On GitHub, open **`windows/SonarScopes-windows.zip`** and click **Download raw file** (the down-arrow button, top right).
2. Right-click the zip, **Extract All…**, open the `SonarScopes` folder.
3. Double-click `DopplerScope.exe` (or any of the other three). If Windows says "Windows protected your PC", click **More info › Run anyway**.

Cloned the repo? They're already unpacked in `windows\SonarScopes\`. See [windows/README.md](windows/README.md) for details.

(Also available: every push builds the apps on Windows automatically. In GitHub **Actions**, open the latest green
**Windows build (…)** run and download an artifact such as `DopplerScope-windows`.)

---

## Building it yourself (about 30–45 minutes the first time, mostly downloads)

### 1. Install the tools (once)

1. **Visual Studio 2022 Community** (free): https://visualstudio.microsoft.com/vs/community/
   In the installer, tick **"Desktop development with C++"**. That includes the compiler and CMake.
2. **Qt 6** (free for open-source use): https://www.qt.io/download-qt-installer-oss
   - Sign in or create a Qt account when the installer asks.
   - Choose **Custom installation**, open **Qt › Qt 6.8.x**, and tick **MSVC 2022 64-bit**. Nothing else is needed.
   - Note the folder, usually `C:\Qt\6.8.3\msvc2022_64` (your version number may differ).
3. **Git for Windows**: https://git-scm.com/download/win (all defaults are fine).
   (Or skip Git: on GitHub click **Code › Download ZIP** and unzip it.)

### 2. Get the code

Open **"x64 Native Tools Command Prompt for VS 2022"** from the Start menu. This matters: a normal command prompt can't find the compiler. Then:

```bat
cd %USERPROFILE%\Documents
git clone https://github.com/memememestar/sonar.git
cd sonar
```

Everything is on the `main` branch, so that's all you need.

### 3. Build an app

Example for DopplerScope. Change the folder and the Qt path to match yours:

```bat
cd approaches\02-doppler\gui
cmake -S . -B build -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64
cmake --build build --config Release
```

The build also copies the Qt files next to the app, so you can then double-click:

```
approaches\02-doppler\gui\build\Release\DopplerScope.exe
```

The other apps work the same way:

| App | `cd` into | Then run |
|---|---|---|
| ResonanceScope | `approaches\01-resonance\gui` | `build\Release\ResonanceScope.exe` |
| DopplerScope | `approaches\02-doppler\gui` | `build\Release\DopplerScope.exe` |
| VitalScope | `approaches\03-vitals` | `build\Release\VitalScope.exe` |
| SARScope | `approaches\04-sar\gui` | `build\Release\SARScope.exe` |

### 4. Optional: command-line tools and self-tests

Each approach folder (one level up from `gui`) also builds a command-line tool plus automatic tests:

```bat
cd approaches\02-doppler
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

(For `03-vitals`, add `-DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64` because it builds the app too, or `-DVITALS_BUILD_APP=OFF` to skip it.)

---

## First run

- Tick **Simulate** and press **Start** (SARScope: **Run simulated scan**). It should work right away.
- For a live run, untick Simulate. Windows must allow microphone access:
  **Settings › Privacy & security › Microphone** → turn on **"Let desktop apps access your microphone"**.
- Pick your laptop's built-in microphone and speakers in the app. Avoid headsets with noise cancelling, which remove the steady tones these apps rely on.

## Troubleshooting

| Problem | Fix |
|---|---|
| `cmake` or `cl` "not recognized" | You're not in the **x64 Native Tools Command Prompt for VS 2022**. |
| "Could not find a package configuration file provided by Qt6" | The `-DCMAKE_PREFIX_PATH=...` path is wrong. Check the folder under `C:\Qt`. |
| The .exe says a Qt DLL is missing | Run `C:\Qt\6.8.3\msvc2022_64\bin\windeployqt.exe --qmldir qml build\Release\DopplerScope.exe` (VitalScope: `--qmldir app\qml`). |
| Built before, changed the Qt path | Delete the `build` folder and run the two cmake lines again. |
| Live mode hears nothing | Check the Windows microphone privacy setting above, and the speaker volume. |
