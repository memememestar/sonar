/* Approach 2: continuous-wave (CW) Doppler motion detector. Plain C11, no audio code,
   no allocation after create. Feed it microphone samples while a steady tone f0 plays.

   Pipeline (per microphone sample):
     mix   : x[n] * 2 e^{-j 2 pi f0 n / fs}        -> echo of the tone lands at 0 Hz,
                                                     a target moving at v lands at fd = 2 v f0 / c
     LPF 1 : CIC-2 (triangular) filter, decimate by D  (fs -> ~1 kHz; deep nulls at k * fs/D,
                                                     which removes the strong 2*f0 mixing image)
     LPF 2 : 101-tap Blackman windowed-sinc, decimate by 5 (~1 kHz -> ~200 Hz baseband)
     clutter: subtract a slow running mean (high-pass, default 1 Hz) -> the static wall echo
             and speaker->mic leakage (both pure DC here) are removed, motion remains
     FFT   : Hann-windowed complex FFT of the last nfft baseband samples. Negative and positive
             frequencies are different: + = moving toward the sensor, - = moving away.  */
#ifndef SC_DOPPLER_H
#define SC_DOPPLER_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double fs;          /* microphone sample rate, Hz */
    double f0;          /* transmitted tone, Hz (1000-2000 suggested) */
    double c;           /* speed of sound, m/s */
    double hp_hz;       /* clutter (DC) removal cut-off, Hz */
    int    nfft;        /* Doppler FFT length in baseband samples (power of two) */
    double min_hz;      /* ignore |fd| below this (residual clutter) */
    double max_hz;      /* ignore |fd| above this */
    double detect_db;   /* peak must exceed the noise floor by this much to call it motion */
} sc_dop_params;

typedef struct {
    double t;           /* seconds of audio processed */
    double carrier_db;  /* level of the received tone (direct + wall), dBFS. ~0 = clipping risk */
    double phase;       /* phase of the received tone, rad (drifts slowly; jumps = glitches) */
    double fd_hz;       /* Doppler frequency of the strongest moving reflector */
    double v_mps;       /* its radial speed, m/s, + = approaching */
    double peak_db;     /* its level, dBFS (in the clutter-removed baseband) */
    double peak_dbc;    /* same, relative to the carrier: how much weaker than the wall echo */
    double floor_db;    /* median noise level in the Doppler band, dBFS */
    double snr_db;      /* peak_db - floor_db */
    double band_dbc;    /* total motion energy in the band, relative to the carrier */
    int    motion;      /* 1 if snr_db >= detect_db */
} sc_dop_frame;

typedef struct sc_doppler sc_doppler;

sc_dop_params sc_doppler_defaults(double fs);
sc_doppler   *sc_doppler_create(const sc_dop_params *p);   /* NULL on bad params */
void          sc_doppler_destroy(sc_doppler *d);
void          sc_doppler_reset(sc_doppler *d);

double sc_doppler_bb_rate(const sc_doppler *d);            /* baseband sample rate, Hz */
const sc_dop_params *sc_doppler_params(const sc_doppler *d);

/* Feed n microphone samples. Returns how many new baseband samples were produced. */
int  sc_doppler_push(sc_doppler *d, const float *x, uint32_t n);
/* Analyse the last nfft baseband samples. 0 ok, -1 not enough data yet. */
int  sc_doppler_analyze(sc_doppler *d, sc_dop_frame *out);
/* Last Doppler spectrum in dBFS, nfft bins, ordered from -bb/2 to +bb/2 (bin i = (i - nfft/2) * df). */
const double *sc_doppler_spectrum(const sc_doppler *d, double *df_hz);
/* Newest raw (not clutter-removed) baseband sample, i.e. the received carrier as I + jQ. */
void sc_doppler_carrier(const sc_doppler *d, double *i, double *q);

/* Speed <-> Doppler frequency for this tone */
double sc_doppler_hz_to_mps(const sc_doppler *d, double fd);

#ifdef __cplusplus
}
#endif
#endif
