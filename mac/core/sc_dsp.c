#include "sc_dsp.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

struct sc_fft { int n; uint32_t *rev; double *cs, *sn; };

sc_fft *sc_fft_create(int n)
{
    if (n < 2 || (n & (n - 1))) return NULL;
    sc_fft *f = calloc(1, sizeof *f);
    if (!f) return NULL;
    f->n = n;
    f->rev = malloc(sizeof(uint32_t) * n);
    f->cs = malloc(sizeof(double) * (n / 2));
    f->sn = malloc(sizeof(double) * (n / 2));
    if (!f->rev || !f->cs || !f->sn) { sc_fft_destroy(f); return NULL; }
    int lev = 0; while ((1 << lev) < n) lev++;
    for (int i = 0; i < n; i++) {
        uint32_t r = 0, x = (uint32_t)i;
        for (int b = 0; b < lev; b++) { r = (r << 1) | (x & 1); x >>= 1; }
        f->rev[i] = r;
    }
    for (int i = 0; i < n / 2; i++) { f->cs[i] = cos(2 * M_PI * i / n); f->sn[i] = sin(2 * M_PI * i / n); }
    return f;
}

void sc_fft_destroy(sc_fft *f)
{
    if (!f) return;
    free(f->rev); free(f->cs); free(f->sn); free(f);
}

int sc_fft_size(const sc_fft *f) { return f->n; }

void sc_fft_run(const sc_fft *f, double *re, double *im, int inverse)
{
    const int n = f->n;
    for (int i = 0; i < n; i++) {
        int j = (int)f->rev[i];
        if (j > i) { double t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int size = 2; size <= n; size <<= 1) {
        int half = size >> 1, step = n / size;
        for (int i = 0; i < n; i += size)
            for (int j = 0, k = 0; j < half; j++, k += step) {
                double c = f->cs[k], s = inverse ? f->sn[k] : -f->sn[k];
                int a = i + j, b = a + half;
                double tr = re[b] * c - im[b] * s, ti = re[b] * s + im[b] * c;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
            }
    }
    if (inverse) for (int i = 0; i < n; i++) { re[i] /= n; im[i] /= n; }
}

/* ---------------- spectrum ---------------- */
static double to_db(double p) { return 10.0 * log10(p + 1e-30); }

sc_spectrum *sc_spectrum_create(int n, double sample_rate)
{
    sc_spectrum *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->n = n; s->bins = n / 2 + 1; s->sample_rate = sample_rate;
    s->fft = sc_fft_create(n);
    s->win = malloc(sizeof(double) * n);
    s->re = malloc(sizeof(double) * n);
    s->im = malloc(sizeof(double) * n);
    s->cur_db = calloc(s->bins, sizeof(double));
    s->avg_pow = calloc(s->bins, sizeof(double));
    s->avg_db = calloc(s->bins, sizeof(double));
    s->hold_db = calloc(s->bins, sizeof(double));
    if (!s->fft || !s->win || !s->re || !s->im || !s->cur_db || !s->avg_pow || !s->avg_db || !s->hold_db) {
        sc_spectrum_destroy(s); return NULL;
    }
    s->wsum = 0;
    for (int i = 0; i < n; i++) { s->win[i] = 0.5 - 0.5 * cos(2 * M_PI * i / n); s->wsum += s->win[i]; }
    sc_spectrum_reset_hold(s);
    for (int k = 0; k < s->bins; k++) { s->cur_db[k] = s->avg_db[k] = -300; }
    return s;
}

void sc_spectrum_destroy(sc_spectrum *s)
{
    if (!s) return;
    sc_fft_destroy(s->fft);
    free(s->win); free(s->re); free(s->im);
    free(s->cur_db); free(s->avg_pow); free(s->avg_db); free(s->hold_db);
    free(s);
}

void sc_spectrum_reset_hold(sc_spectrum *s)
{
    for (int k = 0; k < s->bins; k++) s->hold_db[k] = -300;
}

void sc_spectrum_process(sc_spectrum *s, const float *x, double smooth)
{
    const int n = s->n;
    for (int i = 0; i < n; i++) { s->re[i] = x[i] * s->win[i]; s->im[i] = 0; }
    sc_fft_run(s->fft, s->re, s->im, 0);
    const double sc = 2.0 / s->wsum;
    if (!s->primed) smooth = 0;
    for (int k = 0; k < s->bins; k++) {
        double m = hypot(s->re[k], s->im[k]) * sc, p = m * m;
        s->cur_db[k] = to_db(p);
        s->avg_pow[k] = smooth * s->avg_pow[k] + (1 - smooth) * p;
        s->avg_db[k] = to_db(s->avg_pow[k]);
        if (s->avg_db[k] > s->hold_db[k]) s->hold_db[k] = s->avg_db[k];
    }
    s->primed = 1;
}

void sc_spectrum_peak(const sc_spectrum *s, double fmin, double *freq_hz, double *level_db)
{
    const double df = s->sample_rate / s->n;
    const int K = s->n / 2;
    int k0 = (int)ceil(fmin / df); if (k0 < 1) k0 = 1;
    int best = k0;
    for (int k = k0; k < K; k++) if (s->avg_db[k] > s->avg_db[best]) best = k;
    double f = best * df, lv = s->avg_db[best];
    if (best > 1 && best < K - 1) {
        double a = s->avg_db[best - 1], b = lv, c = s->avg_db[best + 1], den = a - 2 * b + c;
        if (den < 0) { double d = 0.5 * (a - c) / den; f = (best + d) * df; lv = b - 0.25 * (a - c) * d; }
    }
    if (freq_hz) *freq_hz = f;
    if (level_db) *level_db = lv;
}

/* ---------------- chirp / matched filter ---------------- */
float *sc_chirp(double sr, double f0, double f1, double T, double amp, uint32_t *n_out)
{
    uint32_t n = (uint32_t)llround(T * sr);
    if (n < 2) n = 2;
    float *x = malloc(sizeof(float) * n);
    if (!x) return NULL;
    double k = (f1 - f0) / T;
    uint32_t fade = (uint32_t)llround(0.002 * sr);
    if (fade > n / 2) fade = n / 2;
    for (uint32_t i = 0; i < n; i++) {
        double t = i / sr, a = amp;
        if (fade && i < fade) a *= 0.5 - 0.5 * cos(M_PI * i / fade);
        if (fade && i > n - 1 - fade) a *= 0.5 - 0.5 * cos(M_PI * (n - 1 - i) / fade);
        x[i] = (float)(a * sin(2 * M_PI * (f0 * t + 0.5 * k * t * t)));
    }
    *n_out = n;
    return x;
}

int sc_matched_filter(const float *rx, uint32_t nrx, const float *tx, uint32_t ntx, double *env)
{
    int n = 1;
    while ((uint32_t)n < nrx + ntx) n <<= 1;
    sc_fft *f = sc_fft_create(n);
    double *ar = calloc(n, sizeof(double)), *ai = calloc(n, sizeof(double));
    double *br = calloc(n, sizeof(double)), *bi = calloc(n, sizeof(double));
    if (!f || !ar || !ai || !br || !bi) { sc_fft_destroy(f); free(ar); free(ai); free(br); free(bi); return -1; }
    for (uint32_t i = 0; i < nrx; i++) ar[i] = rx[i];
    for (uint32_t i = 0; i < ntx; i++) br[i] = tx[i];
    sc_fft_run(f, ar, ai, 0);
    sc_fft_run(f, br, bi, 0);
    const int h = n / 2;
    for (int k = 0; k < n; k++) {
        double r = ar[k] * br[k] + ai[k] * bi[k], i = ai[k] * br[k] - ar[k] * bi[k];
        double g = (k == 0 || k == h) ? 1.0 : (k < h ? 2.0 : 0.0);   /* analytic signal */
        ar[k] = r * g; ai[k] = i * g;
    }
    sc_fft_run(f, ar, ai, 1);
    double e = 0;
    for (uint32_t i = 0; i < ntx; i++) e += (double)tx[i] * tx[i];
    if (e <= 0) e = 1;
    for (uint32_t j = 0; j < nrx; j++) env[j] = hypot(ar[j], ai[j]) / e;
    sc_fft_destroy(f); free(ar); free(ai); free(br); free(bi);
    return 0;
}

int sc_find_echoes(const double *env, uint32_t n, uint32_t jd, double sr, double c,
                   double min_m, double max_m, double min_sep_m, double min_db,
                   sc_echo *out, int max_peaks)
{
    const double mps = c / 2.0 / sr;      /* metres (one way) per sample of lag */
    const double ref = env[jd] > 0 ? env[jd] : 1e-30;
    uint32_t j0 = jd + (uint32_t)ceil(min_m / mps), j1 = jd + (uint32_t)floor(max_m / mps);
    if (j1 > n - 2) j1 = n - 2;
    int count = 0;
    /* greedy: repeatedly take the highest remaining local max not within min_sep of a chosen one */
    while (count < max_peaks) {
        int best = -1; double bv = 0;
        for (uint32_t j = j0 < 1 ? 1 : j0; j <= j1; j++) {
            if (!(env[j] > env[j - 1] && env[j] >= env[j + 1])) continue;
            double m = (double)(j - jd) * mps;
            int clash = 0;
            for (int q = 0; q < count; q++) if (fabs(out[q].metres - m) < min_sep_m) { clash = 1; break; }
            if (clash) continue;
            if (env[j] > bv) { bv = env[j]; best = (int)j; }
        }
        if (best < 0) break;
        double db = 20 * log10(bv / ref + 1e-15);
        if (db < min_db) break;
        out[count].metres = (double)((uint32_t)best - jd) * mps;
        out[count].db = db;
        count++;
    }
    return count;
}
