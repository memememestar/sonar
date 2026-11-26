# How it works

This page explains the ideas behind SoundScope, from "what is a frequency" up to "how do we get a distance from an echo". No prior signal-processing background is assumed.

## 1. Sound as numbers

A microphone measures air pressure many times per second. Each measurement is a **sample**. At a **sample rate** of 48 kHz we get 48,000 numbers per second, each between −1 and +1 (full scale).

The highest frequency a stream of samples can represent is **half the sample rate**, called the **Nyquist frequency**. At 48 kHz that is 24 kHz, and at 44.1 kHz it is 22.05 kHz. Anything we want to measure has to stay below it.

| Range | Name | Notes |
|---|---|---|
| 20 Hz – 16 kHz | audible | everyone hears it |
| 16 – 20 kHz | upper audible | young people hear it, many adults don't |
| 17 – 24 kHz | near-ultrasonic | mostly inaudible, but normal speakers and mics still work |
| > 24 kHz | ultrasonic | needs special hardware and higher sample rates |

## 2. Spectrum: which frequencies are present (FFT)

Any sound can be written as a sum of sine waves at different frequencies. The **Fast Fourier Transform (FFT)** takes a block of N samples and tells us how strong each of those sine waves is.

How SoundScope computes the spectrum (`sc_spectrum_process` in `mac/core/sc_dsp.c`):

1. Take the newest **N samples** (N = FFT size, e.g. 8192).
2. Multiply them by a **Hann window**, a smooth bump that is zero at both ends. Without it, the abrupt cut at the block edges would smear energy into false frequencies ("spectral leakage").
3. Run the FFT. You get N/2 frequency **bins**, each **Δf = sample rate / N** wide. For example, 48000 / 8192 ≈ 5.9 Hz.
4. Convert magnitude to **dBFS**: 20·log10(amplitude), scaled so that a full-scale sine reads 0 dB.
5. Optionally average with previous frames (**smoothing**) and keep the maximum (**peak hold**).

**Trade-off:** a bigger N gives finer frequency detail but covers a longer time (8192 samples ≈ 171 ms), so the display reacts more slowly.

**Decibels:** every −20 dB is 10× smaller in amplitude. −60 dBFS is 1000× quieter than full scale.

## 3. Spectrogram: the spectrum over time

Each new spectrum is drawn as one column of colours and the picture scrolls. Height is frequency, colour is level. A tone is a horizontal line, a click is a vertical stripe, and a chirp is a diagonal stroke.

## 4. Sonar: measuring distance with a chirp

### Why a chirp and not a click?

A single click would give sharp timing but carries very little energy, so echoes get lost in noise. A long steady beep has lots of energy but no sharp timing. A **chirp**, a tone that sweeps from **f0** to **f1** over a time **T**, gives both. It carries a lot of energy (long T), and after processing it collapses into a sharp spike (wide bandwidth). This is called **pulse compression**. Radar uses the same trick.

### The matched filter (cross-correlation)

We know exactly what we played, so we can search the recording for it:

1. Slide the transmitted chirp along the recording.
2. At each delay, multiply the two and sum. This is the **cross-correlation**. It's computed fast with FFTs: `IFFT( FFT(rx) · conj(FFT(tx)) )`.
3. Take the **envelope** (magnitude of the analytic signal), so we get smooth peaks instead of oscillations.

Wherever a copy of the chirp arrives, the result has a **sharp peak**. That includes the direct sound from speaker to mic and every reflection off a wall or object. This works even when echoes are quieter than the background noise, because the processing gain grows with the chirp's time-bandwidth product T·B.

Code: `sc_matched_filter` in `mac/core/sc_dsp.c`; `matched_filter` in `tools/analyze.py`; the same steps in JavaScript in `web/index.html`.

### From delay to distance

- The **strongest early peak** is the direct path from speaker to mic. We call it **0 m** and measure everything relative to it. That automatically cancels unknown delays: audio buffers, Bluetooth, and Continuity latency (often 50–200 ms).
- A later peak at extra delay **Δt** came from something that made the sound travel further. Since it goes there and back:

  **d = c · Δt / 2**, with **c ≈ 343 m/s** in air at 20 °C.

  For example, Δt = 7 ms gives d = 343 × 0.007 / 2 ≈ 1.2 m.
- Peaks at least **10 dB above the noise floor** are labelled as echoes (`sc_find_echoes`).

### Resolution and sensitivity

| What | Set by | Formula / rule |
|---|---|---|
| **Range resolution** (how close two reflectors can be and still be separated) | bandwidth B = f1 − f0 | ≈ c / (2B). 2–20 kHz → ~1 cm; 17–22 kHz → ~3.4 cm (theory; real rooms are worse) |
| **Sensitivity** (how weak an echo we can see) | chirp energy: length T, volume | processing gain ≈ 10·log10(T·B) dB; also averaging N pings gains 10·log10(N) dB |
| **Maximum range** | how long we listen | listen time ≥ T + 2·range / c (+ latency margin) |

### The transfer function (offline)

`tools/analyze.py` also computes **H(f) = RX(f) / TX(f)**, the transfer function, like the S21 measurement of a vector network analyzer (VNA). Its magnitude shows how much each frequency is attenuated. Its phase slope encodes delay. **Time gating** (`--gate 0.8 1.6`) keeps only reflections from a chosen distance window and recomputes H(f) for just that slice. That's how to isolate "what came back from the wall" from everything else.

## 5. Why walls are hard (the physics)

Sound loses energy each time it crosses a wall. The **mass law** estimates the transmission loss:

  **TL ≈ 20·log10(m · f) − 47 dB** (m = wall mass per m² in kg, f in Hz)

For 12 mm drywall (~10 kg/m²) at 10 kHz, that's about 53 dB **each way**, so over 100 dB for a round trip. Loss grows about 6 dB per octave, so:

- **Higher frequency** → finer resolution, but much worse penetration.
- **Lower frequency** → better penetration, but coarser resolution and wider beams.

Ways to fight it:
- Lower bands (hundreds of Hz to a few kHz).
- Long chirps and averaging many pings to raise SNR.
- A speaker pressed against the wall (structure-borne sound couples far better than airborne).
- Moving the sensor and combining pings coherently (**synthetic aperture**) to gain both SNR and angular resolution. That is the "SAR" goal.

Every change in material (air → drywall → air → stud) reflects some energy, so a wall shows up as one or more peaks. Anything behind it shows up as later and much weaker peaks.

## 6. The iPhone microphone

The Mac app can use an iPhone as its mic over **Continuity**. Things to check before trusting it:

- **Sample rate**: if it is below 44.1 kHz, nothing above about 20 kHz is possible.
- **Voice processing**: call-style noise suppression may remove steady tones and quiet sounds. Compare an 18 kHz tone on the iPhone mic with the Mac's built-in mic.
- **Latency**: 50–200 ms. The ping handles this by measuring relative to the direct path.

## Open questions

These are the experiments the team should answer next:

1. Does the iPhone mic over Continuity pass 17–22 kHz cleanly, or is it filtered?
2. What is the real-world range resolution in a room versus the c/(2B) theory?
3. Through 12 mm drywall, which band (0.3–6 kHz, 2–20 kHz, 17–22 kHz) gives a detectable echo from an object behind it?
4. How much does averaging N pings help in practice?
5. Can we record pings at known sensor positions and combine them (backprojection) into an image?

## Further reading and tools

- **REW (Room EQ Wizard)**: free sweep-based acoustic measurement, impulse response and phase. Good for cross-checking our results.
- **Audacity** and **Sonic Visualiser**: recording and spectrogram inspection.
- **Pyroomacoustics** (Python): simulate rooms, mic arrays and moving sensors for testing SAR reconstruction.
- **k-Wave / k-wave-python**: full wave simulation through layered media such as walls.
- **Falstad Ripple Tank** (browser): build intuition for reflection and diffraction.

More are listed in [`web/README.md`](../web/README.md#free-tools-for-simulating-and-visualizing-sound).
