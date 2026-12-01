# Live demo setup: Breathing (VitalScope)

**What it shows:** that someone is there **even when they're sitting perfectly still**, by picking up the
few millimetres their chest moves when they breathe. It shows the breathing rate (breaths per minute) and, with a strong echo, a rough heart rate.

**App:** `3 Breathing - VitalScope` (in the `Double-click to run` folder on the hackathon Mac)
(Building it yourself: on a Mac, `cmake -S . -B build -DCMAKE_PREFIX_PATH=$(brew --prefix qt) && cmake --build build -j` in `approaches/03-vitals`. On Windows, see [WINDOWS.md](../../WINDOWS.md). Device names like "MacBook Air Microphone" are just examples, so pick your own laptop's mic and speakers.)

---

## 0. Practice first, with no hardware (2 minutes)

1. Open the app, tick **Simulate**, and press **Start**.
2. After about 8 s: **DETECTED, about 15/min**, with a smooth teal wave in the top graph.
3. Drag the **Chest echo** slider (bottom left) down. Somewhere around −60 dB it loses the breathing. That shows how weak an echo it can handle.
4. Untick **Person present**: it should switch to **NOT DETECTED** after a while.

---

## What you need

| Item | Notes |
|---|---|
| MacBook on a **solid** table | a wobbly table looks like breathing |
| A person who can sit still for a minute | they're the "target" |
| A second person (or a metronome app) | counts the real breaths, so you can check the app |
| Quiet room | no fans, no AC, no music, nobody walking around |

Keep the volume moderate. The 1.5 kHz tones are audible and annoying. Never put your ear next to the speaker at high volume.

## Setup

1. Open **VitalScope** and untick **Simulate**.
   - **Mic:** MacBook Air Microphone (it may pick an iPhone if one is nearby, so switch it to MacBook to start)
   - **Speaker:** MacBook Air Speakers
   - Tones: **Same room** (silent, most sensitive) to start; **Through wall** later
   - **Volume:** 0.3 · **Window:** 30 s
2. Press **Start** and click **Allow** for the microphone the first time.
3. The first result shows after about 8 s. It gets steadier by 30 s.

## The test stages (in order)

### Stage 1: empty room, no false alarms (2 min)
Nobody in front of the laptop. Point it at an empty corner, or leave the room.
**Pass:** stays **NOT DETECTED** the whole time. If it says DETECTED, something in the room is moving (fan, curtain, table vibration). Fix that first.

### Stage 2: same room, 50 cm (3 min)
**Same room** preset. The person sits still 50 cm in front of the laptop, facing it.
1. Breathe normally for 60 s.
2. Breathe slowly in time: in 3 s, out 3 s (that's **10/min**) for 60 s.
3. Breathe faster (**20/min**) for 60 s.
4. **Hold your breath** for 20 s.

**Pass:** the big number is within ±2 of the counted rate. The confidence bar goes down while the breath is held.
Then repeat at **1 m** and **2 m** to find the distance limit.

### Stage 3: same room, through-wall tones (3 min)
Click **Through wall** and repeat Stage 2. This shows how much weaker the low tones are, before any wall is involved.

### Stage 4: through a barrier (the real goal)
Try in this order: open doorway → closed door → plasterboard wall → brick → concrete.
- Laptop 5–20 cm from the barrier, pointing at it. The person sits still 50 cm–1 m on the other side.
- Run with: the person breathing (60 s), the person holding their breath (20 s), and **nobody there (60 s, the control)**.
- Use **Through wall**, and raise the Volume if needed.

**Pass:** DETECTED with the right rate when the person is there, and NOT DETECTED when nobody is.

## Reading the screen

- **Big number:** breaths per minute. **DETECTED** (teal) means it's confident.
- **Confidence bar:** it has to cross the white line to count.
- **Top graph:** the chest motion. The teal wave is breathing and the pink is the (experimental) heartbeat.
- **Rate spectrum:** a clear peak in the shaded breathing band means good.
- **"Large motion" warning:** the person moved. Wait until it clears.

## Saving a run

Press **● Record** while it's running. It saves a WAV file to `~/Music/VitalScope/` (the folder button opens it). This is outside the sonar-hackathon folder, so delete those files yourself when you're done.

## What to record for each run

| Stage | Mic / speaker | Tones, volume | Distance, barrier | Counted rate | App rate | SNR dB | Notes |
|---|---|---|---|---|---|---|---|
| | | | | | | | |
