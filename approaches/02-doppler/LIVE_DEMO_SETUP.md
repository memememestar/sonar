# Live demo setup: Doppler motion (DopplerScope)

**What it shows:** whether something is moving, whether it's coming **toward** you or going **away**, and how fast.
It plays one steady tone and listens for the tiny pitch shift in the echo off a moving person.
A person standing perfectly still is invisible to it (that's the breathing app's job).

**App:** `2 Doppler motion - DopplerScope` (in the `Double-click to run` folder on the hackathon Mac)
(Building it yourself: on a Mac, `cmake -S . -B build -DCMAKE_PREFIX_PATH=$(brew --prefix qt) && cmake --build build -j` in `approaches/02-doppler/gui`. On Windows, see [WINDOWS.md](../../WINDOWS.md). Device names like "MacBook Air Microphone" are just examples, so pick your own laptop's mic and speakers.)

---

## 0. Practice first, with no hardware (1 minute)

1. Open the app, tick **Simulate**, and press **Start**.
2. A pretend person walks toward the mic for 3 s, then away for 3 s, then stands still. This repeats.
3. Watch the left panel: **MOVING ▲ toward 1.00 m/s**, then **▼ away**, then **STILL**.
4. In the big **waterfall** graph, walking toward shows as a bright band **above** the middle line and walking away **below** it.
5. Try the menu at the bottom left (Stand still / Walk toward / Nobody there), and drag **Echo** down toward −90 dB to see when it stops noticing.

---

## What you need

| Item | Notes |
|---|---|
| MacBook | its own speakers and mic are best to start with |
| A quiet room | no fan, no music, no TV |
| A helper (optional) | to walk while you watch |

## Setup

1. Put the MacBook on a table. **Don't touch the table while testing:** a bump looks like motion.
2. Open **DopplerScope** and untick **Simulate**.
   - **Mic:** MacBook Air Microphone
   - **Speaker:** MacBook Air Speakers
   - **Tone:** 1500 (the **Through wall** button)
   - **Volume:** 0.3
3. Press **Start**. You'll hear a steady beep. The first time, click **Allow** for the microphone.
4. Check **Details › tone level**:
   - **between −40 and −10 dBFS:** good
   - **above −3 dBFS:** "clipping" warning, so lower the Volume
   - **below −70 dBFS:** the mic doesn't hear the speaker. Check the speaker choice and the Mac's volume.

## The test steps (do them in order)

| Step | What to do | What you should see |
|---|---|---|
| **1. Stand still** | Everybody still for 20 s | **STILL**. Strength stays under the white line. |
| **2. Hand wave** | Wave a hand 30 cm in front of the Mac | **MOVING**, bright marks above and below the middle |
| **3. Walk, same room** | Start 4 m away, walk toward the Mac at a normal pace, then walk away | **▲ toward ~1 m/s**, then **▼ away ~1 m/s**. STILL when you stop. |
| **4. Range** | Repeat step 3 starting from 2, 4 and 6 m | Write down the farthest distance where it still says MOVING reliably |
| **5. Through a door** | Mac on one side of a closed door, helper walks on the other side | Weaker, but should still say MOVING |
| **6. Through a wall** | Mac pressed against a wall, helper walks in the next room | Write down the Strength (SNR) and the max distance |
| **7. Control (important!)** | Nobody behind the wall. Someone walks on **your** side, behind the Mac. | Shows whether it's really seeing through the wall or just picking up your own room. Judges will ask about this. |

If the direction looks reversed (walking toward shows "away"), that's fine. Just note it.

## Through-wall tips

- Click **Through wall** (1500 Hz), or type 1000 or 1200 in **Tone**. Lower tones pass walls better.
- Push the Mac 5–10 cm from the wall or door, and turn the **Volume** up.
- Lower **Sensitivity** (e.g. to 10) to catch weaker echoes, at the cost of more false alarms.
- **Same room** (18 kHz) is silent to most adults and very sensitive, but it doesn't go through walls.

## Reading the screen

- **Speed waterfall (top):** the last 30 seconds. Above the dashed middle line means moving toward, below means moving away. Brighter means a stronger echo.
- **Detected speed (bottom left):** one dot per measurement. The shaded parts are where it called MOVING.
- **Doppler spectrum (bottom right):** right now. A peak above the orange dashed line counts as motion.
- The reading **lags about 1 second** behind real movement. That's normal.

## What to record for each run

| Step | Wall type | Distance | Tone (Hz) | Max SNR | MOVING reliable? | Notes |
|---|---|---|---|---|---|---|
| | | | | | | |

The app doesn't save recordings. If you need them, the command-line tool can: `./build/doppler --mic "MacBook" --rec --csv run1.csv` (see README.md).
