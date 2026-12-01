/* Audio I/O for the resonance probe: loops one period of the probe signal on the speaker without
   gaps (so the excitation stays exactly periodic) and captures the mic into a ring buffer.
   Built on miniaudio, like mac/core/sc_audio.c, but kept separate so this approach can be
   tested on its own. Plain C. */
#ifndef RES_AUDIO_H
#define RES_AUDIO_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

int         res_audio_init(void);
void        res_audio_shutdown(void);
int         res_audio_capture_count(void);
const char *res_audio_capture_name(int i);
int         res_audio_capture_is_default(int i);
int         res_audio_playback_count(void);
const char *res_audio_playback_name(int i);
int         res_audio_playback_is_default(int i);
/* Find a device whose name contains `needle` (case-insensitive). -1 if none. */
int         res_audio_find_capture(const char *needle);
int         res_audio_find_playback(const char *needle);

/* cap/pb: device index or -1 for the system default. sample_rate 0 = mic's native rate. */
int         res_audio_start(int cap, int pb, uint32_t sample_rate);
void        res_audio_stop(void);
uint32_t    res_audio_sample_rate(void);
const char *res_audio_last_error(void);

/* Loop x (n samples, copied) on the speaker until res_audio_loop(NULL, 0). */
int         res_audio_loop(const float *x, uint32_t n);
uint64_t    res_audio_frames(void);                          /* mic frames captured so far */
int         res_audio_read(uint64_t start, uint32_t n, float *out);  /* 0 ok, -1 not available */

#ifdef __cplusplus
}
#endif
#endif
