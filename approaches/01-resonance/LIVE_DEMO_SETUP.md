# Live demo setup: Room presence (ResonanceScope)

**What it shows:** whether someone is in a room, from outside it, by listening to how the room "hums".
It answers yes or no only. It can't say where the person is.

**App:** `1 Room presence - ResonanceScope` (in the `Double-click to run` folder on the hackathon Mac)
(Building it yourself: on a Mac, `cmake -S . -B build -DCMAKE_PREFIX_PATH=$(brew --prefix qt) && cmake --build build -j` in `approaches/01-resonance/gui`. On Windows, see [WINDOWS.md](../../WINDOWS.md). Device names like "MacBook Air Microphone" are just examples, so pick your own laptop's mic and speakers.)

---

## 0. Practice first, with no hardware (2 minutes)

1. Open the app, tick **Simulate**, and press **Start**.
2. The big word says **LEARNING** while it learns the pretend empty room (about 10 s with Fast on).
3. When it says **EMPTY**, tick **Person in the room** (bottom left).
4. Within one or two readings it says **SOMEONE INSIDE** (pink), and the line in the top graph jumps above the orange threshold.
5. Untick it, and it goes back to **EMPTY**.
6. Try a smaller **Effect size**. Below about 0.1% it stops noticing. That shows how small a change it can catch.

If this works, the app is fine. Everything below is about the real room.

---

## What you need

| Item | Notes |
|---|---|
| MacBook | its microphone is fine |
| **A speaker with real bass** | Bluetooth speaker, PC speakers with a subwoofer, or a soundbar. **The MacBook's own speakers are too weak below 100 Hz** and will give a low signal-to-noise. |
| A room with a door you can close | the smaller the better, e.g. a bedroom or office |
| A helper (optional) | someone to walk in and out while you watch the screen |

## Setup A: same room (start here)

1. Put the **speaker on the floor in a corner** of the room. Corners make the room's hum strongest.
2. Put the **MacBook anywhere else in the room**, or just outside the open door if the cable or Bluetooth reaches.
3. Close windows. Turn off fans or AC if you can.
4. Open **ResonanceScope** and untick **Simulate**.
   - **Mic:** MacBook Air Microphone
   - **Speaker:** your bass speaker
   - **Volume:** start at 0.5
5. Press **Start**. You'll hear a low hum. **Leave the room and close the door.** Nobody can be inside while it says LEARNING (about 35 seconds).
6. Look at **Details › signal-to-noise** on the left:
   - **above 20 dB:** good
   - **10–20 dB:** works, with more false alarms
   - **below 10 dB:** turn the speaker up, move it into a corner, or use a bigger speaker. Then press Stop and Start again.
7. When it says **EMPTY**, you're monitoring.

## The test script

Have a pen ready and write down the times. The app shows "running … s" on the left.

| Time | What to do | What should happen |
|---|---|---|
| 0:00–0:40 | Room empty (learning) | LEARNING → EMPTY |
| 0:40–2:00 | Room empty | stays **EMPTY**, score around 1 |
| 2:00 | **Control:** open and close the door without going in | should stay EMPTY. If it jumps, the door alone moves the reading. |
| 3:00 | Helper walks in and stands still | **SOMEONE INSIDE** within about 5 s |
| 4:00 | Helper walks around | stays SOMEONE INSIDE |
| 4:30 | Helper leaves and closes the door | back to **EMPTY** within about 5 s |
| 6:00 | Press **Stop** | |

Repeat with the helper standing in a different spot, such as a corner, the middle, or by the wall.

## Setup B: through the wall (the real goal)

Same steps, but the **speaker and MacBook are in the next room or the corridor, pressed against the shared wall**. The test room stays shut. Expect a lower signal-to-noise. Turn the volume up.

## Reading the screen

- **Top graph:** the presence score over time. Around 1 means "same as when empty". Above the orange line means "something changed".
- **Room response (bottom left):** how loud each low note (40–100 Hz) is right now, compared with the empty room in grey.
- **Change per frequency (bottom right):** which notes changed. Pink bars are the unusual ones.

## If it doesn't work

| Problem | Try |
|---|---|
| Signal-to-noise below 10 dB | bigger speaker, put it in a corner, raise Volume |
| Says SOMEONE INSIDE when the room is empty | something changed: a door, AC or the temperature. Press **Re-learn empty room**. More **Empty-room readings** (e.g. 20) also helps. |
| Never detects a person | try 2–3 people at once, or a person standing in a corner. It may simply be too small an effect. That's a real result worth writing down. |
| Door control triggers it as much as a person | the method is seeing air and door changes rather than people. Write that down. |

## What to record for each run

Room size, wall type, speaker model and position, volume, signal-to-noise, and for each event whether it detected it (yes/no) and how fast.

The app doesn't save recordings. If you need raw data to analyse later, the command-line tool does: `./build/resonance run --spk "JBL" --mic "MacBook" --log runs/t1 --record runs/t1.wav` (see README.md).
