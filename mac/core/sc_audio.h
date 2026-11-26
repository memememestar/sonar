/* SoundScope audio I/O: device list, mono capture into a ring buffer, playback of a
   test signal (chirp buffer or sine tone). Built on miniaudio (CoreAudio on macOS,
   WASAPI on Windows, ALSA/Pulse on Linux, AAudio/OpenSL on Android). Plain C. */
#ifndef SC_AUDIO_H
#define SC_AUDIO_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define SC_NO_FRAME UINT64_MAX

int         sc_audio_init(void);
void        sc_audio_shutdown(void);
int         sc_audio_refresh_devices(void);
int         sc_audio_capture_count(void);
const char *sc_audio_capture_name(int i);
int         sc_audio_capture_is_default(int i);
int         sc_audio_playback_count(void);
const char *sc_audio_playback_name(int i);
int         sc_audio_playback_is_default(int i);

/* cap/pb: device index, or -1 for the system default. sample_rate 0 = capture device's native rate
   (recommended, so nothing is resampled). Playback runs at the same rate. */
int         sc_audio_start(int cap, int pb, uint32_t sample_rate);
void        sc_audio_stop(void);
int         sc_audio_running(void);
uint32_t    sc_audio_sample_rate(void);
const char *sc_audio_last_error(void);

/* Capture ring buffer. Frame numbers are absolute since start. */
uint64_t    sc_audio_frames(void);                                  /* frames captured so far */
uint32_t    sc_audio_ring_capacity(void);
int         sc_audio_read(uint64_t start, uint32_t n, float *out);  /* 0 ok, -1 not available */

/* Playback. Copies x; returns the capture frame count at the moment it was queued
   (for aligning the recording window), or SC_NO_FRAME if something is still playing. */
uint64_t    sc_audio_play(const float *x, uint32_t n);
int         sc_audio_play_busy(void);
void        sc_audio_tone(double freq_hz, double amp);              /* amp 0 = off */

#ifdef __cplusplus
}
#endif
#endif
