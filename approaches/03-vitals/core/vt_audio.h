/* Audio for the vitals prototype: plays a continuous multi-tone on one device and streams the mic
   from another (e.g. Mac speakers + iPhone mic over Continuity). Built on the miniaudio copy in
   mac/core, kept separate from sc_audio so the main app is untouched. Plain C. */
#ifndef VT_AUDIO_H
#define VT_AUDIO_H
#include <stdint.h>
#include "sc_vitals.h"
#ifdef __cplusplus
extern "C" {
#endif

int         vt_audio_init(void);
void        vt_audio_shutdown(void);
int         vt_audio_refresh(void);
int         vt_audio_capture_count(void);
const char *vt_audio_capture_name(int i);
int         vt_audio_capture_default(void);   /* index of the default input, or 0 */
int         vt_audio_playback_count(void);
const char *vt_audio_playback_name(int i);
int         vt_audio_playback_default(void);

/* cap/pb: device index or -1 for the default. sample_rate 0 = mic's native rate.
   amp: total peak amplitude of the tones (0..1), faded in over 0.2 s. */
int         vt_audio_start(int cap, int pb, uint32_t sample_rate, const sc_vitals_params *p, double amp);
void        vt_audio_set_amp(double amp);
void        vt_audio_stop(void);
uint32_t    vt_audio_sample_rate(void);
const char *vt_audio_last_error(void);
/* Drain up to max new mic samples (single consumer). Returns count. */
uint32_t    vt_audio_read(float *out, uint32_t max);
uint64_t    vt_audio_dropped(void);            /* samples lost because the consumer was too slow */

#ifdef __cplusplus
}
#endif
#endif
