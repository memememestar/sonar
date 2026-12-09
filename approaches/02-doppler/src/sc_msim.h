/* Synthetic multi-phone, multi-speaker scene (no hardware): each speaker plays its own tone, each
   "phone" records on its own clock (ppm error, own sample rate, own start time). A person walks a
   path of waypoints behind the wall. Two claps at known times give the phones something to sync on. */
#ifndef SC_MSIM_H
#define SC_MSIM_H
#include <stdint.h>
#include "sc_multi.h"
#ifdef __cplusplus
extern "C" {
#endif

#define SC_MSIM_MAX 8

typedef struct { sc_pt pos; double f0, ppm; } sc_msim_spk;
typedef struct { sc_pt pos; double fs, ppm, start_s; } sc_msim_mic;   /* fs: the phone's nominal rate */
typedef struct { sc_pt pos; double t; } sc_msim_wp;

typedef struct {
    double c, seconds;               /* seconds: true time span covered by the scene */
    int nspk, nmic, nwp;
    sc_msim_spk spk[SC_MSIM_MAX];
    sc_msim_mic mic[SC_MSIM_MAX];
    sc_msim_wp  wp[16];              /* person's path: position at time t, linear in between */
    double static_amp;               /* direct + wall echo per speaker, at each mic */
    double target_dbc;               /* person's echo relative to static_amp */
    double noise_dbfs;
    double clap_t[2]; sc_pt clap_pos; double clap_amp;
    unsigned seed;
} sc_msim_params;

/* 2 speakers (1500 / 1800 Hz), 3 phones (48 k, 44.1 k, 48 k; -40, +60, +25 ppm; started at
   0, 0.7, 1.3 s), 30 s, a walk along the wall, then away from it, then diagonally back. */
sc_msim_params sc_msim_defaults(void);
sc_pt sc_msim_pos(const sc_msim_params *p, double t);
sc_pt sc_msim_vel(const sc_msim_params *p, double t);
/* Recording of phone m (mono, malloc'd), in its own samples; *n = length. */
float *sc_msim_record(const sc_msim_params *p, int m, uint32_t *n);

#ifdef __cplusplus
}
#endif
#endif
