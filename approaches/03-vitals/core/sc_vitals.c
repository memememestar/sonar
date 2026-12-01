#include "sc_vitals.h"
#include "sc_dsp.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define BB_CAP   16384          /* stored baseband per tone: ~160 s at 100 Hz */
#define MAX_WIN  110.0          /* longest analysis window, s */
#define NFFT     4096           /* analysis FFT (10 Hz -> 0.0024 Hz bins, >= 2x longest window) */
#define AN_MAX   1200           /* analysis samples for MAX_WIN at ~10 Hz, with margin */
#define IQ_MAX   300

struct sc_vitals {
    sc_vitals_params p;
    double fs, bb_rate, an_rate;
    uint32_t D, R;                        /* fs -> bb decimation, bb -> analysis decimation */
    /* demodulators */
    double ph[SC_VT_MAX_TONES], dph[SC_VT_MAX_TONES];
    double acc_re[SC_VT_MAX_TONES], acc_im[SC_VT_MAX_TONES];
    uint32_t acc_n;
    float *bb_re[SC_VT_MAX_TONES], *bb_im[SC_VT_MAX_TONES];
    uint64_t nbb;
    /* analysis scratch */
    sc_fft *fft;
    double *re, *im, *pw;
    double *zr, *zi, *br, *bi, *cr, *ci, *ang;  /* AN_MAX each */
    double *s[SC_VT_MAX_TONES];           /* projected signal per tone */
    float *out_raw, *out_br, *out_hr, *out_spec, *out_iqr, *out_iqi;
};

sc_vitals_params sc_vitals_defaults(void)
{
    sc_vitals_params p;
    memset(&p, 0, sizeof p);
    p.ntones = 2;
    p.tones_hz[0] = 1500; p.tones_hz[1] = 1700;
    p.window_s = 30;
    p.baseline_s = 12;
    p.br_lo = 0.1; p.br_hi = 0.7;
    p.hr_lo = 0.8; p.hr_hi = 2.0;
    p.detect_db = 12;
    return p;
}

static double clampd(double x, double a, double b) { return x < a ? a : x > b ? b : x; }

sc_vitals *sc_vitals_create(double fs, const sc_vitals_params *pin)
{
    if (fs < 1000) return NULL;
    sc_vitals *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    v->p = pin ? *pin : sc_vitals_defaults();
    if (v->p.ntones < 1) v->p.ntones = 1;
    if (v->p.ntones > SC_VT_MAX_TONES) v->p.ntones = SC_VT_MAX_TONES;
    v->p.window_s = clampd(v->p.window_s, 10, MAX_WIN);
    v->p.baseline_s = clampd(v->p.baseline_s, 4, 60);
    v->fs = fs;
    v->D = (uint32_t)lround(fs / SC_VT_BB_RATE); if (v->D < 1) v->D = 1;
    v->bb_rate = fs / v->D;
    v->R = (uint32_t)lround(v->bb_rate / SC_VT_AN_RATE); if (v->R < 1) v->R = 1;
    v->an_rate = v->bb_rate / v->R;
    for (int k = 0; k < SC_VT_MAX_TONES; k++) {
        v->bb_re[k] = calloc(BB_CAP, sizeof(float));
        v->bb_im[k] = calloc(BB_CAP, sizeof(float));
        v->s[k] = calloc(AN_MAX, sizeof(double));
        if (!v->bb_re[k] || !v->bb_im[k] || !v->s[k]) { sc_vitals_destroy(v); return NULL; }
    }
    v->fft = sc_fft_create(NFFT);
    v->re = malloc(NFFT * sizeof(double)); v->im = malloc(NFFT * sizeof(double));
    v->pw = malloc(NFFT * sizeof(double));
    double **d[] = { &v->zr, &v->zi, &v->br, &v->bi, &v->cr, &v->ci, &v->ang };
    for (int i = 0; i < 7; i++) *d[i] = malloc(AN_MAX * sizeof(double));
    v->out_raw = calloc(AN_MAX, sizeof(float)); v->out_br = calloc(AN_MAX, sizeof(float));
    v->out_hr = calloc(AN_MAX, sizeof(float)); v->out_spec = calloc(SC_VT_SPEC_N, sizeof(float));
    v->out_iqr = calloc(IQ_MAX, sizeof(float)); v->out_iqi = calloc(IQ_MAX, sizeof(float));
    if (!v->fft || !v->re || !v->im || !v->pw || !v->zr || !v->zi || !v->br || !v->bi || !v->cr || !v->ci || !v->ang ||
        !v->out_raw || !v->out_br || !v->out_hr || !v->out_spec || !v->out_iqr || !v->out_iqi) {
        sc_vitals_destroy(v); return NULL;
    }
    sc_vitals_reset(v);
    return v;
}

void sc_vitals_destroy(sc_vitals *v)
{
    if (!v) return;
    for (int k = 0; k < SC_VT_MAX_TONES; k++) { free(v->bb_re[k]); free(v->bb_im[k]); free(v->s[k]); }
    sc_fft_destroy(v->fft);
    free(v->re); free(v->im); free(v->pw);
    free(v->zr); free(v->zi); free(v->br); free(v->bi); free(v->cr); free(v->ci); free(v->ang);
    free(v->out_raw); free(v->out_br); free(v->out_hr); free(v->out_spec); free(v->out_iqr); free(v->out_iqi);
    free(v);
}

void sc_vitals_reset(sc_vitals *v)
{
    for (int k = 0; k < SC_VT_MAX_TONES; k++) {
        v->ph[k] = 0;
        v->dph[k] = 2 * M_PI * v->p.tones_hz[k] / v->fs;
        v->acc_re[k] = v->acc_im[k] = 0;
    }
    v->acc_n = 0;
    v->nbb = 0;
}

const sc_vitals_params *sc_vitals_get_params(const sc_vitals *v) { return &v->p; }
double sc_vitals_seconds(const sc_vitals *v) { return v->nbb / v->bb_rate; }

void sc_vitals_push(sc_vitals *v, const float *x, uint32_t n)
{
    const int nt = v->p.ntones;
    for (uint32_t i = 0; i < n; i++) {
        double xi = x[i];
        for (int k = 0; k < nt; k++) {
            v->acc_re[k] += xi * cos(v->ph[k]);
            v->acc_im[k] -= xi * sin(v->ph[k]);
            v->ph[k] += v->dph[k];
            if (v->ph[k] > 2 * M_PI) v->ph[k] -= 2 * M_PI;
        }
        if (++v->acc_n == v->D) {
            uint32_t j = (uint32_t)(v->nbb % BB_CAP);
            double g = 2.0 / v->D;                       /* |z| = tone amplitude */
            for (int k = 0; k < nt; k++) {
                v->bb_re[k][j] = (float)(v->acc_re[k] * g);
                v->bb_im[k][j] = (float)(v->acc_im[k] * g);
                v->acc_re[k] = v->acc_im[k] = 0;
            }
            v->acc_n = 0;
            v->nbb++;
        }
    }
}

/* parabolic peak interpolation on dB values; returns fractional offset in [-0.5, 0.5] */
static double parabola(double a, double b, double c)
{
    double d = a - 2 * b + c;
    return d == 0 ? 0 : clampd(0.5 * (a - c) / d, -0.5, 0.5);
}

static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

/* power spectrum of s[0..n) (Hann, zero padded) into v->pw[0..NFFT/2] */
static void spectrum(sc_vitals *v, const double *s, int n)
{
    for (int i = 0; i < NFFT; i++) { v->re[i] = 0; v->im[i] = 0; }
    for (int i = 0; i < n; i++) v->re[i] = s[i] * (0.5 - 0.5 * cos(2 * M_PI * (i + 0.5) / n));
    sc_fft_run(v->fft, v->re, v->im, 0);
    for (int i = 0; i <= NFFT / 2; i++) v->pw[i] = v->re[i] * v->re[i] + v->im[i] * v->im[i] + 1e-30;
}

/* median of pw over [f0, f1] Hz */
static double median_pw(sc_vitals *v, double f0, double f1)
{
    double df = v->an_rate / NFFT;
    int a = (int)ceil(f0 / df), b = (int)floor(f1 / df);
    if (b > NFFT / 2) b = NFFT / 2;
    if (b <= a) return 1e-30;
    int m = b - a + 1;
    /* reuse v->im as scratch (spectrum() is done with it) */
    for (int i = 0; i < m; i++) v->im[i] = v->pw[a + i];
    qsort(v->im, m, sizeof(double), cmp_d);
    return v->im[m / 2];
}

/* strongest bin in [f0, f1], skipping bins within excl_w of multiples (2..8) of excl_f. */
static double find_peak(sc_vitals *v, double f0, double f1, double excl_f, double excl_w, double *pk_pw)
{
    double df = v->an_rate / NFFT;
    int a = (int)ceil(f0 / df), b = (int)floor(f1 / df), best = -1;
    if (b > NFFT / 2 - 1) b = NFFT / 2 - 1;
    if (a < 1) a = 1;
    for (int i = a; i <= b; i++) {
        double f = i * df;
        int skip = 0;
        if (excl_f > 0)
            for (int m = 2; m <= 8; m++) if (fabs(f - m * excl_f) < excl_w) { skip = 1; break; }
        if (skip) continue;
        if (best < 0 || v->pw[i] > v->pw[best]) best = i;
    }
    if (best < 0) { *pk_pw = 1e-30; return 0; }
    double o = parabola(10 * log10(v->pw[best - 1]), 10 * log10(v->pw[best]), 10 * log10(v->pw[best + 1]));
    *pk_pw = v->pw[best];
    return (best + o) * df;
}

/* zero-phase band-pass of s[0..n) into out (FFT mask with raised-cosine edges) */
static void bandpass(sc_vitals *v, const double *s, int n, double lo, double hi, double gain, float *out)
{
    for (int i = 0; i < NFFT; i++) { v->re[i] = 0; v->im[i] = 0; }
    for (int i = 0; i < n; i++) v->re[i] = s[i];
    sc_fft_run(v->fft, v->re, v->im, 0);
    double df = v->an_rate / NFFT, edge = 0.05;
    for (int i = 0; i <= NFFT / 2; i++) {
        double f = i * df, g;
        if (f < lo - edge || f > hi + edge) g = 0;
        else if (f < lo) g = 0.5 - 0.5 * cos(M_PI * (f - (lo - edge)) / edge);
        else if (f > hi) g = 0.5 + 0.5 * cos(M_PI * (f - hi) / edge);
        else g = 1;
        v->re[i] *= g; v->im[i] *= g;
        if (i > 0 && i < NFFT / 2) { v->re[NFFT - i] *= g; v->im[NFFT - i] *= g; }
    }
    sc_fft_run(v->fft, v->re, v->im, 1);
    for (int i = 0; i < n; i++) out[i] = (float)(v->re[i] * gain);
}

/* Kasa circle fit to (zr, zi)[0..n); writes the unwrapped angle around the centre to ang and
   returns its robust span (95th - 5th percentile), radians. Returns 0 if the fit fails. */
static double arc_angle(sc_vitals *v, int n, double *ang, double *rel_resid)
{
    *rel_resid = 1;
    double mx = 0, my = 0;
    for (int i = 0; i < n; i++) { mx += v->zr[i]; my += v->zi[i]; }
    mx /= n; my /= n;
    /* normal equations for x^2+y^2 + D x + E y + F = 0 (centred coordinates) */
    double a[3][4] = {{0}};
    for (int i = 0; i < n; i++) {
        double x = v->zr[i] - mx, y = v->zi[i] - my, q = -(x * x + y * y), row[3] = { x, y, 1 };
        for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) a[r][c] += row[r] * row[c]; a[r][3] += row[r] * q; }
    }
    for (int c = 0; c < 3; c++) {           /* Gauss-Jordan with partial pivot */
        int p = c;
        for (int r = c + 1; r < 3; r++) if (fabs(a[r][c]) > fabs(a[p][c])) p = r;
        if (fabs(a[p][c]) < 1e-300) return 0;
        for (int j = 0; j < 4; j++) { double t = a[c][j]; a[c][j] = a[p][j]; a[p][j] = t; }
        for (int r = 0; r < 3; r++) if (r != c) {
            double f = a[r][c] / a[c][c];
            for (int j = c; j < 4; j++) a[r][j] -= f * a[c][j];
        }
    }
    double cx = mx - 0.5 * a[0][3] / a[0][0], cy = my - 0.5 * a[1][3] / a[1][1];
    double rad = sqrt(fmax(0, (cx - mx) * (cx - mx) + (cy - my) * (cy - my) - a[2][3] / a[2][2])), res = 0;
    for (int i = 0; i < n; i++) { double d = hypot(v->zr[i] - cx, v->zi[i] - cy) - rad; res += d * d; }
    *rel_resid = rad > 0 ? sqrt(res / n) / rad : 1;
    double prev = 0, off = 0;
    for (int i = 0; i < n; i++) {
        double t = atan2(v->zi[i] - cy, v->zr[i] - cx);
        if (i) { double d = t - prev; if (d > M_PI) off -= 2 * M_PI; else if (d < -M_PI) off += 2 * M_PI; }
        prev = t;
        ang[i] = t + off;
    }
    for (int i = 0; i < n; i++) v->cr[i] = ang[i];  /* scratch for percentiles */
    qsort(v->cr, n, sizeof(double), cmp_d);
    return v->cr[(int)(0.95 * (n - 1))] - v->cr[(int)(0.05 * (n - 1))];
}

int sc_vitals_analyze(sc_vitals *v, sc_vitals_result *r)
{
    memset(r, 0, sizeof *r);
    const int nt = v->p.ntones;
    uint64_t avail = v->nbb < BB_CAP ? v->nbb : BB_CAP;
    uint64_t want = (uint64_t)(v->p.window_s * v->bb_rate);
    if (want > avail) want = avail;
    int N = (int)(want / v->R);
    if (N > AN_MAX) N = AN_MAX;
    r->seconds = N / v->an_rate;
    r->raw = v->out_raw; r->breath = v->out_br; r->heart = v->out_hr; r->spec = v->out_spec;
    r->iq_re = v->out_iqr; r->iq_im = v->out_iqi;
    if (r->seconds < 8) return 0;
    uint64_t first = v->nbb - (uint64_t)N * v->R;
    const int H = (int)(v->p.baseline_s * v->an_rate / 2);

    for (int k = 0; k < nt; k++) {
        /* 1. decimate to analysis rate */
        double lev = 0;
        for (int i = 0; i < N; i++) {
            double a = 0, b = 0;
            for (uint32_t j = 0; j < v->R; j++) {
                uint32_t q = (uint32_t)((first + (uint64_t)i * v->R + j) % BB_CAP);
                a += v->bb_re[k][q]; b += v->bb_im[k][q];
            }
            v->zr[i] = a / v->R; v->zi[i] = b / v->R;
            lev += hypot(v->zr[i], v->zi[i]);
        }
        lev /= N;
        r->level_db[k] = 20 * log10(lev + 1e-12);
        /* 2. common rotation (clock drift) */
        double ar = 0, ai = 0;
        for (int i = 0; i + 1 < N; i++) {
            ar += v->zr[i + 1] * v->zr[i] + v->zi[i + 1] * v->zi[i];
            ai += v->zi[i + 1] * v->zr[i] - v->zr[i + 1] * v->zi[i];
        }
        double dphi = atan2(ai, ar);
        r->drift_ppm[k] = dphi * v->an_rate / (2 * M_PI * v->p.tones_hz[k]) * 1e6;
        for (int i = 0; i < N; i++) {
            double c = cos(-dphi * i), s = sin(-dphi * i);
            double a = v->zr[i] * c - v->zi[i] * s, b = v->zr[i] * s + v->zi[i] * c;
            v->zr[i] = a; v->zi[i] = b;
        }
        /* 2b. large motion (high tone, mm motion): the chest phasor turns a big arc or several
           turns. Fit a circle to z (centre = static echoes) and use the unwrapped angle around
           it, which is the true path-length phase. */
        double resid, span = arc_angle(v, N, v->ang, &resid);
        int use_angle = span > 1.2 && resid < 0.2;   /* real arcs fit to < 0.05, noise ~0.4 */
        /* 3. baseline: centred moving average (prefix sums in cr/ci) */
        double sr = 0, si = 0;
        for (int i = 0; i < N; i++) { sr += v->zr[i]; si += v->zi[i]; v->cr[i] = sr; v->ci[i] = si; }
        for (int i = 0; i < N; i++) {
            int a = i - H < 0 ? 0 : i - H, b = i + H >= N ? N - 1 : i + H;
            double m = b - a + 1;
            double pr = v->cr[b] - (a ? v->cr[a - 1] : 0), pi = v->ci[b] - (a ? v->ci[a - 1] : 0);
            v->br[i] = pr / m; v->bi[i] = pi / m;
        }
        /* w = z / b - 1, stored back in zr/zi */
        double mr = 0, mi = 0;
        for (int i = 0; i < N; i++) {
            double d = v->br[i] * v->br[i] + v->bi[i] * v->bi[i] + 1e-24;
            double a = (v->zr[i] * v->br[i] + v->zi[i] * v->bi[i]) / d - 1;
            double b = (v->zi[i] * v->br[i] - v->zr[i] * v->bi[i]) / d;
            v->zr[i] = a; v->zi[i] = b; mr += a; mi += b;
        }
        mr /= N; mi /= N;
        double cxx = 0, cyy = 0, cxy = 0;
        for (int i = 0; i < N; i++) {
            v->zr[i] -= mr; v->zi[i] -= mi;
            cxx += v->zr[i] * v->zr[i]; cyy += v->zi[i] * v->zi[i]; cxy += v->zr[i] * v->zi[i];
        }
        r->mod_db[k] = 10 * log10((cxx + cyy) / N + 1e-30);
        /* phase of the total tone is arg(1 + w) ~ Im(w) */
        double phase_rms = sqrt(cyy / N) * 1000;
        /* 4. PCA projection + linear detrend */
        double th = 0.5 * atan2(2 * cxy, cxx - cyy), ct = cos(th), st = sin(th);
        double *s = v->s[k];
        double sx = 0, sxx = 0, sy = 0, sxy = 0;
        for (int i = 0; i < N; i++) {
            s[i] = v->zr[i] * ct + v->zi[i] * st;
            sx += i; sxx += (double)i * i; sy += s[i]; sxy += i * s[i];
        }
        double den = N * sxx - sx * sx;
        double slope = den != 0 ? (N * sxy - sx * sy) / den : 0, icpt = (sy - slope * sx) / N;
        for (int i = 0; i < N; i++) s[i] -= icpt + slope * i;
        r->method[k] = use_angle;
        r->depth_mm[k] = use_angle ? span * (343.0 / v->p.tones_hz[k]) / (4 * M_PI) * 1000 : 0;
        if (use_angle) {
            sx = sy = sxy = 0;
            for (int i = 0; i < N; i++) { sx += i; sy += v->ang[i]; sxy += i * v->ang[i]; }
            slope = den != 0 ? (N * sxy - sx * sy) / den : 0; icpt = (sy - slope * sx) / N;
            double e = 0;
            for (int i = 0; i < N; i++) { s[i] = v->ang[i] - icpt - slope * i; e += s[i] * s[i]; }
            phase_rms = sqrt(e / N) * 1000;
        }
        /* 5. breathing SNR */
        spectrum(v, s, N);
        double pk, f = find_peak(v, v->p.br_lo, v->p.br_hi, 0, 0, &pk);
        double med = median_pw(v, 0.05, 4.0);
        r->snr_db[k] = 10 * log10(pk / med);
        if (k == 0 || r->snr_db[k] > r->snr_db[r->best]) {
            r->best = k; r->breath_bpm = f * 60; r->breath_snr_db = r->snr_db[k]; r->phase_mrad = phase_rms;
        }
        /* keep I/Q of this tone if it is the best so far */
        if (r->best == k) {
            int m = N < IQ_MAX ? N : IQ_MAX;
            r->iq_n = m;
            for (int i = 0; i < m; i++) { v->out_iqr[i] = (float)v->zr[N - m + i]; v->out_iqi[i] = (float)v->zi[N - m + i]; }
        }
    }

    /* results from the best tone */
    const double *s = v->s[r->best];
    r->valid = 1;
    r->breathing = r->breath_snr_db >= v->p.detect_db;
    spectrum(v, s, N);
    double pmax = 0;
    for (int i = 0; i <= NFFT / 2; i++) if (v->pw[i] > pmax) pmax = v->pw[i];
    double df = v->an_rate / NFFT;
    for (int i = 0; i < SC_VT_SPEC_N; i++) {
        double fi = SC_VT_SPEC_MAX_HZ * i / (SC_VT_SPEC_N - 1) / df;
        int j = (int)fi; double t = fi - j;
        double p = v->pw[j] * (1 - t) + v->pw[j + 1] * t;
        v->out_spec[i] = (float)(10 * log10(p / pmax));
    }
    double pk, fh = find_peak(v, v->p.hr_lo, v->p.hr_hi, r->breathing ? r->breath_bpm / 60 : 0, 0.06, &pk);
    r->heart_bpm = fh * 60;
    r->heart_snr_db = 10 * log10(pk / median_pw(v, 0.05, 4.0));
    r->heart_found = r->heart_snr_db >= v->p.detect_db;

    /* traces */
    double smax = 1e-30;
    for (int i = 0; i < N; i++) if (fabs(s[i]) > smax) smax = fabs(s[i]);
    for (int i = 0; i < N; i++) v->out_raw[i] = (float)(s[i] / smax);
    bandpass(v, s, N, v->p.br_lo, v->p.br_hi, 1 / smax, v->out_br);
    bandpass(v, s, N, v->p.hr_lo, v->p.hr_hi, 4 / smax, v->out_hr);
    r->ntrace = N;

    /* motion: rms of the last 2 s vs median rms of 2 s blocks */
    int B = (int)(2 * v->an_rate), nb = N / B;
    if (nb >= 3) {
        double *blk = v->re;   /* scratch */
        for (int b = 0; b < nb; b++) {
            double e = 0;
            for (int i = 0; i < B; i++) { double x = s[N - (b + 1) * B + i]; e += x * x; }
            blk[b] = sqrt(e / B);
        }
        double last = blk[0];
        qsort(blk, nb, sizeof(double), cmp_d);
        r->motion = last / (4 * blk[nb / 2] + 1e-30);
    }
    return 0;
}

void sc_vitals_gen_tones(const sc_vitals_params *p, double fs, double amp, double *phase, float *out, uint32_t n)
{
    int nt = p->ntones < 1 ? 1 : p->ntones > SC_VT_MAX_TONES ? SC_VT_MAX_TONES : p->ntones;
    double a = amp / nt;
    for (uint32_t i = 0; i < n; i++) {
        double y = 0;
        for (int k = 0; k < nt; k++) {
            y += a * sin(phase[k]);
            phase[k] += 2 * M_PI * p->tones_hz[k] / fs;
            if (phase[k] > 2 * M_PI) phase[k] -= 2 * M_PI;
        }
        out[i] = (float)y;
    }
}

sc_vitals_sim sc_vitals_sim_defaults(double fs)
{
    sc_vitals_sim s;
    memset(&s, 0, sizeof s);
    s.sample_rate = fs;
    s.direct_amp = 0.5;
    s.chest_amp = 0.005;      /* -40 dB re direct */
    s.range_m = 1.0;
    s.breath_hz = 0.25; s.breath_mm = 5;
    s.heart_hz = 1.2; s.heart_mm = 0.3;
    s.noise_rms = 0.002;
    s.drift_ppm = 0;
    s.c = 343;
    s.rng = 12345;
    return s;
}

static double gauss(uint32_t *st)
{
    double u, w;
    *st = *st * 1664525u + 1013904223u; u = ((*st >> 8) + 0.5) / 16777216.0;
    *st = *st * 1664525u + 1013904223u; w = ((*st >> 8) + 0.5) / 16777216.0;
    return sqrt(-2 * log(u)) * cos(2 * M_PI * w);
}

void sc_vitals_sim_run(sc_vitals_sim *s, const sc_vitals_params *p, double amp, float *out, uint32_t n)
{
    int nt = p->ntones < 1 ? 1 : p->ntones > SC_VT_MAX_TONES ? SC_VT_MAX_TONES : p->ntones;
    double a = amp / nt, scale = 1 + s->drift_ppm * 1e-6;
    for (uint32_t i = 0; i < n; i++, s->n++) {
        double t = s->n / s->sample_rate;
        double x = s->breath_mm * 1e-3 * sin(2 * M_PI * s->breath_hz * t)
                 + s->heart_mm * 1e-3 * sin(2 * M_PI * s->heart_hz * t);
        double tau = 2 * (s->range_m + x) / s->c;
        double y = 0;
        for (int k = 0; k < nt; k++) {
            double w = 2 * M_PI * p->tones_hz[k] * scale;
            y += a * s->direct_amp * sin(w * t + 1.3 * (k + 1));
            y += a * s->chest_amp * sin(w * (t - tau));
        }
        out[i] = (float)(y + s->noise_rms * gauss(&s->rng));
    }
}
