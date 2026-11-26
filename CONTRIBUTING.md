# Contributing

Welcome to the team! Read [README](README.md) and [How it works](docs/HOW_IT_WORKS.md) first, then [Setup](docs/SETUP.md).

## Workflow

1. **Pull first:** `git pull origin main`.
2. **Branch** for every change: `git checkout -b <your-name>/<short-topic>`, for example `dana/lowband-preset`.
3. **Commit small and often** with clear messages that say what changed and why ("Add 0.3–3 kHz preset for drywall tests").
4. **Push** and open a **pull request** into `main`. Describe what you changed, how you tested it, and include a screenshot or plot when the UI or results change.
5. Get **one review** from a teammate before merging. Don't push directly to `main`.

## Before opening a PR

- [ ] `cmake --build build -j` builds without errors or new warnings.
- [ ] `ctest --test-dir build` passes.
- [ ] If you changed an algorithm, the C core, `web/index.html` and `tools/analyze.py` still agree, or the PR says why not.
- [ ] If you added or changed a control, it has a tooltip and the help text in `Main.qml` and `docs/USAGE.md` is updated.
- [ ] No build output, recordings or large files committed (`build/` and `*.wav` are git-ignored, except `examples/`).

## Code style

- **C (`mac/core/`)**: C11, no Qt, no dynamic allocation in the audio callback, `sc_` prefix for public functions. Keep it portable (no macOS-only APIs outside `sc_audio`).
- **C++ (`mac/app/`)**: glue only. Qt 6, C++17.
- **QML**: one `Main.qml`. Use the existing `Panel`, `Caption`, `HintLabel`, `HelpBtn` components and colours.
- **Python**: NumPy/SciPy only, keep `analyze.py` runnable as a single script.
- Never edit `miniaudio.h`. Upgrade it as a whole file if needed.

## Recording experiments

Results are the point of a hackathon, so make them reproducible:

- Save pings with **Save last ping** and keep the WAV.
- Write a short note per experiment with the date, devices (which mic and speaker), preset (f0, f1, ms), geometry (distances, wall type, photo if possible), and what you saw.
- Put notes and small plots in `experiments/<date>-<topic>/` (create it). Keep large WAV files out of git: share them in the team drive and link to them from the note.

## Ideas to work on

See the open questions in [How it works](docs/HOW_IT_WORKS.md#open-questions). Good first tasks:
- Ping averaging (sum N matched-filter envelopes or raw responses) in `sc_ping.c`.
- Time-gate display in the Mac app (like `analyze.py --gate`).
- Export the echo profile as CSV.
- A backprojection script in `tools/` that combines pings taken at known positions into a 2D image.
