# Phone mics over Wi-Fi

Friends' phones stream their microphones to your computer through a web page. Nothing to install
on the phones (Android or iPhone). The computer saves one synced WAV per phone plus a `scene.txt`,
ready for `dopmulti` ([../README-multi.md](../README-multi.md)).

Needs only Python 3 and `openssl` (both already on a Mac).

## Run

1. Phones and computer on the **same Wi-Fi**.
2. On the computer:

   ```bash
   cd approaches/02-doppler/phones
   python3 server.py --speaker "JBL1 0.5 -0.3 1500" --speaker "JBL2 3.5 -0.3 1800" --area "-0.5 0.3 5 5"
   ```

   It prints an address like `https://192.168.1.23:8443`. (`--speaker` = name, x, y, tone; the same
   lines as in `scene.txt`. You can also fix them in `scene.txt` afterwards.)
3. Start the tones on the speakers (`../build/dopmulti --tone jbl1.wav --f0 1500`, and 1800 for the other).
4. Each friend opens the address on their phone. The first time the browser warns about the
   certificate: tap **Advanced → Proceed** (it's your own computer's self-made certificate).
   Type a name and the phone's position (metres, `x` along the wall, `y` negative on our side),
   tap **Start**, allow the microphone, put the phone down.
5. Check the **tone meters** on each phone: both tones should be clearly visible (roughly −60 dB or
   louder) and steady. The computer's terminal shows every phone's seconds, level and tone levels.
6. **Clap once** when everyone is streaming. Do the experiment. **Clap again**, then press **Stop**
   on the phones and **Ctrl-C** on the computer.
7. `../build/dopmulti recordings/<time>/scene.txt` (the server prints the exact command).

## How sync works

Each phone counts its own samples and sends them in 0.1 s chunks with that counter. The server
writes every chunk at its exact position, so Wi-Fi delay, stutter and retries change nothing (a
chunk that never arrives becomes silence, at the right place). `dopmulti` then lines the phones up
on the first clap and corrects each phone's clock from the tone frequency (and the second clap).

## If something doesn't work

* **"Could not start" / no microphone prompt:** the page must be `https://`. If a phone refuses the
  self-signed certificate, run the server with `--http`, and on that Android phone open
  `chrome://flags/#unsafely-treat-insecure-origin-as-secure`, add `http://<computer-ip>:8443`, Enable, Relaunch.
* **Tone meter jumps around or fades:** the phone still applies voice processing. The page asks the
  browser to turn off echo cancellation, noise suppression and auto gain, and warns if it refused.
  Try Chrome instead of the maker's browser, or another phone.
* **"STALLED" in the terminal:** that phone's screen turned off or the page went to the background.
  Keep it open; the page asks to keep the screen awake.
* Allow incoming connections for Python if the Mac firewall asks.

## Tested

In a headless Chromium with simulated microphones (two of the synthetic phone recordings from
`dopmulti --sim` fed in as fake mics), over HTTPS with the self-signed certificate: both streams
arrived complete, `scene.txt` was written, and `dopmulti` found the claps, measured the clock error
from the tones and tracked the walk. Not yet tried on real phones.

This step only records. Live processing while streaming is the next step.
