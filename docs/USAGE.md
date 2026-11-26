# Usage guide (Mac app)

The app has a built-in guide too: press **Help** (or F1), click any **?** next to a panel, or hover over a control for a tooltip. The web app has the same panels with the same meaning.

## Top bar

| Control | What it does |
|---|---|
| **Mic** | Input device to analyse. The iPhone shows up as "…iPhone Microphone". Locked while running. |
| **Speaker** | Output for the ping chirp and the test tone. |
| **Refresh** | Re-scan audio devices. |
| **Start / Stop** | Start or stop listening. Everything else needs this running. |
| **● Record WAV** | Record the raw mic signal (32-bit float WAV) to `~/Music/SoundScope/`. |
| **Freeze / Resume** | Freeze the plots for inspection. Audio keeps being captured. |
| **Open folder** | Open `~/Music/SoundScope/` in Finder. |
| **Help** | Open the in-app guide. |

The **status line** below shows the device, the real sample rate, and any warnings.

## Spectrum panel (top)

How loud each frequency is right now, in dBFS. Hover for a frequency/level cursor. The strongest peak is shown at the top right.

| Control | Meaning | Suggested |
|---|---|---|
| **FFT** | Samples per analysis. Bigger = finer Δf, slower reaction. | 8192 general; 32768 to separate close tones |
| **Axis** | Log (like a piano) or Linear (equal Hz). | Linear for 15–24 kHz work |
| **Floor** | Lowest dB drawn. | −140 |
| **Smooth** | Averaging between frames. | 0.6; 0 for transients |
| **Peak hold** | Keep the maximum per frequency. Toggle to reset. | on when catching short sounds |

The bottom-right readout shows sample rate, Δf, and window length.

## Spectrogram panel (middle)

The spectrum over time: horizontal = time, vertical = frequency (0 to Nyquist), colour = level. Use it to spot background noise lines, dropouts in the iPhone link, and to see your chirp as a diagonal stroke.

## Ping panel (bottom)

| Control | Meaning |
|---|---|
| **f0 / f1 Hz** | Chirp start and end frequency. f0 is also the test-tone frequency. |
| **ms** | Chirp length. Longer = more energy = weaker echoes visible. |
| **range m** | How far beyond the direct path to look (one-way). |
| **Preset** | Audible 2–20 kHz (best resolution), Near-ultrasonic 17–22 kHz (quiet), Low 0.3–6 kHz (penetrates better). |
| **Ping** | One measurement. |
| **Auto ping** | Repeat continuously so you can watch peaks move. |
| **Tone at f0** | Steady sine on the speaker, to test whether the mic hears a frequency. Turn it off before pinging. |
| **Save last ping** | Stereo WAV (L = mic, R = reference chirp) for `tools/analyze.py`. |

**Reading the echo plot:** 0 m is the direct speaker → mic sound. Peaks to the right are reflections at distance d = c·Δt/2. Labelled peaks are at least 10 dB above the noise. The readout at the top right gives the direct-path delay (latency) and the echo list.

## First experiments (do these in order)

1. **Mic check.** Start, press **Tone at f0** with f0 = 1000 Hz. You should see a spike at 1 kHz. Step f0 to 10, 15, 18, 20, 22 kHz and note the level at each. Do it for the Mac mic and the iPhone mic. This tells us the usable band.
2. **Direct path.** Speaker and mic 30 cm apart in open space, preset Audible, Ping. You should get one clean peak at 0 m. Note the "direct … ms" latency.
3. **Known reflector.** Put a hard flat object (a book, a board) at 0.5 m, then 1.0 m, behind the mic. Ping each time. Does the echo appear at the right distance? This measures real accuracy.
4. **Resolution.** Two reflectors at slightly different distances: how close can they get before the peaks merge? Compare 2–20 kHz with 17–22 kHz.
5. **Wall.** Speaker and mic facing a drywall. Ping, save. Put a reflector behind the wall (or move one), ping and save again. Compare both in `tools/analyze.py`, using `--gate` around the expected distance. Try all three presets.

Save each ping and note the setup (distances, devices, preset) so results can be compared. See [CONTRIBUTING](../CONTRIBUTING.md#recording-experiments).
