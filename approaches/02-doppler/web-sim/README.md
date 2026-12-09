# DopplerSim: live through-wall simulator in the browser

**Open `DopplerSim.html`** (double-click; works offline, also on a phone or tablet). Nothing to install.

![DopplerSim](../docs/dopplersim.png)

Top view: the wall is the grey line, our room (2 phones on the wall, 2 JBLs on 1500 / 1900 Hz) is below
it, the room behind the wall above it. The blue dot and arrow are what the system *thinks*: position,
direction and speed. The grey dot is the real person (untick "Show the real person" for the demo).

* **Drag the person:** hold the mouse (or a finger) where the person should walk to.
* **Scenario:** 10 scripted walks, looping, with a live score (detection, false alarms, direction and
  position error): along the wall, toward/away, diagonal, stop and go, thick wall, noisy room, someone in
  OUR room, two people, full tour, empty room.
* **Move the devices:** drag a phone or a speaker to see how the layout changes the result (put all four
  on one line and the position gets much worse).
* **Conditions:** wall echo level, room noise, arm/leg swing (spreads the Doppler peak like a real walker).
* Click a sensor pair to see its Doppler waterfall.

The page runs the real C code (`../src/sc_mlive.c` + the same detector, voting and solver as `dopmulti`)
compiled to WebAssembly. Same engine without a window, with a score table:

```bash
cd approaches/02-doppler && cmake -S . -B build && cmake --build build -j
./build/dopsim              # all scenarios
./build/dopsim --list
./build/dopsim --scenario 6 --csv run.csv --noise -60 --dbc -55
```

## What the simulation includes, and what not (yet)

Included: direct sound of each speaker at each phone, the person's echo with a path loss, arm/leg
micro-Doppler, white noise, a stronger echo for someone on our side of the wall.
Not included yet: room reverberation and other moving clutter (fans, curtains), speaker distortion, phone
clock drift during the run (the clap sync is tested separately by `dopmulti --sim`), wall resonance. So
the scores are an upper bound for the real thing.

Known weakness it shows: **"Someone in OUR room"** gives false alarms (and a wrong position behind the
wall). The fix (amplitude gate + wall-side check) is a next step.

## Rebuild the page after changing the C code

```bash
./web-sim/build.sh     # needs LLVM clang + wasm-ld (Linux, or on a Mac: brew install llvm lld)
```
