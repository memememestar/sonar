/* Two-microphone capture for approach 2 (plain C, on miniaudio like mac/core/sc_audio.c, which is
   left unchanged). Plays the same steady tone and records two channels, A and B, into two rings.

   Two ways to get two microphones:
     * one device, two channels  (stereo USB mic, audio interface with 2 inputs, a stereo built-in
       mic if the OS exposes one): both channels share one clock, so their PHASES can be compared.
     * two separate devices      (Mac mic + iPhone via Continuity, two USB mics): each has its own
       clock, a few tens of ppm apart. Fine for per-mic detection and comparing speeds/levels; the
       phase between them drifts slowly, so don't trust it for direction finding.
   Ports to Android unchanged (miniaudio uses AAudio/OpenSL there). */
#ifndef SC_AUDIO2_H
#define SC_AUDIO2_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

int         sc_audio2_init(void);
void        sc_audio2_shutdown(void);
int         sc_audio2_capture_count(void);
const char *sc_audio2_capture_name(int i);
int         sc_audio2_capture_is_default(int i);
int         sc_audio2_playback_count(void);
const char *sc_audio2_playback_name(int i);
int         sc_audio2_playback_is_default(int i);

/* devA/devB: capture device index or -1 = system default. If devB == SC_AUDIO2_SAME, mic B is
   channel `chB` of device A (and mic A is channel `chA`); otherwise each device is captured mono.
   pb: speaker index or -1. rate 0 = device A's native rate; device B and the speaker run at the same
   nominal rate (miniaudio resamples if a device can't). */
#define SC_AUDIO2_SAME (-2)
int         sc_audio2_start(int devA, int chA, int devB, int chB, int pb, uint32_t rate);
void        sc_audio2_stop(void);
uint32_t    sc_audio2_sample_rate(void);
int         sc_audio2_shared_clock(void);      /* 1 if A and B come from one device */
int         sc_audio2_device_channels(void);   /* channels device A really has (1 = B is a copy!) */
const char *sc_audio2_last_error(void);

/* Per-microphone ring buffers (k = 0 for A, 1 for B). Frame numbers count from start. */
uint64_t    sc_audio2_frames(int k);
uint32_t    sc_audio2_ring_capacity(void);
int         sc_audio2_read(int k, uint64_t start, uint32_t n, float *out);   /* 0 ok, -1 not available */

void        sc_audio2_tone(double freq_hz, double amp);                         /* amp 0 = off */

#ifdef __cplusplus
}
#endif
#endif
