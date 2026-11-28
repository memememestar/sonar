# SoundScope: phone microphone frequency analyzer + chirp sonar test bench

First test tool for the "acoustic SAR through walls" hackathon project.

| File | What it is |
|---|---|
| `index.html` | The phone app. One self-contained web page (no libraries, no build). Live FFT spectrum, scrolling spectrogram, raw WAV recording, tone generator, and a chirp "ping" that measures echoes by cross-correlation. |
| `../tools/analyze.py` | Offline analysis on a laptop with NumPy/SciPy/Matplotlib. Same DSP as the page: spectrum/spectrogram for mono recordings; for ping recordings: echo profile, impulse response, transfer function magnitude + phase (S21-like), and VNA-style time gating. |

## Why a web app

* Fastest path to testing: no Xcode, no Apple developer signing, no App Store. Open a URL in Safari and it runs.
* The same page runs on Android Chrome and on a laptop with a USB measurement mic, so moving to Android or a dedicated mic later needs no rewrite.
* The DSP (Hann-window FFT, matched filter) is ~100 lines of plain JS that mirrors `tools/analyze.py`, so it is easy to port to Swift/Kotlin/C if a native app is needed later.

Limits to know about:
* Safari only gives microphone access on **HTTPS** pages (or `localhost`). Opening the file directly from Files will not work.
* The iPhone runs audio at 48 kHz, so the highest frequency you can see is 24 kHz (Nyquist). The built-in mics are usable to about 20 kHz; above that the response falls off quickly and varies by model.
* The page asks Safari to turn echo cancellation, noise suppression and auto gain OFF and shows a warning if any stays on. For real measurements, a native app (AVAudioSession "measurement" mode) or an external USB-C/Lightning mic gives cleaner, calibrated data.
* While the mic is open, iOS may play sound more quietly. If pings are weak, turn the volume up, or use a wired external speaker.

## Running on an iPhone

Put the folder on any HTTPS static host and open `https://…/index.html` in Safari:

* **GitHub Pages:** (needs a public repo or a paid GitHub plan) In Settings › Pages choose "GitHub Actions" and deploy the `web/` folder (or copy `index.html` to a branch root). The URL is `https://<user>.github.io/sonar/`.
* **Netlify Drop:** go to https://app.netlify.com/drop and drag the `soundscope` folder in. You get an `https://….netlify.app` URL.
* **From a Mac on the same Wi-Fi (no hosting):** `python3 -m http.server 8000` in this folder and a tunnel that gives HTTPS (for example `cloudflared tunnel --url http://localhost:8000`), then open the printed https URL on the phone.

Tap **Start mic**, allow the microphone. Tip: Share › Add to Home Screen makes it open full screen.

### Using it
* **Spectrum:** dBFS (0 dB = full-scale sine). Tap/drag on the chart for a frequency cursor. FFT size trades time vs frequency resolution (8192 @ 48 kHz = 5.9 Hz bins, 171 ms window). Linear axis is best for looking at 15–24 kHz.
* **Record WAV:** saves raw mono 32-bit float WAV at the device rate. On iPhone it opens the share sheet → Save to Files / AirDrop.
* **Ping:** plays a linear chirp f0→f1 and records at the same time, then cross-correlates. 0 m = direct speaker→mic path; peaks to the right are reflections, plotted at one-way distance. Range resolution ≈ c/(2·bandwidth), e.g. 2–20 kHz → ~1 cm theoretical (in practice much worse because of speaker/mic response and room clutter).
* **Save last ping:** stereo WAV, left = mic, right = reference chirp aligned to the sample. Feed it to `tools/analyze.py`.

## Offline analysis

```bash
pip install numpy scipy matplotlib
python ../tools/analyze.py --demo demo.wav        # synthetic ping, echoes at 1.2 m and 3.0 m
python ../tools/analyze.py ../examples/demo_ping.wav        # echo profile + transfer function
python ../tools/analyze.py ping-....wav --gate 0.8 1.6   # keep only reflections 0.8–1.6 m away (VNA time gate)
python ../tools/analyze.py soundscope-....wav            # spectrogram + spectrum of a plain recording
```

## Physics note for the wall problem

Sound crossing a wall loses a lot of energy. The "mass law" gives transmission loss TL ≈ 20·log10(m·f) − 47 dB (m = wall mass per m², kg; f = Hz). For 12 mm drywall (~10 kg/m²) at 10 kHz that is ~53 dB each way; for brick or concrete far more. Loss grows ~6 dB per octave, so **higher frequencies give better resolution but penetrate worse**. Expect to need lower bands (hundreds of Hz to a few kHz), long chirps (more energy, better SNR after matched filtering), averaging of many pings, and a speaker pressed to the wall. That trade-off is the core design question to test with this tool.

## Free tools for simulating and visualizing sound

**Simulating wave propagation**
* **k-Wave** (MATLAB, free) and **k-wave-python**: time-domain acoustic wave simulation in 2D/3D with layered and heterogeneous media. Good for modelling a wall (air / drywall / air), reflections and transmission, and generating synthetic data for backprojection.
* **Pyroomacoustics** (Python): room simulation with image-source and ray tracing, microphone arrays, beamforming, direction of arrival. Fast way to simulate a moving speaker/mic (synthetic aperture) in a room and test your SAR reconstruction.
* **Falstad Ripple Tank** (in the browser, falstad.com/ripple): draw walls, sources and slits and watch 2D waves reflect and diffract live. Best tool for intuition and for slides.
* **PhET "Sound Waves" / "Wave Interference"** (in the browser): simple teaching simulations.
* **I-Simpa** (open source, Windows/Linux): ray/energy based room acoustics.
* **Elmer FEM** / **FreeFEM** / **openCFS** (open source FEM): frequency-domain Helmholtz simulations if you need accurate wall vibration / transmission physics.

**Measuring and visualizing**
* **REW (Room EQ Wizard)**, free, Mac/Win/Linux: sine-sweep measurement, impulse response, waterfall, phase. This is essentially the "acoustic VNA" from the challenge, ready made, to cross-check your own results.
* **Audacity**: record, generate chirps (Generate › Chirp), spectrogram view, Plot Spectrum.
* **Sonic Visualiser**: detailed spectrogram and spectrum analysis of recordings, with plugins.
* **Friture**: real-time spectrum, spectrogram and octave analyzer on a laptop.
* **Python**: `numpy`, `scipy.signal`, `librosa` (spectrograms, features), `sounddevice` / `pyaudio` (record and play simultaneously from a laptop with an external mic and speaker).
