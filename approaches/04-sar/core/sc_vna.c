#include "sc_vna.h"
#include "sc_dsp.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

int sc_vna_value_at(const sc_vna *v, double t, double *re, double *im);

void sc_vna_free(sc_vna *v)
{
    free(v->hr); free(v->hi);
    memset(v, 0, sizeof *v);
}

void sc_profile_free(sc_profile *p)
{
    free(p->re); free(p->im);
    memset(p, 0, sizeof *p);
}

int sc_vna_copy(sc_vna *d, const sc_vna *s)
{
    sc_vna t = *s;
    t.hr = malloc(sizeof(double) * s->nb);
    t.hi = malloc(sizeof(double) * s->nb);
    if (!t.hr || !t.hi) { free(t.hr); free(t.hi); return -1; }
    memcpy(t.hr, s->hr, sizeof(double) * s->nb);
    memcpy(t.hi, s->hi, sizeof(double) * s->nb);
    *d = t;
    return 0;
}

int sc_vna_measure(sc_vna *v, const float *rx, const float *ref, uint32_t n,
                   double sr, double f0, double f1)
{
    memset(v, 0, sizeof *v);
    if (n < 16 || sr <= 0) return -1;
    if (f0 > f1) { double t = f0; f0 = f1; f1 = t; }
    if (f1 > sr / 2) f1 = sr / 2;
    int N = 1;
    while ((uint32_t)N < n) N <<= 1;
    sc_fft *f = sc_fft_create(N);
    double *ar = calloc(N, sizeof(double)), *ai = calloc(N, sizeof(double));
    double *br = calloc(N, sizeof(double)), *bi = calloc(N, sizeof(double));
    if (!f || !ar || !ai || !br || !bi) goto fail;
    for (uint32_t i = 0; i < n; i++) { ar[i] = rx[i]; br[i] = ref[i]; }
    sc_fft_run(f, ar, ai, 0);
    sc_fft_run(f, br, bi, 0);
    v->sample_rate = sr; v->f0 = f0; v->f1 = f1; v->nfft = N; v->df = sr / N;
    v->k0 = (int)ceil(f0 / v->df);
    int k1 = (int)floor(f1 / v->df);
    if (k1 > N / 2) k1 = N / 2;
    v->nb = k1 - v->k0 + 1;
    if (v->nb < 4) goto fail;
    v->hr = malloc(sizeof(double) * v->nb);
    v->hi = malloc(sizeof(double) * v->nb);
    if (!v->hr || !v->hi) goto fail;
    double pmax = 0;
    for (int k = 0; k < v->nb; k++) {
        int b = v->k0 + k;
        double p = br[b] * br[b] + bi[b] * bi[b];
        if (p > pmax) pmax = p;
    }
    /* Tikhonov regularisation: bins where the chirp has little energy (fade edges) are damped. */
    double eps = 1e-3 * (pmax > 0 ? pmax : 1);
    for (int k = 0; k < v->nb; k++) {
        int b = v->k0 + k;
        double p = br[b] * br[b] + bi[b] * bi[b];
        /* RX * conj(REF) / (|REF|^2 + eps) */
        double re = ar[b] * br[b] + ai[b] * bi[b], im = ai[b] * br[b] - ar[b] * bi[b];
        v->hr[k] = re / (p + eps);
        v->hi[k] = im / (p + eps);
    }
    sc_fft_destroy(f); free(ar); free(ai); free(br); free(bi);
    return 0;
fail:
    sc_fft_destroy(f); free(ar); free(ai); free(br); free(bi);
    sc_vna_free(v);
    return -1;
}

void sc_vna_advance(sc_vna *v, double tau)
{
    for (int k = 0; k < v->nb; k++) {
        double ph = 2 * M_PI * (v->k0 + k) * v->df * tau;
        double c = cos(ph), s = sin(ph);
        double r = v->hr[k] * c - v->hi[k] * s, i = v->hr[k] * s + v->hi[k] * c;
        v->hr[k] = r; v->hi[k] = i;
    }
}

int sc_vna_accumulate(sc_vna *acc, const sc_vna *v, double w)
{
    if (acc->nb != v->nb || acc->k0 != v->k0 || acc->nfft != v->nfft) return -1;
    for (int k = 0; k < v->nb; k++) { acc->hr[k] += w * v->hr[k]; acc->hi[k] += w * v->hi[k]; }
    return 0;
}

/* Full circular profile: N samples covering one period 1/df; returns buffers (caller frees). */
static int full_profile(const sc_vna *v, int upsample, int window, int *Nout, double **ore, double **oim)
{
    int N = 1;
    if (upsample < 1) upsample = 1;
    while (N < upsample * v->nb) N <<= 1;
    sc_fft *f = sc_fft_create(N);
    double *re = calloc(N, sizeof(double)), *im = calloc(N, sizeof(double));
    if (!f || !re || !im) { sc_fft_destroy(f); free(re); free(im); return -1; }
    int half = v->nb / 2;
    double wsum = 0;
    for (int k = 0; k < v->nb; k++) {
        double w = window ? 0.5 - 0.5 * cos(2 * M_PI * (k + 0.5) / v->nb) : 1.0;
        wsum += w;
        int m = ((k - half) % N + N) % N;
        re[m] = w * v->hr[k]; im[m] = w * v->hi[k];
    }
    sc_fft_run(f, re, im, 1);
    double g = (double)N / (wsum > 0 ? wsum : 1);
    for (int i = 0; i < N; i++) { re[i] *= g; im[i] *= g; }
    sc_fft_destroy(f);
    *Nout = N; *ore = re; *oim = im;
    return 0;
}

static double centre_freq(const sc_vna *v) { return (v->k0 + v->nb / 2) * v->df; }

int sc_vna_profile(const sc_vna *v, double t0, double t1, int upsample, int window, sc_profile *p)
{
    memset(p, 0, sizeof *p);
    int N; double *re, *im;
    if (t1 <= t0 || full_profile(v, upsample, window, &N, &re, &im)) return -1;
    double dt = 1.0 / (N * v->df);
    int m0 = (int)floor(t0 / dt), m1 = (int)ceil(t1 / dt);
    if (m1 - m0 + 1 > N) m1 = m0 + N - 1;
    p->n = m1 - m0 + 1; p->t0 = m0 * dt; p->dt = dt; p->fc = centre_freq(v);
    p->re = malloc(sizeof(double) * p->n);
    p->im = malloc(sizeof(double) * p->n);
    if (!p->re || !p->im) { free(re); free(im); sc_profile_free(p); return -1; }
    for (int i = 0; i < p->n; i++) {
        int m = ((m0 + i) % N + N) % N;
        p->re[i] = re[m]; p->im[i] = im[m];
    }
    free(re); free(im);
    return 0;
}

void sc_profile_at(const sc_profile *p, double t, double *re, double *im)
{
    double u = (t - p->t0) / p->dt;
    if (!(u >= 0) || u > p->n - 1) { *re = 0; *im = 0; return; }
    int i = (int)u;
    if (i >= p->n - 1) { *re = p->re[p->n - 1]; *im = p->im[p->n - 1]; return; }
    double a = u - i;
    *re = p->re[i] * (1 - a) + p->re[i + 1] * a;
    *im = p->im[i] * (1 - a) + p->im[i + 1] * a;
}

static double hann_mag_at(const sc_vna *v, double t)
{
    double r, i;
    sc_vna_value_at(v, t, &r, &i);
    return hypot(r, i);
}

static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int sc_vna_align(sc_vna *v, double rel_db)
{
    int N; double *re, *im;
    if (full_profile(v, 4, 1, &N, &re, &im)) return -1;
    double *mag = malloc(sizeof(double) * N);
    if (!mag) { free(re); free(im); return -1; }
    /* Only search the first 90% of the period: the end wraps round to negative delays. */
    int nsearch = (int)(0.9 * N);
    int jm = 0;
    for (int i = 0; i < N; i++) {
        mag[i] = hypot(re[i], im[i]);
        if (i < nsearch && mag[i] > mag[jm]) jm = i;
    }
    double thr = mag[jm] * pow(10, rel_db / 20.0);
    int jd = jm;
    for (int i = 1; i < jm; i++)
        if (mag[i] >= thr && mag[i] >= mag[i - 1] && mag[i] >= mag[i + 1]) { jd = i; break; }
    double dt = 1.0 / (N * v->df);
    double off = 0;
    if (jd > 0 && jd < N - 1) {
        double a = mag[jd - 1], b = mag[jd], c = mag[jd + 1], den = a - 2 * b + c;
        if (den < 0) off = 0.5 * (a - c) / den;
    }
    double tau = (jd + off) * dt;
    v->direct_amp = mag[jd];
    double *tmp = malloc(sizeof(double) * N);
    if (tmp) {
        memcpy(tmp, mag, sizeof(double) * N);
        qsort(tmp, N, sizeof(double), cmp_d);
        double med = tmp[N / 2] > 0 ? tmp[N / 2] : 1e-30;
        v->snr_db = 20 * log10(mag[jd] / med);
        free(tmp);
    }
    free(mag); free(re); free(im);
    sc_vna_advance(v, tau);
    /* Fine search: golden section for the maximum of |h(t)| within one grid step of 0, evaluated
       directly (sub-nanosecond). Precise alignment matters: a 1 us error is 0.05 rad at 8 kHz, which
       leaves a residual direct path far stronger than echoes from behind a wall. */
    double a = -dt, b = dt, g = 0.6180339887498949;
    double x1 = b - g * (b - a), x2 = a + g * (b - a);
    double f1 = hann_mag_at(v, x1), f2 = hann_mag_at(v, x2);
    for (int it = 0; it < 40; it++) {
        if (f1 > f2) { b = x2; x2 = x1; f2 = f1; x1 = b - g * (b - a); f1 = hann_mag_at(v, x1); }
        else         { a = x1; x1 = x2; f1 = f2; x2 = a + g * (b - a); f2 = hann_mag_at(v, x2); }
    }
    double fine = 0.5 * (a + b);
    sc_vna_advance(v, fine);
    v->direct_s += tau + fine;
    v->direct_amp = hann_mag_at(v, 0);
    return 0;
}

int sc_vna_value_at(const sc_vna *v, double t, double *re, double *im)
{
    double sr = 0, si = 0, wsum = 0;
    for (int k = 0; k < v->nb; k++) {
        double w = 0.5 - 0.5 * cos(2 * M_PI * (k + 0.5) / v->nb);
        double ph = 2 * M_PI * (v->k0 + k) * v->df * t, c = cos(ph), s = sin(ph);
        sr += w * (v->hr[k] * c - v->hi[k] * s);
        si += w * (v->hr[k] * s + v->hi[k] * c);
        wsum += w;
    }
    *re = sr / wsum; *im = si / wsum;
    return 0;
}

int sc_vna_normalize(sc_vna *v)
{
    double r, i;
    sc_vna_value_at(v, 0, &r, &i);
    double m = r * r + i * i;
    if (m <= 0) return -1;
    for (int k = 0; k < v->nb; k++) {   /* H / (r + j i) */
        double a = v->hr[k], b = v->hi[k];
        v->hr[k] = (a * r + b * i) / m;
        v->hi[k] = (b * r - a * i) / m;
    }
    return 0;
}
