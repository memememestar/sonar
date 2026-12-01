#include "res_core.h"
#include "sc_dsp.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

res_params res_defaults(void)
{
    res_params p = { 40.0, 100.0, 16, 0.5, 2, 2 };
    return p;
}

/* ================= probe ================= */
struct res_probe {
    res_params p;
    uint32_t sr, n;
    int nb, nn;            /* excited bins, noise bins */
    int *kb, *kn;          /* FFT bin indices */
    float *sig;
    sc_fft *fft;
    double *re, *im;
    double *acc_re, *acc_im, *nacc_re, *nacc_im;
    int acc;
    double *level;
};

res_probe *res_probe_create(const res_params *pp, uint32_t sr)
{
    res_params p = pp ? *pp : res_defaults();
    if (p.nfft_log2 < 10 || p.nfft_log2 > 20 || p.every < 1 || p.avg_periods < 1 || sr == 0 ||
        p.fmin <= 0 || p.fmax <= p.fmin || p.fmax >= sr / 2.0)
        return NULL;
    res_probe *r = calloc(1, sizeof *r);
    if (!r) return NULL;
    r->p = p; r->sr = sr; r->n = 1u << p.nfft_log2;
    const double df = (double)sr / r->n;
    int klo = (int)ceil(p.fmin / df), khi = (int)floor(p.fmax / df);
    if (khi < klo) { free(r); return NULL; }
    int span = khi - klo + 1;
    r->kb = malloc(sizeof(int) * span);
    r->kn = malloc(sizeof(int) * (span + 16));
    for (int k = klo; k <= khi; k++) {
        if ((k - klo) % p.every == 0) r->kb[r->nb++] = k;
        else r->kn[r->nn++] = k;
    }
    if (r->nn == 0) for (int k = khi + 1; k <= khi + 8; k++) r->kn[r->nn++] = k;

    r->fft = sc_fft_create((int)r->n);
    r->re = malloc(sizeof(double) * r->n);
    r->im = malloc(sizeof(double) * r->n);
    r->sig = malloc(sizeof(float) * r->n);
    r->acc_re = calloc(r->nb, sizeof(double)); r->acc_im = calloc(r->nb, sizeof(double));
    r->nacc_re = calloc(r->nn, sizeof(double)); r->nacc_im = calloc(r->nn, sizeof(double));
    r->level = calloc(r->nb, sizeof(double));
    if (!r->fft || !r->re || !r->im || !r->sig || !r->acc_re || !r->acc_im || !r->nacc_re ||
        !r->nacc_im || !r->level) { res_probe_destroy(r); return NULL; }

    /* Build one period by inverse FFT: unit-amplitude cosines with Schroeder phases. */
    memset(r->re, 0, sizeof(double) * r->n); memset(r->im, 0, sizeof(double) * r->n);
    for (int i = 0; i < r->nb; i++) {
        double ph = -M_PI * i * (i - 1) / r->nb;
        int k = r->kb[i];
        r->re[k] = cos(ph); r->im[k] = sin(ph);
        r->re[r->n - k] = cos(ph); r->im[r->n - k] = -sin(ph);
    }
    sc_fft_run(r->fft, r->re, r->im, 1);
    double peak = 0;
    for (uint32_t i = 0; i < r->n; i++) peak = fmax(peak, fabs(r->re[i]));
    for (uint32_t i = 0; i < r->n; i++) r->sig[i] = (float)(r->re[i] * p.amp / peak);
    return r;
}

void res_probe_destroy(res_probe *r)
{
    if (!r) return;
    free(r->kb); free(r->kn); free(r->sig); free(r->re); free(r->im);
    free(r->acc_re); free(r->acc_im); free(r->nacc_re); free(r->nacc_im); free(r->level);
    sc_fft_destroy(r->fft);
    free(r);
}

uint32_t     res_probe_period(const res_probe *r) { return r->n; }
const float *res_probe_signal(const res_probe *r) { return r->sig; }
int          res_probe_bins(const res_probe *r) { return r->nb; }
double       res_probe_freq(const res_probe *r, int i) { return (double)r->kb[i] * r->sr / r->n; }
double       res_probe_seconds_per_reading(const res_probe *r) { return (double)r->n * r->p.avg_periods / r->sr; }

void res_probe_reset(res_probe *r)
{
    r->acc = 0;
    memset(r->acc_re, 0, sizeof(double) * r->nb); memset(r->acc_im, 0, sizeof(double) * r->nb);
    memset(r->nacc_re, 0, sizeof(double) * r->nn); memset(r->nacc_im, 0, sizeof(double) * r->nn);
}

int res_probe_feed(res_probe *r, const float *x, res_reading *out)
{
    for (uint32_t i = 0; i < r->n; i++) { r->re[i] = x[i]; r->im[i] = 0; }
    sc_fft_run(r->fft, r->re, r->im, 0);
    /* Coherent average: consecutive periods have the same phase, so noise averages down. */
    for (int i = 0; i < r->nb; i++) { r->acc_re[i] += r->re[r->kb[i]]; r->acc_im[i] += r->im[r->kb[i]]; }
    for (int i = 0; i < r->nn; i++) { r->nacc_re[i] += r->re[r->kn[i]]; r->nacc_im[i] += r->im[r->kn[i]]; }
    if (++r->acc < r->p.avg_periods) return 0;

    const double scale = 2.0 / ((double)r->n * r->acc);   /* bin magnitude -> sine amplitude */
    double sum = 0, npow = 0;
    for (int i = 0; i < r->nb; i++) {
        double a = hypot(r->acc_re[i], r->acc_im[i]) * scale;
        r->level[i] = 20.0 * log10(a + 1e-12);
        sum += r->level[i];
    }
    for (int i = 0; i < r->nn; i++) {
        double a = hypot(r->nacc_re[i], r->nacc_im[i]) * scale;
        npow += a * a;
    }
    out->level_db = r->level;
    out->mean_db = sum / r->nb;
    out->noise_db = 10.0 * log10(npow / r->nn + 1e-24);
    out->snr_db = out->mean_db - out->noise_db;
    res_probe_reset(r);
    return 1;
}

/* ================= detector ================= */
struct res_detector {
    int nb, normalize;
    double *base; int nbase, capbase;      /* stored baseline readings (normalised) */
    double *mu, *sd, *tmp, *tmp2;
    double thr, adapt;
    int present, up, down;
};

static void normalise(const res_detector *d, const double *x, double *y)
{
    double m = 0;
    if (d->normalize) { for (int i = 0; i < d->nb; i++) m += x[i]; m /= d->nb; }
    for (int i = 0; i < d->nb; i++) y[i] = x[i] - m;
}

res_detector *res_detector_create(int nb, int normalize)
{
    res_detector *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->nb = nb; d->normalize = normalize;
    d->mu = calloc(nb, sizeof(double)); d->sd = calloc(nb, sizeof(double));
    d->tmp = calloc(nb, sizeof(double)); d->tmp2 = calloc(nb, sizeof(double));
    if (!d->mu || !d->sd || !d->tmp || !d->tmp2) { res_detector_destroy(d); return NULL; }
    return d;
}

void res_detector_destroy(res_detector *d)
{
    if (!d) return;
    free(d->base); free(d->mu); free(d->sd); free(d->tmp); free(d->tmp2); free(d);
}

void res_detector_add_baseline(res_detector *d, const double *x)
{
    if (d->nbase == d->capbase) {
        int cap = d->capbase ? d->capbase * 2 : 16;
        double *nb = realloc(d->base, sizeof(double) * cap * d->nb);
        if (!nb) return;
        d->base = nb; d->capbase = cap;
    }
    normalise(d, x, d->base + (size_t)d->nbase * d->nb);
    d->nbase++;
}

int res_detector_baseline_count(const res_detector *d) { return d->nbase; }

static int cmp_dbl(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

/* mean and spread over baseline readings, skipping index `skip` (-1 = none) */
static void stats(const res_detector *d, int skip, double *mu, double *sd)
{
    int n = d->nbase - (skip >= 0);
    for (int k = 0; k < d->nb; k++) {
        double s = 0, s2 = 0;
        for (int j = 0; j < d->nbase; j++) if (j != skip) s += d->base[(size_t)j * d->nb + k];
        double m = s / n;
        for (int j = 0; j < d->nbase; j++) if (j != skip) { double e = d->base[(size_t)j * d->nb + k] - m; s2 += e * e; }
        mu[k] = m; sd[k] = sqrt(s2 / (n > 1 ? n - 1 : 1));
    }
    /* Floor the spread: with ~10 readings a few bins look unrealistically quiet by chance. */
    double *t = malloc(sizeof(double) * d->nb);
    memcpy(t, sd, sizeof(double) * d->nb);
    qsort(t, d->nb, sizeof(double), cmp_dbl);
    double floor_db = fmax(0.03, 0.5 * t[d->nb / 2]);
    free(t);
    for (int k = 0; k < d->nb; k++) if (sd[k] < floor_db) sd[k] = floor_db;
}

static double zscore(const res_detector *d, const double *y, const double *mu, const double *sd,
                     double *rms_db, int *worst)
{
    double s = 0, r = 0, wz = -1; int w = 0;
    for (int k = 0; k < d->nb; k++) {
        double e = y[k] - mu[k], z = e / sd[k];
        s += z * z; r += e * e;
        if (fabs(z) > wz) { wz = fabs(z); w = k; }
    }
    if (rms_db) *rms_db = sqrt(r / d->nb);
    if (worst) *worst = w;
    return sqrt(s / d->nb);
}

int res_detector_finish_baseline(res_detector *d, double z_min, double override)
{
    if (d->nbase < 3) return -1;
    stats(d, -1, d->mu, d->sd);
    /* Leave-one-out: how far does each empty-room reading sit from the others? */
    double worst = 0;
    for (int j = 0; j < d->nbase; j++) {
        stats(d, j, d->tmp, d->tmp2);
        double z = zscore(d, d->base + (size_t)j * d->nb, d->tmp, d->tmp2, NULL, NULL);
        if (z > worst) worst = z;
    }
    d->thr = override > 0 ? override : fmax(z_min, 1.5 * worst);
    d->present = d->up = d->down = 0;
    return 0;
}

double res_detector_threshold(const res_detector *d) { return d->thr; }
void   res_detector_set_adapt(res_detector *d, double rate) { d->adapt = rate; }
const double *res_detector_mean(const res_detector *d) { return d->mu; }
const double *res_detector_spread(const res_detector *d) { return d->sd; }

res_score res_detector_score(res_detector *d, const double *x, double *delta)
{
    res_score s; memset(&s, 0, sizeof s);
    normalise(d, x, d->tmp);
    s.z = zscore(d, d->tmp, d->mu, d->sd, &s.rms_db, &s.worst_bin);
    s.threshold = d->thr;
    s.changed = s.z > d->thr;
    /* Debounce: two readings in a row to switch on, two clearly below to switch off. */
    if (s.changed) { d->up++; d->down = 0; }
    else if (s.z < 0.8 * d->thr) { d->down++; d->up = 0; }
    else { d->up = 0; d->down = 0; }
    if (!d->present && d->up >= 2) d->present = 1;
    if (d->present && d->down >= 2) d->present = 0;
    s.present = d->present;
    if (delta) for (int k = 0; k < d->nb; k++) delta[k] = d->tmp[k] - d->mu[k];
    if (d->adapt > 0 && !d->present && !s.changed)
        for (int k = 0; k < d->nb; k++) d->mu[k] += d->adapt * (d->tmp[k] - d->mu[k]);
    return s;
}

int res_detector_save(const res_detector *d, const res_probe *r, const char *path)
{
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "# resonance baseline v1 (freq_hz mean_db spread_db)\n");
    fprintf(f, "sample_rate %u\nnfft_log2 %d\nevery %d\nnormalize %d\nreadings %d\nthreshold %.6f\nbins %d\n",
            r->sr, r->p.nfft_log2, r->p.every, d->normalize, d->nbase, d->thr, d->nb);
    for (int k = 0; k < d->nb; k++) fprintf(f, "%.6f %.6f %.6f\n", res_probe_freq(r, k), d->mu[k], d->sd[k]);
    return fclose(f) == 0 ? 0 : -1;
}

res_detector *res_detector_load(const char *path, const res_probe *r, int normalize)
{
    FILE *f = fopen(path, "r");
    if (!f) return NULL;
    char line[256]; unsigned sr = 0; int log2n = 0, every = 0, norm = -1, bins = 0, nread = 0; double thr = 0;
    res_detector *d = NULL;
    int k = 0, ok = 1;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') continue;
        if (sscanf(line, "sample_rate %u", &sr) == 1) continue;
        if (sscanf(line, "nfft_log2 %d", &log2n) == 1) continue;
        if (sscanf(line, "every %d", &every) == 1) continue;
        if (sscanf(line, "normalize %d", &norm) == 1) continue;
        if (sscanf(line, "readings %d", &nread) == 1) continue;
        if (sscanf(line, "threshold %lf", &thr) == 1) continue;
        if (sscanf(line, "bins %d", &bins) == 1) {
            if (sr != r->sr || log2n != r->p.nfft_log2 || bins != r->nb) { ok = 0; break; }
            d = res_detector_create(bins, norm >= 0 ? norm : normalize);
            if (!d) { ok = 0; break; }
            continue;
        }
        double fq, m, s;
        if (d && k < bins && sscanf(line, "%lf %lf %lf", &fq, &m, &s) == 3) {
            if (fabs(fq - res_probe_freq(r, k)) > 1e-3) { ok = 0; break; }
            d->mu[k] = m; d->sd[k] = s; k++;
        }
    }
    fclose(f);
    if (!ok || !d || k != bins) { res_detector_destroy(d); return NULL; }
    d->thr = thr; d->nbase = nread;
    return d;
}

/* ================= simulated room ================= */
#define ROOM_MODES 8
struct res_room {
    double sr, noise;
    double f[ROOM_MODES], q[ROOM_MODES], g[ROOM_MODES];
    double b0[ROOM_MODES], a1[ROOM_MODES], a2[ROOM_MODES];
    double x1[ROOM_MODES], x2[ROOM_MODES], y1[ROOM_MODES], y2[ROOM_MODES];
    uint64_t rng;
};

static void room_coeffs(res_room *m, double shift, double qs)
{
    for (int i = 0; i < ROOM_MODES; i++) {
        double w = 2 * M_PI * m->f[i] * (1 + shift) / m->sr, al = sin(w) / (2 * m->q[i] * qs), a0 = 1 + al;
        m->b0[i] = al / a0; m->a1[i] = -2 * cos(w) / a0; m->a2[i] = (1 - al) / a0;
    }
}

res_room *res_room_create(uint32_t sr, double noise_rms, unsigned seed)
{
    /* Modes of a 5 x 4 x 2.6 m room (c = 343 m/s): axial and tangential, 34-95 Hz. */
    static const double F[ROOM_MODES] = { 34.3, 42.9, 54.9, 66.0, 68.6, 76.9, 85.8, 94.6 };
    static const double Q[ROOM_MODES] = { 14, 16, 12, 18, 15, 13, 17, 14 };
    static const double G[ROOM_MODES] = { 1.0, 0.8, 0.6, 0.9, 0.7, 0.5, 0.6, 0.4 };
    res_room *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->sr = sr; m->noise = noise_rms; m->rng = seed ? seed : 1;
    memcpy(m->f, F, sizeof F); memcpy(m->q, Q, sizeof Q); memcpy(m->g, G, sizeof G);
    room_coeffs(m, 0, 1);
    return m;
}

void res_room_destroy(res_room *m) { free(m); }
void res_room_set_person(res_room *m, double shift, double q_scale) { room_coeffs(m, shift, q_scale); }

static double gauss(uint64_t *s)
{
    double u[2];
    for (int i = 0; i < 2; i++) {
        *s ^= *s << 13; *s ^= *s >> 7; *s ^= *s << 17;
        u[i] = ((*s >> 11) + 0.5) / 9007199254740992.0;
    }
    return sqrt(-2 * log(u[0])) * cos(2 * M_PI * u[1]);
}

void res_room_process(res_room *m, const float *in, float *out, uint32_t n)
{
    for (uint32_t t = 0; t < n; t++) {
        double x = in[t], y = 0.1 * x;          /* weak direct path */
        for (int i = 0; i < ROOM_MODES; i++) {
            double v = m->b0[i] * (x - m->x2[i]) - m->a1[i] * m->y1[i] - m->a2[i] * m->y2[i];
            m->x2[i] = m->x1[i]; m->x1[i] = x; m->y2[i] = m->y1[i]; m->y1[i] = v;
            y += m->g[i] * v;
        }
        out[t] = (float)(y + m->noise * gauss(&m->rng));
    }
}
