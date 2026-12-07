# HeartScope: contactless heart rate with ultrasound

> [Português](README.pt.md) · [עברית](README.he.md)

> **Hackathon prototype. Not a medical device.** So far it has only been tested with simulated
> signals on a computer (Linux). It has not yet been tested on a real Mac with real sound, or
> compared with a pulse oximeter on people. Do not use it to make any decision about a patient.

The program measures heartbeats **without touching the person**. The Mac's speaker plays a high,
steady tone (16,000 Hz by default, hard to hear for most adults). The sound bounces off the chest and comes back to the
microphone, and the program measures how much the chest moves with each beat (about 0.1 to
0.5 mm). No wall or anything like that is involved: the patient sits 20–40 cm from the computer.

It is based on approach 3 of the project (`approaches/03-vitals`, breathing by phase tracking),
specialised for the heart.

---

## 1. How it works (high-school physics)

**Wave and wavelength.** Sound is a wave. With speed v = 343 m/s and frequency f = 16,000 Hz, the
wavelength is λ = v / f ≈ 21 mm.

**Phase.** The sound coming back from the chest arrives slightly late. If the chest moves forward
by a distance x, the round trip gets 2x shorter, and the returning wave is "ahead" by a fraction
2x/λ of a whole wave. As an angle (phase):

    Δφ = 4π · x / λ

For the heart, x ≈ 0.2 mm, so Δφ ≈ 4π · 0.2 / 21 ≈ 0.12 rad (about 7°). That is small but
measurable. With a low 1,500 Hz tone (λ ≈ 23 cm) it would be only 0.01 rad, ten times less.
That is why we use a high tone (almost ultrasound) and keep the patient close.

**Separating the chest from the room.** The mic picks up the direct sound from the speaker and
the echoes from walls and furniture, which do not change, plus the echo from the chest, which
does. The program turns the sound into a "pointer" (a complex number, I/Q). The still parts are a
fixed arrow, and the chest echo is a smaller arrow that turns back and forth. Its tip draws an arc
of a circle. The program fits a circle to those points, and the angle around the circle's centre
is exactly Δφ. The formula above turns it into millimetres of chest movement.

**Different clocks.** If the mic and the speaker are different devices (iPhone and Mac), their
clocks differ by a few parts per million (ppm). That makes the whole pointer rotate slowly. The
program measures that rotation (shown as `drift ... ppm`) and undoes it.

**Breathing gets in the way.** Breathing moves the chest about 4 mm, twenty times more than the
heart. It is not a perfect sine wave, so it has "harmonics" (multiples of its frequency) that land
in the heart range. The program finds the breathing frequency, fits breathing plus 5 harmonics,
and subtracts them. Then it uses the chest's velocity (the derivative), which brings out the short
"kick" of each beat and weakens the slow breathing movement.

**Two measurements that must agree.**
1. *Spectrum:* which frequency between 45 and 180 per minute (0.75–3 Hz) has the most energy,
   also adding harmonics 2 and 3 (a heartbeat is a short pulse, so it has harmonics).
2. *Autocorrelation:* how often the shape of the pulse repeats.

If both agree (within 6 bpm) and the signal is strong (SNR) and regular, the reading is **GOOD**.
If the signal is weaker but they still agree, it is **weak**. Otherwise the program shows `---`
instead of making up a number.

---

## 2. What you need

* A Mac with macOS (a MacBook works: it has a speaker and a mic).
* Optional: an iPhone as the mic via Continuity (see step 4.3).
* A quiet place, with no fan or air conditioner blowing at the patient.
* To check the result: a finger pulse oximeter, or someone counting the pulse at the wrist for
  30 s × 2.

---

## 3. Install and build (once)

Open Terminal on the Mac:

```sh
xcode-select --install          # Apple's build tools (first time only)
brew install cmake              # if you don't have Homebrew: https://brew.sh
git clone https://github.com/memememestar/sonar.git
cd sonar/heartbeat
cmake -S . -B build
cmake --build build -j
ctest --test-dir build          # runs the simulated tests; should say "100% tests passed"
```

This builds the terminal program `heartbeat`. To also build the **HeartScope window app**
(needs Qt 6, the same as the other Scope apps):

```sh
brew install qt                 # once
cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build -j
open build/HeartScope.app       # allow microphone access when asked
```

![HeartScope with a simulated patient](docs/heartscope-sim.png)

In the app you choose the mic, speaker, tones, volume and window at the top, press **Start**,
and read the heart rate, its quality (GOOD / WEAK / NO READING), signal strength, regularity and
breathing on the left. On the right are the pulse of the last 10 s, the heart-rate trend since
Start, and the rate spectrum. Tick **Simulate** to try it with a simulated patient (sliders for
heart rate, chest echo and holding the breath). **Record** saves a WAV for later analysis.
Everything below about the terminal program applies to the app too.

First test, with no sound at all (simulated patient):

```sh
./build/heartbeat --demo demo.wav --bpm 80
./build/heartbeat --file demo.wav
```

At the end you should see `final result: 80 beats per minute (good reading)`.

---

## 4. Setup

### 4.1 Microphone permission

The first time you run it live, macOS asks whether Terminal may use the microphone: click
**Allow**. If you already said no: *System Settings → Privacy & Security → Microphone →* turn on
**Terminal**.

### 4.2 Choose mic and speaker

```sh
./build/heartbeat --list
```

This shows a numbered list, for example:

```
Microphones:
  0: MacBook Air Microphone  (default)
  1: iPhone Microphone
Speakers:
  0: MacBook Air Speakers  (default)
```

Use the numbers with `--mic N` and `--spk N`. **Start with the Mac's own mic and speakers**: one
clock, and no voice processing in between.

### 4.3 iPhone as the mic (optional)

With the iPhone and the Mac on the same Apple account, and Wi-Fi and Bluetooth on, the iPhone
shows up as a mic in `--list` (Continuity). Note: the iPhone may filter out high sounds or treat
the audio as a voice call. If the `dBFS` value is very low with the iPhone (below −60) or a
reading never appears, go back to the Mac's mic. This **has not been tested yet**.

### 4.4 Volume

* Mac volume at about 50–70 %. The program plays at `--amp 0.2` (20 % of full scale) by default.
* **Which tones:** the MacBook Air speaker gets much weaker above 16 kHz. Measured on Meir's
  MacBook Air (speaker → its own mic, volume 0.2, Mac volume 56 %): 1–15 kHz ≈ −22 to −33 dBFS,
  16 kHz −41, 17 kHz −55, 18 kHz −57, 19 kHz −73, 20 kHz −95, 21 kHz+ nothing. That is why the
  default is `16000,16500`. With a better external speaker, `18000,18500` is less audible.
* Many adults don't hear 16 kHz, but **children, young people and animals may hear it** and find
  it annoying. Never put your ear against the speaker. If it bothers someone, try
  `--tones 17000,17500` (quieter to the ear, weaker signal) or lower `--amp`.

### 4.5 Patient position

* Patient **lying down or sitting leaning back**, still, in thin clothing (a thick coat muffles
  the echo).
* Mac on a solid table, screen and speakers facing the chest, **20 to 40 cm** away. Further away,
  the echo gets much weaker.
* Nobody walking or talking nearby, and nothing moving between the Mac and the chest.

---

## 5. Use

```sh
./build/heartbeat                      # default mic and speaker
./build/heartbeat --mic 0 --spk 0      # choosing by the numbers from --list
./build/heartbeat --seconds 60 --csv reading.csv --record reading.wav
```

1. Position the patient and run the command. Ctrl-C stops it.
2. For the first 10 s it shows `collecting data`: keep still.
3. After that, one line per second. The first good reading usually appears after 15–20 s.
4. **For the best reading, ask the patient to hold their breath for about 15 s** (if they can).
   It also works while breathing, but holding the breath makes it easier.
5. Check with the oximeter at the same time and write down both numbers.

### Reading the line

```
t= 34.0s  ♥  80.4 bpm  [GOOD]  ▅▅▆▅▆▅▆▅▇▅▅▅  | SNR 19.7 dB  regularity 0.73  (spectrum 80.7 / autocorr 80.1)  breathing 15.0/min  | tone 18500 Hz -26.0 dBFS drift 20.00 ppm
```

| Field | Meaning |
|---|---|
| `♥ 80.4 bpm` | heart rate (average of the two measurements); `---` = no reliable reading |
| `[GOOD]` / `[weak]` / `[no reading]` | quality. "weak" = double-check with the oximeter |
| `▅▅▆▅…` | the pulse over the last 6 s (chest velocity in the heart band) |
| `SNR` | how far the heart peak stands above the noise, in dB. GOOD needs ≥ 14 dB |
| `regularity` | 0 to 1, how similar the beats are to each other. GOOD needs ≥ 0.4 |
| `spectrum / autocorr` | the two independent measurements; they must agree |
| `breathing` | breaths per minute seen at the same time (`?` = not detected) |
| `tone` | which of the two tones gave the cleanest signal |
| `dBFS` | tone level at the mic. Below −60: turn the volume up or move closer |
| `drift` | clock difference in ppm. Mac alone ≈ 0; with an iPhone, a few ppm |
| `MOTION` | the patient moved; wait a few seconds, still |

If you see `tip: hold your breath…`, the program sees the breathing but not the heart.

### Analysing a recording later

`--record reading.wav` saves the mic (left channel) and the tone played (right channel). Then:

```sh
./build/heartbeat --file reading.wav --csv reading.csv
```

### All options

| Option | Default | What it does |
|---|---|---|
| `--list` | | lists microphones and speakers |
| `--mic N`, `--spk N` | system default | chooses the devices |
| `--tones f1,f2` | `16000,16500` | tones played (1 to 4, spaced by multiples of 50 Hz) |
| `--amp A` | `0.2` | tone volume (0 to 1) |
| `--window S` | `20` | seconds analysed per reading (10–60). More = steadier, slower to react |
| `--seconds S` | no limit | stops after S seconds |
| `--record f.wav` | | records for later analysis |
| `--csv f.csv` | | one line per reading (for a spreadsheet) |
| `--file f.wav` | | analyses a recording |
| `--demo f.wav` | | creates a simulated patient: `--bpm 72 --breath 15 --depth 4 --hold --heart-mm 0.2 --echo-db -20 --drift 0 --noise 0.002 --empty` |

---

## 6. What was tested (and what wasn't)

**Tested, in simulation only** (`ctest`, 20 checks, Linux). The simulated patient has pulse-shaped
heartbeats, 3 % beat-to-beat variation, breathing, noise and a clock difference:

| Simulated case | Result |
|---|---|
| 50, 60, 72, 85, 100, 120, 150 bpm with normal breathing, 30 ppm drift | correct (error ≤ 1.5 bpm), GOOD |
| Breath held | correct, GOOD |
| Heart at 75 bpm = 5 × breathing (15/min) | correct |
| Heart movement of 0.1 mm (half of normal) | correct (weak) |
| Chest echo 25 dB below the direct sound | correct (weak) |
| Echo 30 dB below, or 10 × more noise | **no reading** (the method's limit), never a wrong number |
| 12 random cases (45–170 bpm, breathing 10–21/min and 2–6 mm, drift 0–40 ppm) | 12 of 12 correct |
| Nobody in front / breathing only, no heartbeat | never made up a heartbeat (24 of 24) |

**Not tested yet:** a real Mac, a real speaker and mic, an iPhone via Continuity, real people, a
comparison with an oximeter, arrhythmias, children, patients with obesity or thick clothing. The
simulation is optimistic: in real life there is noise, reflections that change, and people who
move.

### First real test (2026-12-07, MacBook Air, Garmin watch as reference)

Three 30 s recordings at about 25 cm (watch: 54–61 bpm). The first version gave **no reading at
all**. The recordings showed why: the tone and the chest echo were clean (−36 to −44 dBFS, the
moving part 5–10 % of the static echo), but the step that took the chest *velocity* amplified
noise above 3 Hz and buried the heartbeat. Without it, the estimates move into the right range
(often 54–60 bpm late in the runs), but the heartbeat stands only 7–10 dB above the noise and is
not regular enough for GOOD or WEAK. So it still shows `---`, which is honest at that signal
level. What should help: sitting closer (10–15 cm), longer recordings (120 s), and an empty-room
recording to set the thresholds on real data.

### Suggested next step (real test, 30 min)

1. Mac alone, nobody in front, 2 min: it should stay on `no reading` the whole time.
2. One person at 30 cm, holding their breath for 15 s, with an oximeter on a finger: write down
   both values, 5 times.
3. The same, breathing normally.
4. The same, at 50 cm.
5. Repeat with the iPhone as the mic.

Record everything with `--record` and `--csv`, so the program can be improved later with real
data.

---

## 7. Files

| File | What it is |
|---|---|
| `core/hb_heart.c/.h` | the algorithm (plain C, no Qt, no audio): demodulation, drift, circle fit, breathing removal, spectrum, autocorrelation, simulator |
| `cli/heartbeat.c` | the terminal program |
| `app/` | the HeartScope window app (Qt 6 + QML), a thin layer over the same core |
| `tests/test_heart.c` | the simulated tests |

It uses `mac/core` (FFT, WAV, miniaudio) and `approaches/03-vitals/core` (tone generator and live
audio) without changing them.
