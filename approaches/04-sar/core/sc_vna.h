/* Acoustic VNA: turn one chirp capture (mic + aligned reference) into a transfer function
   S21(f) = RX(f) / TX(f) over the sweep band, align it on the direct speaker->mic arrival,
   and turn it into a complex range profile (pulse compression). Plain C11, no audio code. */
#ifndef SC_VNA_H
#define SC_VNA_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double  sample_rate, f0, f1;
    int     nfft;           /* FFT size the capture was analysed with */
    int     k0, nb;         /* H is stored for FFT bins k0 .. k0+nb-1 */
    double  df;             /* bin spacing, Hz */
    double *hr, *hi;        /* S21 (real, imag) per bin */
    double  direct_s;       /* delay removed by sc_vna_align (latency + direct path), s */
    double  direct_amp;     /* |h| of the direct arrival (1.0 = speaker->mic gain of 0 dB) */
    double  snr_db;         /* direct arrival vs median of |h| */
} sc_vna;

/* Complex baseband impulse response h(t) = sum_f W(f) H(f) exp(j 2 pi (f - fc) t),
   normalised so a unit reflector at delay t gives |h(t)| = 1.
   Multiply by exp(j 2 pi fc t) to get the passband phase back. */
typedef struct {
    double  t0, dt, fc;
    int     n;
    double *re, *im;
} sc_profile;

/* Analyse one capture. rx, ref: n samples each, ref = transmitted chirp placed where it was sent.
   Band [f0, f1] Hz. Returns 0 on success. */
int  sc_vna_measure(sc_vna *v, const float *rx, const float *ref, uint32_t n,
                    double sample_rate, double f0, double f1);
void sc_vna_free(sc_vna *v);
int  sc_vna_copy(sc_vna *dst, const sc_vna *src);

/* Multiply H by exp(+j 2 pi f tau): moves every arrival tau seconds earlier. */
void sc_vna_advance(sc_vna *v, double tau);

/* Find the direct (first strong) arrival and move it to t = 0. The first local maximum of |h|
   within rel_db (e.g. -10) of the strongest one counts as direct. Sets direct_s, direct_amp, snr_db. */
int  sc_vna_align(sc_vna *v, double rel_db);

/* Hann-windowed passband value of the impulse response at time t (direct evaluation). */
int  sc_vna_value_at(const sc_vna *v, double t, double *re, double *im);
/* Divide H by the complex value of the direct arrival (call after sc_vna_align), so every capture
   has direct path = 1 at phase 0. Removes volume and constant phase changes between pings. */
int  sc_vna_normalize(sc_vna *v);

/* acc += w * v (bins must match). acc must have been created by sc_vna_copy or measure. */
int  sc_vna_accumulate(sc_vna *acc, const sc_vna *v, double w);

/* Range profile over t in [t0, t1] s, upsampled at least `upsample` times over 1/bandwidth.
   window: 0 = rectangular, 1 = Hann (lower sidelobes, wider main lobe). */
int  sc_vna_profile(const sc_vna *v, double t0, double t1, int upsample, int window, sc_profile *p);
void sc_profile_free(sc_profile *p);
/* Linear interpolation of the complex profile at time t (0 outside). */
void sc_profile_at(const sc_profile *p, double t, double *re, double *im);

#ifdef __cplusplus
}
#endif
#endif
