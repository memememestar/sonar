/* Chirp ping ("acoustic VNA" first step): play a linear chirp, capture the response,
   matched-filter it, and report echoes as one-way distance beyond the direct path. Plain C. */
#ifndef SC_PING_H
#define SC_PING_H
#include <stdint.h>
#include "sc_dsp.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double f0, f1;        /* Hz */
    double length_s;      /* chirp length */
    double range_m;       /* how far to listen for echoes (one way) */
    double latency_pad_s; /* extra capture for device latency (Continuity mic can add 100+ ms) */
    double c;             /* speed of sound, m/s */
} sc_ping_params;

#define SC_PING_MAX_ECHOES 5

typedef struct {
    /* job */
    sc_ping_params p;
    uint32_t sample_rate;
    float   *chirp; uint32_t nchirp;
    uint64_t start_frame, end_frame;
    uint32_t pre;           /* samples captured before the chirp was queued */
    /* result (valid after sc_ping_finish) */
    float   *rx, *ref;      /* mic and aligned reference, n samples each */
    double  *env;           /* matched filter envelope, n samples */
    uint32_t n;
    uint32_t jd;            /* index of direct-path peak in env */
    double   direct_ms;     /* time from queueing to direct arrival (system latency + path) */
    double   resolution_cm; /* c / (2 * bandwidth) */
    double   snr_db;        /* direct peak vs median of env */
    sc_echo  echoes[SC_PING_MAX_ECHOES];
    int      necho;
} sc_ping;

sc_ping_params sc_ping_defaults(void);
/* Queue the chirp on the running audio device. 0 ok, -1 busy / not running. */
int  sc_ping_begin(sc_ping *job, const sc_ping_params *p);
/* 1 when all needed frames have been captured */
int  sc_ping_ready(const sc_ping *job);
/* Run the analysis. 0 ok. */
int  sc_ping_finish(sc_ping *job);
/* Analysis only, on already captured data (used by tests and offline tools).
   rx: mic samples, chirp placed at index pre in the reference. */
int  sc_ping_analyze(sc_ping *job, const float *rx, uint32_t n, uint32_t pre);
void sc_ping_free(sc_ping *job);

#ifdef __cplusplus
}
#endif
#endif
