# Ready-to-run Windows apps

Nothing to install and nothing to build: download, unzip, double-click.

| App | What it does |
|---|---|
| **ResonanceScope.exe** | Is someone in the room? (low hum, 40–100 Hz) |
| **DopplerScope.exe** | Is something moving, toward or away, and how fast? |
| **VitalScope.exe** | Breathing rate of a person sitting still |
| **SARScope.exe** | Top-down picture of objects behind a wall |

## How to get them

1. Download **[SonarScopes-windows.zip](SonarScopes-windows.zip)** (about 27 MB): open it on GitHub and click the
   **Download raw file** button (the arrow pointing down, top right of the file view).
   You need to be signed in to GitHub with access to this repo.
2. Right-click the zip, choose **Extract All…**, and open the `SonarScopes` folder it creates.
3. Double-click any of the four `.exe` files.

If you cloned the repo with Git, the same apps are already unpacked in [`SonarScopes/`](SonarScopes).

Keep the files together: the `.exe` files share the `.dll` files and the `qml`, `platforms` and
`imageformats` folders next to them. You can create desktop shortcuts to the `.exe` files.

## First run

- **"Windows protected your PC"**: the apps aren't signed by a company, so Windows warns the first time.
  Click **More info**, then **Run anyway**.
- Tick **Simulate** and press **Start** (SARScope: **Run simulated scan**) to try it without any setup.
- For a live run, untick Simulate and allow the microphone:
  **Settings › Privacy & security › Microphone** → turn on **"Let desktop apps access your microphone"**.
- Use the laptop's built-in microphone and speakers. Noise-cancelling headsets remove the steady tones these apps rely on.

Each approach folder (e.g. `approaches/02-doppler/`) has a `LIVE_DEMO_SETUP.md` explaining how to test it for real.

## How these were made

They're cross-compiled on a Mac with MinGW-w64 and the official Qt 6.12 MinGW kit, then packed with the Qt files
they need. The **Windows ready-made apps check** workflow (GitHub › Actions) starts each `.exe` on a clean Windows machine
after every change to this folder.

To rebuild after changing the code (on a Mac with Homebrew `mingw-w64`, `qt` and `cmake`):

```bash
windows/build-tools/build-on-mac.sh
```

This updates `SonarScopes/` and `SonarScopes-windows.zip`; then commit both.

**Note:** the build tools themselves (the Windows Qt kit and the compiler, about 1 GB) are deliberately **not** in this repo,
so cloning stays small. They live only on the Mac that builds the apps (in `windows-cross-tools/` next to the repo there).
`build-tools/` here holds only the small scripts; `build-on-mac.sh` downloads the Qt kit again if it's missing. Building on Windows instead is described in
[../WINDOWS.md](../WINDOWS.md).
