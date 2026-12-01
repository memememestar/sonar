# Through-wall approaches

Each approach lives in its own folder and is built and tested on its own first. Once each one has been tried in a real room, we compare them and combine the ones that work.

| # | Approach | Band | Detects | Folder |
|---|---|---|---|---|
| 1 | Room resonance / acoustic volume | 40–100 Hz | someone entered or left (no location) | [`01-resonance/`](01-resonance/) |
| 2 | Continuous-wave Doppler | 1–2 kHz | movement | *(planned)* |
| 3 | Micro-motion / vital signs (phase tracking) | CW | a still, breathing person | *(planned)* |
| 4 | Acoustic imaging: chirp VNA + SAR backprojection | wideband | an image of what's behind the wall | *(planned; the chirp part is the `mac/` app's Ping)* |

Shared code (FFT, WAV, audio) stays in [`mac/core`](../mac/core). An approach may link it but should not change it without saying so in its PR.
