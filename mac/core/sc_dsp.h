/* SoundScope DSP core: plain C99, no dependencies. Portable to iOS/Android/embedded. */
#ifndef SC_DSP_H
#define SC_DSP_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ---- radix-2 complex FFT, in place ---- */
typedef struct sc_fft sc_fft;
sc_fft *sc_fft_create(int n);              /* n must be a power of two */
void    sc_fft_destroy(sc_fft *f);
int     sc_fft_size(const sc_fft *f);
void    sc_fft_run(const sc_fft *f, double *re, double *im, int inverse); /* inverse scales by 1/n */

/* ---- live spectrum: Hann window, dBFS (0 dB = full-scale sine) ---- */
typedef struct {
    int      n;          /* FFT size */
    int      bins;       /* n/2 + 1 */
    double   sample_rate;
    sc_fft  *fft;
    double  *win, wsum;
    double  *re, *im;
    double  *cur_db;     /* this frame, dB */
    double  *avg_pow;    /* exponentially averaged power */
    double  *avg_db;     /* avg_pow in dB */
    double  *hold_db;    /* peak hold of avg_db */
    int      primed;
} sc_spectrum;

sc_spectrum *sc_spectrum_create(int n, double sample_rate);
void         sc_spectrum_destroy(sc_spectrum *s);
/* x: n newest samples. smooth in [0,1): 0 = no averaging */
void         sc_spectrum_process(sc_spectrum *s, const float *x, double smooth);
void         sc_spectrum_reset_hold(sc_spectrum *s);
/* strongest component above fmin, with parabolic interpolation */
void         sc_spectrum_peak(const sc_spectrum *s, double fmin, double *freq_hz, double *level_db);

/* ---- chirp ping ---- */
/* Linear chirp f0->f1 of length T seconds, amplitude amp, 2 ms raised-cosine fades.
   Returns malloc'd buffer (caller frees), length in *n. */
float *sc_chirp(double sample_rate, double f0, double f1, double T, double amp, uint32_t *n);

/* Matched filter: env[j] = |analytic(xcorr(rx, tx))[j]| / energy(tx), j = 0..nrx-1 is the lag of
   rx relative to tx. env must hold nrx doubles. Returns 0 on success. */
int sc_matched_filter(const float *rx, uint32_t nrx, const float *tx, uint32_t ntx, double *env);

/* Find up to max_peaks local maxima of env beyond the direct path (index jd = global max).
   Returns count; positions as one-way metres beyond the direct path, levels in dB re direct. */
typedef struct { double metres, db; } sc_echo;
int sc_find_echoes(const double *env, uint32_t n, uint32_t jd, double sample_rate, double c,
                   double min_m, double max_m, double min_sep_m, double min_db,
                   sc_echo *out, int max_peaks);

#ifdef __cplusplus
}
#endif
#endif
