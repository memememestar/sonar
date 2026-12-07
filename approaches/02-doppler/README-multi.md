# Approach 2, multi: friends' phones + two speakers

**Goal:** turn a few unsynchronised phones and two Bluetooth speakers into one multi-sensor Doppler
system that says not only *that* someone moves behind the wall, but **which way they walk**
(along the wall, away from it, diagonally) and roughly **where**.

![Synthetic test: 2 speakers, 3 phones with wrong clocks and late starts](docs/multi_sim.png)

*Left: the 6 speaker/phone pairs each measure a different projection of the walker's speed.
Right: the solved velocity (arrows) and position, against the true path (grey).*

## The idea

* **Clap sync (Meir's idea).** Every phone just records a WAV, started by hand whenever. One sharp
  clap that all phones hear lines the recordings up afterwards. A second clap at the end also
  measures how fast each phone's clock runs. This simulates a real system where all mics are wired
  to one clock.
* **The tone is a second clock check.** We know the exact tone frequency, so the frequency each phone
  *measures* tells us its clock error too. With only one clap, that is what corrects the drift.
* **Two speakers, two tones** (e.g. 1500 and 1800 Hz). The Bluetooth delay of each speaker doesn't
  matter: CW Doppler only looks at frequency. Each phone hears both tones, so 2 speakers × N phones =
  2N Doppler sensors.
* **Geometry.** A walker at position `p` with velocity `v` changes each pair's path
  `|p − speaker| + |p − phone|`. Each pair therefore reports `v` projected on a different direction.
  A least-squares fit over all pairs (and the last second of readings) gives `v` and roughly `p`.
* **Voting.** MOTION is only called when at least half of the pairs see it.

For Doppler, sync only has to be good to a few milliseconds (updates are every 100 ms), so a clap at
different distances from the phones (3 ms per metre) is fine.

## What you need

* 2–4 phones (Android or iPhone) with a recorder app that saves **WAV** (uncompressed). On Android,
  any recorder app that can save WAV (RecForge II and ASR Voice Recorder are two that could, check the format setting); turn off noise suppression / "voice"
  modes if the app has them. AAC/M4A works after converting: `ffmpeg -i in.m4a out.wav`.
* 2 speakers (e.g. JBLs) and something to play a WAV on each (a phone or laptop per speaker).
* A tape measure.

## Build

```bash
cd approaches/02-doppler
cmake -S . -B build && cmake --build build -j
ctest --test-dir build --output-on-failure        # includes the multi-phone test
```

## Live simulator (demo fallback)

Open [web-sim/DopplerSim.html](web-sim/README.md) in any browser: drag a person behind the wall or play one of
10 scenarios, and watch the real detector code track direction and position live. `./build/dopsim` runs
the same scenarios without a window and prints a score table.

## Try it without hardware

```bash
./build/dopmulti --sim sim                         # 2 JBLs, 3 phones with wrong clocks, a walk
./build/dopmulti sim/scene.txt --csv sim/run.csv
python tools/dopmulti_plot.py sim/run.csv --scene sim/scene.txt --truth sim/truth.csv --out sim.png
```

## Field procedure

Easiest: let the phones stream to your computer over Wi-Fi with [phones/](phones/README.md) (a web
page, nothing to install). It writes the WAVs and `scene.txt` for you, so steps 3, 6 and 7 below shrink to
"open the page, tap Start". Or record on each phone with a recorder app:

1. **Make the tone files** (once): `./build/dopmulti --tone jbl1.wav --f0 1500` and
   `./build/dopmulti --tone jbl2.wav --f0 1800`. Each is 10 minutes long.
2. **Place everything on our side of the wall** and measure positions in metres. `x` runs along the
   wall, `y` goes through it (our room is negative `y`, the wall is `y = 0`, the far room positive).
   Spread phones and speakers along the wall; the wider the spread, the better the direction.
3. **Start the speakers** (moderate volume) and **start recording on every phone**.
4. **Clap** once, loudly, somewhere in the middle of the phones. Wait 2 s.
5. Someone **walks** in the far room. Write down what they did (e.g. "along the wall left to right,
   then away"). Everyone on our side **stays still**.
6. **Clap** again, then stop all recordings. Copy the WAVs to the laptop.
7. Write `scene.txt` next to the WAVs:

   ```
   speaker JBL1   0.5 -0.3  1500        # name  x  y  tone
   speaker JBL2   3.5 -0.3  1800
   mic     dana   1.0 -0.2  dana.wav    # name  x  y  file
   mic     omer   2.0 -0.2  omer.wav
   mic     yael   3.0 -0.2  yael.wav
   area    -0.5 0.3 5 5                 # where someone can walk: xmin ymin xmax ymax
   ```

8. Run `./build/dopmulti scene.txt --csv run.csv`, then plot with `tools/dopmulti_plot.py`.

The first thing printed is the **sync report**: when each phone started relative to phone 1, and its
clock error measured two ways (claps and tone). The two numbers should agree within a few ppm. If a
phone shows 0 or 1 claps, clap louder or closer to it.

Control test: repeat with nobody in the far room and someone walking on **our** side. Compare.

## Output

```
   time  s1m1  s1m2  s1m3  s2m1  s2m2  s2m3   votes
   11.0s  -0.34 -0.37 -0.40 -0.42 -0.46 -0.48  6/6  MOTION 0.55 m/s away from wall  at ( 4.0,  2.6)
```

Each column is one pair (speaker 1 → phone 1, …): its speed in m/s, `+` = the path is getting
shorter, `.` = that pair sees nothing. Then how many pairs agree, the solved speed and heading, and
the rough position.

## What the simulation shows (and doesn't)

`tests/test_multi.c` runs a 30 s scene: 2 speakers (1500/1800 Hz, clocks +30/−20 ppm), 3 phones
(48 / 44.1 / 48 kHz, clocks −40/+60/+25 ppm, started 0 / 0.7 / 1.3 s apart), a person echo 45 dB
below the wall echo, claps at 2 s and 28 s.

* Start offsets recovered within 1.5 ms, clock errors within 1 ppm (claps) and 0.1 ppm (tones).
* With only one clap, the tones alone recover the clock errors.
* No false MOTION while the person stands still; MOTION on every update while walking.
* Velocity on straight legs: mean error 0.07 m/s (x) and 0.04 m/s (y).
* Position is **rough**: about 1 m on average, worse right after a turn. All devices sit on one line
  along the wall, so distance from the wall is the weakest part. A phone placed somewhere else (in a
  side room, or around a corner) should help.

Two real problems the simulation found and fixed, which also matter for the single-mic tool:

1. A phone and a Bluetooth speaker run on different clocks, so the wall echo is not exactly at 0 Hz
   (about 0.1 Hz off). The old clutter filter left a residue that looked like a slow walker. The
   detector now tracks that slow rotation (`src/sc_doppler.c`).
2. Lining up recordings by linear interpolation created fake motion a few Hz from the tone. The
   resampler is now a windowed sinc.

Not yet tested with real phones or speakers.

## Files

```
src/sc_multi.[ch]      clap finder, tone clock check, resampler, bistatic velocity solver
src/sc_mrun.[ch]       the pipeline: sync -> one detector per (tone, phone) -> vote -> solve
src/sc_msim.[ch]       synthetic multi-phone scene
src/dopmulti_cli.c     dopmulti: --tone, --sim, run a scene
phones/                web page + Python server: phone mics over Wi-Fi -> synced WAVs
tests/test_multi.c     ctest suite
tools/dopmulti_plot.py plot of pair speeds and the solved track
```
