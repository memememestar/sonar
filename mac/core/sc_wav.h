/* Streaming WAV writer/reader, 32-bit float (WAVE_FORMAT_IEEE_FLOAT). Plain C99. */
#ifndef SC_WAV_H
#define SC_WAV_H
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { FILE *fp; uint32_t channels, sample_rate; uint64_t frames; } sc_wav;

int  sc_wav_open(sc_wav *w, const char *path, uint32_t sample_rate, uint32_t channels);
/* interleaved frames */
int  sc_wav_write(sc_wav *w, const float *interleaved, uint32_t frames);
int  sc_wav_close(sc_wav *w);   /* patches header sizes */

/* Read a whole float32 or int16 WAV into malloc'd interleaved floats. Returns 0 on success. */
int  sc_wav_read(const char *path, float **data, uint64_t *frames, uint32_t *channels, uint32_t *sample_rate);

#ifdef __cplusplus
}
#endif
#endif
