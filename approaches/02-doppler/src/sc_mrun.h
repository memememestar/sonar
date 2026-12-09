/* Offline multi-phone Doppler pipeline: sync the recordings (claps, clock drift), run one CW Doppler
   detector per (speaker tone, phone) pair, vote, and solve for the walker's velocity and position. */
#ifndef SC_MRUN_H
#define SC_MRUN_H
#include <stdint.h>
#include "sc_multi.h"
#ifdef __cplusplus
extern "C" {
#endif

#define SC_MRUN_MAX 8

typedef struct {
    int nspk, nmic;
    sc_pt spk[SC_MRUN_MAX]; double f0[SC_MRUN_MAX];
    sc_pt mic[SC_MRUN_MAX];
    const float *x[SC_MRUN_MAX]; uint32_t n[SC_MRUN_MAX]; double fs[SC_MRUN_MAX];   /* phone recordings */
    int has_area; sc_vel_area area;
    double hop;          /* s between updates (0.1) */
    double detect_db;    /* per-pair motion threshold (15) */
    int min_votes;       /* pairs that must agree for MOTION (0 = half of them, at least 2) */
    double track_s;      /* solve over this many seconds of readings at once, straight-line walk (1.0) */
} sc_mrun_in;

typedef struct {
    int    nclaps[SC_MRUN_MAX];
    double clap_s[SC_MRUN_MAX][2];    /* first / last clap, in each phone's own seconds */
    double offset_s[SC_MRUN_MAX];     /* phone started this long after phone 1 (from claps) */
    double ppm_clap[SC_MRUN_MAX];     /* clock vs phone 1 from the two claps (NAN if only one clap) */
    double ppm_tone[SC_MRUN_MAX];     /* clock vs phone 1 from the tone frequencies (NAN if no tone) */
    int    drift_from;                /* 2 = two claps, 1 = tones, 3 = tones (claps disagreed), 0 = none */
    double t_start, t_end;            /* analysed span, phone-1 seconds */
} sc_mrun_sync;

#define SC_MRUN_PAIRS (SC_MRUN_MAX * SC_MRUN_MAX)
typedef struct {
    double t;                         /* centre of the analysis window, phone-1 seconds */
    int    npairs, votes, motion;
    double v_pair[SC_MRUN_PAIRS], snr[SC_MRUN_PAIRS], carrier_db[SC_MRUN_PAIRS];
    int    moving[SC_MRUN_PAIRS];     /* pair index = spk * nmic + mic */
    int    fix_ok;
    sc_vel_fix fix;
} sc_mrun_frame;

typedef void (*sc_mrun_cb)(const sc_mrun_frame *f, void *user);

/* cb == NULL: only sync (fill *sync) and return. 0 ok, -1 bad input (message in err), -2 no clap found in some phone. */
int sc_mrun(const sc_mrun_in *in, sc_mrun_sync *sync, sc_mrun_cb cb, void *user, char *err, int errlen);

#ifdef __cplusplus
}
#endif
#endif
