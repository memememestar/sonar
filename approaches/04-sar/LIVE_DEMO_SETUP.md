# Live demo setup: Picture behind a wall (SARScope)

**What it shows:** a top-down picture of where objects are behind a wall. The laptop sends short "chirps"
(rising sweep sounds) and times the echoes. You slide the laptop along the wall in small steps, and the
app combines all the echoes into an image, like a very slow, low-resolution radar.

**App:** `4 SAR imaging - SARScope` (in the `Double-click to run` folder on the hackathon Mac)
(Building it yourself: on a Mac, `cmake -S . -B build -DCMAKE_PREFIX_PATH=$(brew --prefix qt) && cmake --build build -j` in `approaches/04-sar/gui`. On Windows, see [WINDOWS.md](../../WINDOWS.md). Device names like "MacBook Air Microphone" are just examples, so pick your own laptop's mic and speakers.)

---

## 0. Practice first, with no hardware (2 minutes)

1. Open the app. **Simulate** is already ticked. Press **Run simulated scan**.
2. The picture builds up. The bright **+** should land inside the **circle** where the hidden object is.
3. Untick **Remove wall**: the wall's echo now drowns everything. That's why this step matters.
4. **Click anywhere on the picture** to move a hidden object there, and it rescans.
5. Play with the **Wall at** slider and the second object.

---

## What you need

| Item | Notes |
|---|---|
| MacBook | built-in speaker + mic (they move together, which is what you want) |
| **Tape measure** taped to a table edge or the floor | with marks every 2 cm, plus a straight edge to slide the laptop along |
| A mark on the laptop | e.g. its left edge. Line that up with the tape every time. |
| Test objects | best: a big flat board or tray, a metal pot, a 1.5 L water bottle. Hardest: a person standing still. |
| Quiet room | keep still and quiet during each ping (about 1 s) |

## How the scan works in the app

1. Untick **Simulate** and press **Turn audio on**.
2. Press **Test ping**. Look at the left panel and the **Last ping** graph:
   - **SNR 40 dB or more:** good
   - "**mic clipped**": lower the Mac's volume
   - "**very quiet**": raise the Mac's volume
3. Settings to start with: **Sweep 2000 → 8000**, **Positions 41**, **Step 2 cm**, **Pings/spot 4**, **Remove wall** ticked.
4. Put the laptop's mark at **0 cm** on the tape, then press **Measure here**. Keep still until it finishes.
5. The panel tells you the next spot (e.g. "put the mic + speaker at 2 cm"). Slide the laptop, then press **Measure here** again.
6. Repeat for all 41 spots (about 5 minutes). From the 2nd spot on, the picture updates live.
7. Made a mistake? **Undo last** removes the last spot. **Clear scan** starts over.

## The tests (in order)

### Test 0: does it hear itself? (2 min)
Just press **Test ping** a few times. **Pass:** SNR above about 40 dB and the "direct sound" time about the same each time.

### Test 1: distance in open air (10 min)
Put the board **0.5 m**, then **1.0 m**, then **1.5 m** in front of the laptop, with nothing else nearby. Press **Test ping** each time.
**Pass:** the **Last ping** graph and the **Echoes** list show a peak within ±3 cm of the real distance.

### Test 2: picture in open air (15 min)
No wall yet. Put two bottles or pots about 1–2 m away and at least 40 cm apart sideways. Measure where they really are.
Do a full 41-spot scan.
**Pass:** a bright blob within about 5 cm of each object. "Ghost" copies to the sides mean the steps are too big: use 1 cm steps or a lower top Sweep.

### Test 3: through a wall (the real goal, 30 min)
Start with a thin wall or door (plasterboard, wooden door), then thicker ones.
- Laptop **10–30 cm** from the wall, sliding **parallel** to it.
- Lower sounds pass walls better, so set **Sweep 1000 → 5000**, **Step 2 cm** (or 3), **Pings/spot 8**.
- Scan once with a big board or metal cabinet behind the wall, then once with **nothing** behind it (the control).
- Then try a person standing still.

**Pass:** a blob where the object is in the first scan, and no blob there in the control scan.

## Reading the screen

- **Picture (middle):** a top-down view. You are at the bottom (dots = the spots you measured), and the distance away from you goes up. The dashed line is the wall (simulation only). The brightest spot is marked **+** and also written on the left.
- **Raw echoes (top right):** each column is one spot and the height is distance. A target makes a curved arc.
- **Last ping (bottom right):** echo strength by distance for the latest measurement.
- **Contrast slider:** shows more or less of the weak stuff.

## Limits of the app version

- It assumes the speaker and mic are in the same place (true enough for a laptop).
- Scans stay in memory only and aren't saved. The command-line tool `sarscan` (see `approaches/04-sar/README.md`) saves every capture and supports an "empty scan" background subtraction and exact speaker/mic offsets, if you need those for a careful experiment.

## What to record for each test

| Test | Wall type, thickness | Sweep | Step | Positions | True object positions | Where the + landed | SNR | Photo? |
|---|---|---|---|---|---|---|---|---|
| | | | | | | | | |
