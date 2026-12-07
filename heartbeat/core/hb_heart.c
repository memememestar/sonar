#include "hb_heart.h"
#include "sc_dsp.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define NFFT    4096
#define AN_RATE HB_RATE
#define BB_CAP  (int)(70 * HB_RATE)      /* stored baseband per tone, 70 s */
#define WMAX    HB_MAX_TRACE

typedef struct { double bpm_spec, bpm_acf, snr_db, acf; } est;

struct hb {
    hb_params p;
    double fs;
    uint32_t D;                                  /* fs -> HB_RATE decimation */
    double ph[SC_VT_MAX_TONES], dph[SC_VT_MAX_TONES];
    double acc_re[SC_VT_MAX_TONES], acc_im[SC_VT_MAX_TONES];
    uint32_t acc_n;
    float *bb_re[SC_VT_MAX_TONES], *bb_im[SC_VT_MAX_TONES];
    uint64_t nbb;
    sc_fft *fft;
    double re[NFFT], im[NFFT], pw[NFFT / 2 + 1];
    double zr[WMAX], zi[WMAX], d[WMAX], x[WMAX], bp[WMAX];
};

hb_params hb_defaults(void)
{
    hb_params p;
    memset(&p, 0, sizeof p);
    p.ntones = 2;
    p.tones_hz[0] = 16000; p.tones_hz[1] = 16500;   /* MacBook Air speaker: -41 dBFS at 16 kHz, -57 at 18 kHz (measured) */
    p.window_s = 20;
    p.hr_lo = 0.75; p.hr_hi = 3.0;
    p.good_db = 14; p.weak_db = 10; p.agree_bpm = 6;
    return p;
}

sc_vitals_params hb_tone_params(const hb_params *p)
{
    sc_vitals_params vp = sc_vitals_defaults();
    vp.ntones = p->ntones;
    for (int k = 0; k < p->ntones; k++) vp.tones_hz[k] = p->tones_hz[k];
    return vp;
}

hb *hb_create(double fs, const hb_params *pin)
{
    if (fs < 8000) return NULL;
    hb *h = calloc(1, sizeof *h);
    if (!h) return NULL;
    h->p = pin ? *pin : hb_defaults();
    if (h->p.ntones < 1) h->p.ntones = 1;
    if (h->p.ntones > SC_VT_MAX_TONES) h->p.ntones = SC_VT_MAX_TONES;
    if (h->p.window_s < 10) h->p.window_s = 10;
    if (h->p.window_s > WMAX / HB_RATE) h->p.window_s = WMAX / HB_RATE;
    h->fs = fs;
    h->D = (uint32_t)lround(fs / HB_RATE);
    for (int k = 0; k < h->p.ntones; k++) {
        h->dph[k] = 2 * M_PI * h->p.tones_hz[k] / fs;
        h->bb_re[k] = calloc(BB_CAP, sizeof(float));
        h->bb_im[k] = calloc(BB_CAP, sizeof(float));
        if (!h->bb_re[k] || !h->bb_im[k]) { hb_destroy(h); return NULL; }
    }
    h->fft = sc_fft_create(NFFT);
    if (!h->fft) { hb_destroy(h); return NULL; }
    return h;
}

void hb_destroy(hb *h)
{
    if (!h) return;
    for (int k = 0; k < SC_VT_MAX_TONES; k++) { free(h->bb_re[k]); free(h->bb_im[k]); }
    sc_fft_destroy(h->fft);
    free(h);
}

void hb_reset(hb *h)
{
    h->nbb = 0; h->acc_n = 0;
    for (int k = 0; k < h->p.ntones; k++) { h->ph[k] = 0; h->acc_re[k] = h->acc_im[k] = 0; }
}

/* I/Q demodulation: mix each tone down to 0 Hz and average blocks of D samples (boxcar, nulls at
   multiples of HB_RATE, so tones spaced by a multiple of 50 Hz do not leak into each other) */
void hb_push(hb *h, const float *x, uint32_t n)
{
    const int nt = h->p.ntones;
    for (uint32_t i = 0; i < n; i++) {
        for (int k = 0; k < nt; k++) {
            h->acc_re[k] += x[i] * cos(h->ph[k]);
            h->acc_im[k] -= x[i] * sin(h->ph[k]);
            h->ph[k] += h->dph[k];
            if (h->ph[k] > 2 * M_PI) h->ph[k] -= 2 * M_PI;
        }
        if (++h->acc_n == h->D) {
            uint32_t q = (uint32_t)(h->nbb % BB_CAP);
            for (int k = 0; k < nt; k++) {
                h->bb_re[k][q] = (float)(2 * h->acc_re[k] / h->D);
                h->bb_im[k][q] = (float)(2 * h->acc_im[k] / h->D);
                h->acc_re[k] = h->acc_im[k] = 0;
            }
            h->acc_n = 0;
            h->nbb++;
        }
    }
}

double hb_seconds(const hb *h) { return h->nbb / HB_RATE; }

static double parabola(double a, double b, double c)
{
    double d = a - 2 * b + c;
    return d != 0 ? 0.5 * (a - c) / d : 0;
}
static int cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

/* Hann-windowed power spectrum of x[0..n) into h->pw */
static void spectrum(hb *h, const double *x, int n)
{
    for (int i = 0; i < NFFT; i++) { h->re[i] = i < n ? x[i] * (0.5 - 0.5 * cos(2 * M_PI * i / (n - 1))) : 0; h->im[i] = 0; }
    sc_fft_run(h->fft, h->re, h->im, 0);
    for (int i = 0; i <= NFFT / 2; i++) h->pw[i] = h->re[i] * h->re[i] + h->im[i] * h->im[i] + 1e-30;
}

/* zero-phase band-pass via FFT mask with 0.15 Hz raised-cosine edges */
static void bandpass(hb *h, const double *x, int n, double lo, double hi, double *out)
{
    for (int i = 0; i < NFFT; i++) { h->re[i] = i < n ? x[i] : 0; h->im[i] = 0; }
    sc_fft_run(h->fft, h->re, h->im, 0);
    const double df = AN_RATE / NFFT, e = 0.15;
    for (int i = 0; i <= NFFT / 2; i++) {
        double f = i * df, g;
        if (f < lo - e || f > hi + e) g = 0;
        else if (f < lo) g = 0.5 - 0.5 * cos(M_PI * (f - lo + e) / e);
        else if (f > hi) g = 0.5 - 0.5 * cos(M_PI * (hi + e - f) / e);
        else g = 1;
        h->re[i] *= g; h->im[i] *= g;
        if (i && i < NFFT / 2) { h->re[NFFT - i] *= g; h->im[NFFT - i] *= g; }
    }
    sc_fft_run(h->fft, h->re, h->im, 1);
    for (int i = 0; i < n; i++) out[i] = h->re[i];
}


/* least-squares fit of offset + slope + sin/cos at k*f (k = 1..K) to x; returns the fitted energy, writes the fit to
   fit[] if not NULL. Small dense normal equations solved by Gaussian elimination. */
#define BK 6
static double harm_fit(const double *x, int n, double f, double *fit)
{
    enum { M = 2 * BK + 2 };
    double A[M][M + 1], b[M];
    memset(A, 0, sizeof A);
    for (int i = 0; i < n; i++) {
        double t = i / AN_RATE;
        for (int k = 0; k < BK; k++) { b[2 * k] = cos(2 * M_PI * (k + 1) * f * t); b[2 * k + 1] = sin(2 * M_PI * (k + 1) * f * t); }
        b[M - 2] = 1; b[M - 1] = (double)i / n;
        for (int r = 0; r < M; r++) { for (int c = 0; c < M; c++) A[r][c] += b[r] * b[c]; A[r][M] += b[r] * x[i]; }
    }
    for (int r = 0; r < M; r++) A[r][r] += 1e-9 * n;
    for (int c = 0; c < M; c++) {
        int pv = c;
        for (int r = c + 1; r < M; r++) if (fabs(A[r][c]) > fabs(A[pv][c])) pv = r;
        for (int j = 0; j <= M; j++) { double t = A[c][j]; A[c][j] = A[pv][j]; A[pv][j] = t; }
        for (int r = 0; r < M; r++) if (r != c) {
            double q = A[r][c] / A[c][c];
            for (int j = c; j <= M; j++) A[r][j] -= q * A[c][j];
        }
    }
    double e = 0;
    for (int i = 0; i < n; i++) {
        double t = i / AN_RATE, y = 0;
        for (int k = 0; k < BK; k++) { b[2 * k] = cos(2 * M_PI * (k + 1) * f * t); b[2 * k + 1] = sin(2 * M_PI * (k + 1) * f * t); }
        b[M - 2] = 1; b[M - 1] = (double)i / n;
        for (int j = 0; j < M; j++) y += A[j][M] / A[j][j] * b[j];
        if (fit) fit[i] = y;
        e += y * y;
    }
    return e;
}

/* heart rate from a displacement signal d[0..n) at HB_RATE; fb = breathing frequency or 0 */
static est estimate(hb *h, const double *d, int n, double fb)
{
    est e = { 0, 0, -99, 0 };
    double *x = h->x, m = 0;
    for (int i = 0; i < n; i++) m += d[i];
    m /= n;
    for (int i = 0; i < n; i++) x[i] = d[i] - m;
    /* 0. remove breathing: fit breathing fundamental + 5 harmonics (frequency refined) and
          subtract it. Breathing moves the chest ~20x more than the heart and is never a perfect
          sinusoid, so its harmonics land in the heart band.
          (Earlier versions then took the velocity, the first difference. On real recordings from
          a MacBook that amplified noise above 3 Hz and lost the heartbeat completely, so the
          displacement itself is used now.) */
    if (fb > 0) {
        double bf = fb, be = -1;
        for (double f = fb - 0.03; f <= fb + 0.03; f += 0.002) {
            double en = harm_fit(x, n, f, NULL);
            if (en > be) { be = en; bf = f; }
        }
        for (double st = 0.001; st > 1e-5; st *= 0.5) {   /* refine */
            double el = harm_fit(x, n, bf - st, NULL), er = harm_fit(x, n, bf + st, NULL);
            if (el > be) { be = el; bf -= st; } else if (er > be) { be = er; bf += st; }
        }
        harm_fit(x, n, bf, h->bp);
        for (int i = 0; i < n; i++) x[i] -= h->bp[i];
    }
    /* 1. spectrum: peak search on P(f) + P(2f)/2. A heartbeat is a pulse, so it has a 2nd
       harmonic; adding half of it keeps us on the beat rate rather than twice it. Only true local
       maxima count, so leakage at the band edge (from breathing and posture drift) is ignored. */
    spectrum(h, x, n);
    const double df = AN_RATE / NFFT;
    int a = (int)ceil(h->p.hr_lo / df), b = (int)floor(h->p.hr_hi / df), best = -1;
    double bs = 0;
    for (int i = a; i <= b; i++) {
        if (h->pw[i] < h->pw[i - 1] || h->pw[i] < h->pw[i + 1]) continue;
        double s = h->pw[i] + 0.5 * h->pw[2 * i];
        if (best < 0 || s > bs) { bs = s; best = i; }
    }
    if (best < 1) return e;
    double o = parabola(log(h->pw[best - 1]), log(h->pw[best]), log(h->pw[best + 1]));
    e.bpm_spec = (best + o) * df * 60;
    /* SNR: the same sum at the peak vs the same sum of median bins of the heart band */
    int m0 = (int)(h->p.hr_lo / df), m1 = (int)(h->p.hr_hi / df), nm = m1 - m0 + 1;
    double *tmp = h->re;   /* scratch */
    for (int i = 0; i < nm; i++) tmp[i] = h->pw[m0 + i];
    qsort(tmp, nm, sizeof(double), cmp_d);
    e.snr_db = 10 * log10(bs / (1.5 * tmp[nm / 2]));
    /* 2. autocorrelation of the heart band (up to 3.5 Hz) */
    bandpass(h, x, n, h->p.hr_lo, 3.5, h->bp);
    double r0 = 0;
    for (int i = 0; i < n; i++) r0 += h->bp[i] * h->bp[i];
    int l0 = (int)ceil(AN_RATE / h->p.hr_hi), l1 = (int)ceil(AN_RATE / h->p.hr_lo);
    if (l1 > 254) l1 = 254;
    if (l1 >= n / 2) l1 = n / 2 - 1;
    double ac[256] = { 0 }, amax = -1;
    for (int L = l0 - 1; L <= l1 + 1; L++) {
        double s = 0;
        for (int i = 0; i + L < n; i++) s += h->bp[i] * h->bp[i + L];
        ac[L] = s / (r0 + 1e-30) * n / (n - L);   /* unbiased */
    }
    for (int L = l0; L <= l1; L++) if (ac[L] > amax) amax = ac[L];
    /* first local maximum that reaches 80 % of the best: avoids picking 2x the period */
    int bl = -1;
    for (int L = l0; L <= l1; L++)
        if (ac[L] >= ac[L - 1] && ac[L] >= ac[L + 1] && ac[L] >= 0.8 * amax) { bl = L; break; }
    if (bl > 0) {
        double lo = bl + parabola(ac[bl - 1], ac[bl], ac[bl + 1]);
        e.bpm_acf = 60 * AN_RATE / lo;
        e.acf = ac[bl] < 0 ? 0 : ac[bl] > 1 ? 1 : ac[bl];
    }
    return e;
}

/* Algebraic (Kasa) circle fit to points (x, y): returns radius, centre in *cx, *cy, and the rms
   distance error relative to the radius in *rel. */
static double circle_fit(const double *x, const double *y, int n, double *cx, double *cy, double *rel)
{
    double S[3][4] = { { 0 } };
    for (int i = 0; i < n; i++) {
        double v[3] = { x[i], y[i], 1 }, w = -(x[i] * x[i] + y[i] * y[i]);
        for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) S[r][c] += v[r] * v[c]; S[r][3] += v[r] * w; }
    }
    for (int c = 0; c < 3; c++) {          /* Gauss-Jordan */
        int pv = c;
        for (int r = c + 1; r < 3; r++) if (fabs(S[r][c]) > fabs(S[pv][c])) pv = r;
        for (int j = 0; j < 4; j++) { double t = S[c][j]; S[c][j] = S[pv][j]; S[pv][j] = t; }
        if (fabs(S[c][c]) < 1e-300) { *rel = 1e9; return 0; }
        for (int r = 0; r < 3; r++) if (r != c) { double q = S[r][c] / S[c][c]; for (int j = c; j < 4; j++) S[r][j] -= q * S[c][j]; }
    }
    double D = S[0][3] / S[0][0], E = S[1][3] / S[1][1], F = S[2][3] / S[2][2];
    *cx = -D / 2; *cy = -E / 2;
    double R2 = *cx * *cx + *cy * *cy - F;
    if (!(R2 > 0)) { *rel = 1e9; return 0; }
    double R = sqrt(R2), e = 0;
    for (int i = 0; i < n; i++) { double q = hypot(x[i] - *cx, y[i] - *cy) - R; e += q * q; }
    *rel = sqrt(e / n) / R;
    return R;
}

/* de-rotate h->zr/zi by -dphi per sample into h->x/h->bp, remove the mean, fit a circle */
static double derotate_fit(hb *h, int n, double dphi, double *cx, double *cy, double *rel)
{
    double mr = 0, mi = 0, c = cos(-dphi), s = sin(-dphi), wr = 1, wi = 0;
    for (int i = 0; i < n; i++) {
        h->x[i] = h->zr[i] * wr - h->zi[i] * wi; h->bp[i] = h->zr[i] * wi + h->zi[i] * wr;
        mr += h->x[i]; mi += h->bp[i];
        double t = wr * c - wi * s; wi = wr * s + wi * c; wr = t;
        if ((i & 255) == 255) { double m = hypot(wr, wi); wr /= m; wi /= m; }
    }
    mr /= n; mi /= n;
    for (int i = 0; i < n; i++) { h->x[i] -= mr; h->bp[i] -= mi; }
    return circle_fit(h->x, h->bp, n, cx, cy, rel);
}

/* chest displacement for tone k over the last n points: true phase (mm) or a linear proxy */
static void displacement(hb *h, int k, int n, hb_result *r)
{
    uint64_t first = h->nbb - (uint64_t)n;
    double *zr = h->zr, *zi = h->zi, *d = h->d, lev = 0;
    for (int i = 0; i < n; i++) {
        uint32_t q = (uint32_t)((first + i) % BB_CAP);
        zr[i] = h->bb_re[k][q]; zi[i] = h->bb_im[k][q];
        lev += hypot(zr[i], zi[i]);
    }
    r->level_db = 20 * log10(lev / n + 1e-12);
    /* 1. clock drift (Mac speaker vs iPhone mic): the strong static echo rotates slowly; measure
          the average rotation and undo it */
    double ar = 0, ai = 0;
    for (int i = 0; i + 1 < n; i++) {
        ar += zr[i + 1] * zr[i] + zi[i + 1] * zi[i];
        ai += zi[i + 1] * zr[i] - zr[i + 1] * zi[i];
    }
    double dphi = atan2(ai, ar);
    /* the chest echo biases that estimate a little, and even 0.02 ppm left over turns the strong
       static echo enough to spoil the circle below. Drift rotates static and chest echo together,
       so the right correction is the one that makes the points the best circle: refine it. */
    double cx, cy, rel, R = derotate_fit(h, n, dphi, &cx, &cy, &rel);
    if (R > 0 && rel < 0.5) {
        double best = dphi, brel = rel;
        for (int j = -40; j <= 40; j++) {            /* +-1e-3 rad/sample, ~ +-0.4 ppm at 18 kHz */
            double dd = dphi + j * 2.5e-5, c1, c2, r1;
            if (derotate_fit(h, n, dd, &c1, &c2, &r1) > 0 && r1 < brel) { brel = r1; best = dd; }
        }
        for (double st = 1.25e-5; st > 1e-10; st *= 0.5) {
            double c1, c2, r1, r2;
            if (derotate_fit(h, n, best - st, &c1, &c2, &r1) > 0 && r1 < brel) { brel = r1; best -= st; }
            else if (derotate_fit(h, n, best + st, &c1, &c2, &r2) > 0 && r2 < brel) { brel = r2; best += st; }
        }
        /* only trust it if a clean circle came out that is the chest arc, i.e. smaller than the
           static echo (a wrong drift turns the static echo itself into a big, clean arc) */
        double c1, c2, r1, Rb = derotate_fit(h, n, best, &c1, &c2, &r1);
        if (brel < 0.15 && Rb < 0.5 * lev / n) dphi = best;
    }
    R = derotate_fit(h, n, dphi, &cx, &cy, &rel);
    r->drift_ppm = dphi * HB_RATE / (2 * M_PI * h->p.tones_hz[k]) * 1e6;
    zr = h->x; zi = h->bp;    /* de-rotated, mean-removed copy */
    /* 2. received tone = static echoes (constant) + chest echo, whose phase follows the chest:
          phi = 4*pi*x/lambda. The chest echo traces an arc of a circle around the static part.
          Large arc: the unwrapped angle around the circle's centre = exact phase. */
    double prev = 0, off = 0, amin = 1e30, amax = -1e30;
    for (int i = 0; i < n && R > 0; i++) {
        double a = atan2(zi[i] - cy, zr[i] - cx);
        if (i) { while (a + off - prev > M_PI) off -= 2 * M_PI; while (a + off - prev < -M_PI) off += 2 * M_PI; }
        prev = a + off; d[i] = prev;
        if (prev < amin) amin = prev;
        if (prev > amax) amax = prev;
    }
    double span = R > 0 ? amax - amin : 0;
    if (R > 0 && rel < 0.15 && span > 0.5) {
        const double lam_mm = 343.0 / h->p.tones_hz[k] * 1000;
        for (int i = 0; i < n; i++) d[i] *= lam_mm / (4 * M_PI);
        r->phase_mode = 1;
        r->breath_mm = span * lam_mm / (4 * M_PI);
        return;
    }
    /* small arc: it is nearly a straight line; project onto its main direction (linear in x) */
    double cxx = 0, cyy = 0, cxy = 0;
    for (int i = 0; i < n; i++) { cxx += zr[i] * zr[i]; cyy += zi[i] * zi[i]; cxy += zr[i] * zi[i]; }
    double th = 0.5 * atan2(2 * cxy, cxx - cyy), ct = cos(th), st = sin(th);
    for (int i = 0; i < n; i++) d[i] = zr[i] * ct + zi[i] * st;
    r->phase_mode = 0;
    r->breath_mm = 0;
}

int hb_analyze(hb *h, hb_result *r)
{
    memset(r, 0, sizeof *r);
    uint64_t avail = h->nbb < (uint64_t)BB_CAP ? h->nbb : (uint64_t)BB_CAP;
    int n = (int)(h->p.window_s * HB_RATE);
    if ((uint64_t)n > avail) n = (int)avail;
    r->seconds = n / HB_RATE;
    if (r->seconds < 10) return 0;
    double best_snr = -1e9;
    const double df = AN_RATE / NFFT;
    for (int k = 0; k < h->p.ntones; k++) {
        hb_result t;
        memset(&t, 0, sizeof t);
        displacement(h, k, n, &t);
        /* breathing: spectrum peak 0.1-0.6 Hz vs median 0.05-5 Hz */
        spectrum(h, h->d, n);
        int a = (int)ceil(0.1 / df), b = (int)(0.6 / df), bi = a;
        for (int i = a; i <= b; i++) if (h->pw[i] > h->pw[bi]) bi = i;
        double fb = (bi + parabola(log(h->pw[bi - 1]), log(h->pw[bi]), log(h->pw[bi + 1]))) * df;
        int m0 = (int)(0.05 / df), m1 = (int)(5.0 / df), nm = m1 - m0 + 1;
        for (int i = 0; i < nm; i++) h->re[i] = h->pw[m0 + i];
        qsort(h->re, nm, sizeof(double), cmp_d);
        t.breathing = 10 * log10(h->pw[bi] / h->re[nm / 2]) >= 12;
        t.breath_bpm = fb * 60;
        if (!t.breathing) t.breath_mm = 0;
        /* motion: rms of the last 2 s of velocity vs the median of 2 s blocks */
        {
            int B = (int)(2 * HB_RATE), nb = n / B;
            for (int bb = 0; bb < nb; bb++) {
                double e = 0;
                for (int i = 1; i < B; i++) { double v = h->d[n - (bb + 1) * B + i] - h->d[n - (bb + 1) * B + i - 1]; e += v * v; }
                h->re[bb] = sqrt(e / B);
            }
            double last = h->re[0];
            qsort(h->re, nb, sizeof(double), cmp_d);
            t.motion = last > 4 * h->re[nb / 2];
        }
        est e = estimate(h, h->d, n, t.breathing ? fb : 0);
        if (e.snr_db <= best_snr) continue;
        best_snr = e.snr_db;
        t.valid = 1; t.seconds = r->seconds;
        t.tone = k; t.tone_hz = h->p.tones_hz[k];
        t.bpm_spec = e.bpm_spec; t.bpm_acf = e.bpm_acf; t.snr_db = e.snr_db; t.acf = e.acf;
        *r = t;
        /* h->pw still holds this tone's velocity spectrum (from estimate) */
        {
            double pmax = 1e-30;
            int top = (int)(HB_SPEC_MAX_HZ / df) + 1;
            for (int i = (int)(0.5 / df); i <= top; i++) if (h->pw[i] > pmax) pmax = h->pw[i];
            for (int i = 0; i < HB_SPEC_N; i++) {
                double fi = HB_SPEC_MAX_HZ * i / (HB_SPEC_N - 1) / df;
                int j = (int)fi; double u = fi - j;
                double pv = h->pw[j] * (1 - u) + h->pw[j + 1] * u;
                r->spec[i] = (float)(10 * log10(pv / pmax));
            }
        }
        /* pulse trace for display: h->bp holds this tone's band-passed velocity */
        double mx = 1e-30;
        for (int i = 0; i < n; i++) if (fabs(h->bp[i]) > mx) mx = fabs(h->bp[i]);
        for (int i = 0; i < n; i++) r->pulse[i] = (float)(h->bp[i] / mx);
        r->ntrace = n;
    }
    if (!r->valid) return 0;
    /* the autocorrelation can lock onto half the period when the 2nd harmonic dominates
       (e.g. the fundamental fell on a breathing harmonic and was removed with it) */
    if (r->bpm_acf > 0 && fabs(r->bpm_acf / 2 - r->bpm_spec) <= h->p.agree_bpm) r->bpm_acf /= 2;
    /* ...and the spectrum can pick the 2nd harmonic for the same reason */
    if (r->bpm_acf > 0 && fabs(r->bpm_spec / 2 - r->bpm_acf) <= h->p.agree_bpm) r->bpm_spec /= 2;
    int agree = r->bpm_acf > 0 && fabs(r->bpm_spec - r->bpm_acf) <= h->p.agree_bpm;
    if (r->snr_db >= h->p.good_db && agree && r->acf >= 0.4 && !r->motion) r->quality = HB_GOOD;
    else if (r->snr_db >= h->p.weak_db && agree && r->acf >= 0.25) r->quality = HB_WEAK;
    else r->quality = HB_NONE;
    r->bpm = r->quality ? 0.5 * (r->bpm_spec + r->bpm_acf) : 0;
    return 0;
}

/* ---- synthetic patient ---- */
hb_sim hb_sim_defaults(double fs)
{
    hb_sim s;
    memset(&s, 0, sizeof s);
    s.sample_rate = fs;
    s.direct_amp = 0.5;
    s.chest_amp = 0.05;       /* -20 dB re static: chest 20-40 cm away */
    s.range_m = 0.3;
    s.breath_hz = 0.25; s.breath_mm = 4;
    s.heart_bpm = 72; s.heart_mm = 0.2;
    s.jitter = 0.03;
    s.noise_rms = 0.002;
    s.drift_ppm = 0;
    s.c = 343;
    s.rng = 4321;
    s.next_beat = 0.3; s.last_beat = -10;
    return s;
}

static double uni(uint32_t *st) { *st = *st * 1664525u + 1013904223u; return ((*st >> 8) + 0.5) / 16777216.0; }
static double gauss(uint32_t *st) { double u = uni(st), w = uni(st); return sqrt(-2 * log(u)) * cos(2 * M_PI * w); }

void hb_sim_run(hb_sim *s, const hb_params *p, double amp, float *out, uint32_t n)
{
    int nt = p->ntones < 1 ? 1 : p->ntones > SC_VT_MAX_TONES ? SC_VT_MAX_TONES : p->ntones;
    double a = amp / nt, scale = 1 + s->drift_ppm * 1e-6;
    for (uint32_t i = 0; i < n; i++, s->n++) {
        double t = s->n / s->sample_rate;
        if (t >= s->next_beat && s->heart_bpm > 0) {
            s->last_beat = s->next_beat;
            s->next_beat += 60 / s->heart_bpm * (1 + s->jitter * gauss(&s->rng));
        }
        /* heartbeat: a fast outward push (~80 ms) and slower return, each beat */
        double tb = t - s->last_beat, beat = 0;
        if (tb >= 0 && tb < 0.6) beat = (tb / 0.08) * exp(1 - tb / 0.08);
        double x = s->breath_mm * 1e-3 * sin(2 * M_PI * s->breath_hz * t) + s->heart_mm * 1e-3 * beat;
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
