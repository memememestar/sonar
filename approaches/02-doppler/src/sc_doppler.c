#include "sc_doppler.h"
#include "sc_dsp.h"          /* sc_fft from the shared SoundScope core */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define R2      5            /* stage-2 decimation */
#define NTAP2   101          /* stage-2 FIR length */
#define WARMUP  (NTAP2 / R2 + 4)

struct sc_doppler {
    sc_dop_params p;
    int     D;               /* stage-1 decimation */
    double  r1, bb;          /* stage-1 rate, baseband rate */
    /* mixer */
    double  ph, dph;
    /* stage 1: CIC-2 = triangular FIR of length 2D-1 */
    int     L1, pos1, cnt1;
    double *w1, *b1i, *b1q, g1;
    /* stage 2: windowed sinc */
    int     pos2, cnt2;
    double  w2[NTAP2], b2i[NTAP2], b2q[NTAP2];
    /* clutter removal */
    double  ahp, mi, mq; int primed;
    double  ci, cq, zpi, zpq; /* carrier rotation tracker: slow average of z[n] * conj(z[n-1]) */
    double  zi, zq;          /* newest raw baseband */
    /* history of clutter-removed baseband */
    int     nfft, hpos;
    uint64_t produced;
    double *hi, *hq;
    /* analysis */
    sc_fft *fft;
    double *win, wsum, w2sum, *re, *im, *spec, *tmp;
    double  t;
};

sc_dop_params sc_doppler_defaults(double fs)
{
    sc_dop_params p;
    p.fs = fs;
    p.f0 = 1500;
    p.c = 343;
    p.hp_hz = 1.0;
    p.nfft = 256;            /* ~1.3 s at ~200 Hz baseband, 0.8 Hz = 0.09 m/s bins at 1.5 kHz */
    p.min_hz = 2.0;          /* below ~0.23 m/s at 1.5 kHz: treated as clutter */
    p.max_hz = 60;           /* ~7 m/s at 1.5 kHz */
    p.detect_db = 15;          /* noise-only max-vs-median is ~8-11 dB */
    return p;
}

sc_doppler *sc_doppler_create(const sc_dop_params *p)
{
    if (!p || p->fs < 8000 || p->f0 <= 0 || p->f0 >= p->fs / 2 || p->nfft < 16 || (p->nfft & (p->nfft - 1)))
        return NULL;
    sc_doppler *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->p = *p;
    d->D = (int)lround(p->fs / 1000.0);
    if (d->D < 2) d->D = 2;
    d->r1 = p->fs / d->D;
    d->bb = d->r1 / R2;
    d->dph = 2 * M_PI * p->f0 / p->fs;
    if (d->p.max_hz > 0.3 * d->bb) d->p.max_hz = 0.3 * d->bb;   /* stay inside the stage-2 passband */

    d->L1 = 2 * d->D - 1;
    d->w1 = malloc(sizeof(double) * d->L1);
    d->b1i = calloc(d->L1, sizeof(double));
    d->b1q = calloc(d->L1, sizeof(double));
    d->nfft = p->nfft;
    d->hi = calloc(d->nfft, sizeof(double));
    d->hq = calloc(d->nfft, sizeof(double));
    d->fft = sc_fft_create(d->nfft);
    d->win = malloc(sizeof(double) * d->nfft);
    d->re = malloc(sizeof(double) * d->nfft);
    d->im = malloc(sizeof(double) * d->nfft);
    d->spec = calloc(d->nfft, sizeof(double));
    d->tmp = malloc(sizeof(double) * d->nfft);
    if (!d->w1 || !d->b1i || !d->b1q || !d->hi || !d->hq || !d->fft || !d->win || !d->re || !d->im || !d->spec || !d->tmp) {
        sc_doppler_destroy(d); return NULL;
    }
    for (int k = 0; k < d->L1; k++) d->w1[k] = (k < d->D) ? k + 1 : d->L1 - k;
    d->g1 = 1.0 / ((double)d->D * d->D);

    /* stage 2: Blackman windowed sinc, cut-off 0.4 * baseband rate, unity DC gain */
    double fc = 0.4 * d->bb / d->r1, s = 0;
    for (int k = 0; k < NTAP2; k++) {
        double m = k - (NTAP2 - 1) / 2.0;
        double h = (m == 0) ? 2 * fc : sin(2 * M_PI * fc * m) / (M_PI * m);
        double w = 0.42 - 0.5 * cos(2 * M_PI * k / (NTAP2 - 1)) + 0.08 * cos(4 * M_PI * k / (NTAP2 - 1));
        d->w2[k] = h * w; s += d->w2[k];
    }
    for (int k = 0; k < NTAP2; k++) d->w2[k] /= s;

    d->ahp = 1 - exp(-2 * M_PI * p->hp_hz / d->bb);
    d->wsum = d->w2sum = 0;
    for (int i = 0; i < d->nfft; i++) {
        d->win[i] = 0.5 - 0.5 * cos(2 * M_PI * i / d->nfft);
        d->wsum += d->win[i]; d->w2sum += d->win[i] * d->win[i];
    }
    sc_doppler_reset(d);
    return d;
}

void sc_doppler_destroy(sc_doppler *d)
{
    if (!d) return;
    free(d->w1); free(d->b1i); free(d->b1q); free(d->hi); free(d->hq);
    sc_fft_destroy(d->fft);
    free(d->win); free(d->re); free(d->im); free(d->spec); free(d->tmp);
    free(d);
}

void sc_doppler_reset(sc_doppler *d)
{
    d->ph = 0; d->pos1 = d->cnt1 = 0; d->pos2 = d->cnt2 = 0;
    memset(d->b1i, 0, sizeof(double) * d->L1); memset(d->b1q, 0, sizeof(double) * d->L1);
    memset(d->b2i, 0, sizeof d->b2i); memset(d->b2q, 0, sizeof d->b2q);
    memset(d->hi, 0, sizeof(double) * d->nfft); memset(d->hq, 0, sizeof(double) * d->nfft);
    d->mi = d->mq = d->zi = d->zq = 0; d->primed = 0;
    d->ci = d->cq = d->zpi = d->zpq = 0;
    d->hpos = 0; d->produced = 0; d->t = 0;
    for (int i = 0; i < d->nfft; i++) d->spec[i] = -300;
}

double sc_doppler_bb_rate(const sc_doppler *d) { return d->bb; }
const sc_dop_params *sc_doppler_params(const sc_doppler *d) { return &d->p; }
double sc_doppler_hz_to_mps(const sc_doppler *d, double fd) { return fd * d->p.c / (2 * d->p.f0); }
void sc_doppler_carrier(const sc_doppler *d, double *i, double *q) { *i = d->zi; *q = d->zq; }

static void stage2_out(sc_doppler *d, double zi, double zq)
{
    d->zi = zi; d->zq = zq;
    if (d->produced < WARMUP) {                 /* let the FIRs fill before learning the clutter */
        d->mi = zi; d->mq = zq;
    } else {
        /* The static echo is not exactly at 0 Hz when the speaker and the mic run on different
           clocks (a phone + a Bluetooth speaker: ~0.1 Hz). A plain running mean lags such a slowly
           rotating carrier and leaves a residue that leaks into the Doppler band. So track the
           carrier's rotation per sample (it dominates z) and let the clutter estimate rotate with it. */
        double pi_ = zi * d->zpi + zq * d->zpq, pq = zq * d->zpi - zi * d->zpq;   /* z * conj(z_prev) */
        double b = d->ahp * 0.25;                                                 /* ~4x slower than the clutter filter */
        d->ci += b * (pi_ - d->ci); d->cq += b * (pq - d->cq);
        double w = atan2(d->cq, d->ci), wmax = 2 * M_PI * 0.5 / d->bb;           /* follow at most +-0.5 Hz */
        if (w > wmax) w = wmax;
        if (w < -wmax) w = -wmax;
        double c = cos(w), sn = sin(w), ri = d->mi * c - d->mq * sn, rq = d->mi * sn + d->mq * c;
        d->mi = ri + d->ahp * (zi - ri);
        d->mq = rq + d->ahp * (zq - rq);
    }
    d->zpi = zi; d->zpq = zq;
    d->hi[d->hpos] = zi - d->mi;
    d->hq[d->hpos] = zq - d->mq;
    d->hpos = (d->hpos + 1) % d->nfft;
    d->produced++;
}

int sc_doppler_push(sc_doppler *d, const float *x, uint32_t n)
{
    int made = 0;
    for (uint32_t k = 0; k < n; k++) {
        double v = 2.0 * x[k];
        d->b1i[d->pos1] = v * cos(d->ph);
        d->b1q[d->pos1] = -v * sin(d->ph);
        d->ph += d->dph;
        if (d->ph > 2 * M_PI) d->ph -= 2 * M_PI;
        d->pos1 = (d->pos1 + 1) % d->L1;
        if (++d->cnt1 < d->D) continue;
        d->cnt1 = 0;
        /* stage 1 output (oldest sample at pos1) */
        double si = 0, sq = 0;
        for (int j = 0, idx = d->pos1; j < d->L1; j++) {
            si += d->w1[j] * d->b1i[idx]; sq += d->w1[j] * d->b1q[idx];
            if (++idx == d->L1) idx = 0;
        }
        d->b2i[d->pos2] = si * d->g1; d->b2q[d->pos2] = sq * d->g1;
        d->pos2 = (d->pos2 + 1) % NTAP2;
        if (++d->cnt2 < R2) continue;
        d->cnt2 = 0;
        double ti = 0, tq = 0;
        for (int j = 0, idx = d->pos2; j < NTAP2; j++) {
            ti += d->w2[j] * d->b2i[idx]; tq += d->w2[j] * d->b2q[idx];
            if (++idx == NTAP2) idx = 0;
        }
        stage2_out(d, ti, tq);
        made++;
    }
    d->t += n / d->p.fs;
    return made;
}

static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int sc_doppler_analyze(sc_doppler *d, sc_dop_frame *o)
{
    memset(o, 0, sizeof *o);
    o->t = d->t;
    double cmag = hypot(d->mi, d->mq);
    o->carrier_db = 20 * log10(cmag + 1e-12);
    o->phase = atan2(d->mq, d->mi);
    if (d->produced < (uint64_t)(d->nfft + WARMUP)) return -1;

    const int N = d->nfft;
    for (int i = 0; i < N; i++) {
        int idx = (d->hpos + i) % N;            /* oldest first */
        d->re[i] = d->hi[idx] * d->win[i];
        d->im[i] = d->hq[idx] * d->win[i];
    }
    sc_fft_run(d->fft, d->re, d->im, 0);
    double df = d->bb / N, band_pow = 0;
    int nb = 0, ipk = -1;
    for (int i = 0; i < N; i++) {
        int k = (i + N / 2) % N;                /* fftshift: spec[0] = -bb/2 */
        double p2 = d->re[k] * d->re[k] + d->im[k] * d->im[k];
        d->spec[i] = 10 * log10(p2 / (d->wsum * d->wsum) + 1e-30);
        double f = fabs((i - N / 2) * df);
        if (f >= d->p.min_hz && f <= d->p.max_hz) {
            d->tmp[nb++] = d->spec[i];
            band_pow += p2;
            if (ipk < 0 || d->spec[i] > d->spec[ipk]) ipk = i;
        }
    }
    if (nb == 0 || ipk < 0) return -1;
    band_pow /= (double)N * d->w2sum;           /* Parseval: sinusoid of amplitude a -> a^2 */

    /* parabolic interpolation on the dB peak */
    double off = 0;
    if (ipk > 0 && ipk < N - 1) {
        double a = d->spec[ipk - 1], b = d->spec[ipk], c = d->spec[ipk + 1];
        double den = a - 2 * b + c;
        if (den < 0) off = 0.5 * (a - c) / den;
    }
    qsort(d->tmp, nb, sizeof(double), cmp_d);
    o->floor_db = d->tmp[nb / 2];
    o->peak_db = d->spec[ipk];
    o->fd_hz = (ipk - N / 2 + off) * df;
    o->v_mps = sc_doppler_hz_to_mps(d, o->fd_hz);
    o->peak_dbc = o->peak_db - o->carrier_db;
    o->snr_db = o->peak_db - o->floor_db;
    o->band_dbc = 10 * log10(band_pow + 1e-30) - o->carrier_db;
    o->motion = o->snr_db >= d->p.detect_db;
    return 0;
}

const double *sc_doppler_spectrum(const sc_doppler *d, double *df_hz)
{
    if (df_hz) *df_hz = d->bb / d->nfft;
    return d->spec;
}
