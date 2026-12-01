/* Unit tests for the VNA and SAR code (no audio hardware). Run: ctest, or ./test_sar */
#include "sc_dsp.h"
#include "sc_sar.h"
#include "sc_vna.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); } else printf("ok   "); printf(__VA_ARGS__); printf("\n"); } while (0)

/* rx = sum of delayed, scaled copies of ref (exact fractional delays via FFT) */
static void make_rx(const float *ref, uint32_t n, double sr, int np, const double *tau, const double *amp, float *rx)
{
    int N = 1; while ((uint32_t)N < n) N <<= 1;
    sc_fft *f = sc_fft_create(N);
    double *r = calloc(N, sizeof(double)), *i = calloc(N, sizeof(double));
    for (uint32_t k = 0; k < n; k++) r[k] = ref[k];
    sc_fft_run(f, r, i, 0);
    for (int b = 0; b <= N / 2; b++) {
        double gr = 0, gi = 0, fr = b * sr / N;
        for (int q = 0; q < np; q++) { gr += amp[q] * cos(-2 * M_PI * fr * tau[q]); gi += amp[q] * sin(-2 * M_PI * fr * tau[q]); }
        double xr = r[b] * gr - i[b] * gi, xi = r[b] * gi + i[b] * gr;
        r[b] = xr; i[b] = xi;
        if (b > 0 && b < N / 2) { r[N - b] = xr; i[N - b] = -xi; }
    }
    sc_fft_run(f, r, i, 1);
    for (uint32_t k = 0; k < n; k++) rx[k] = (float)r[k];
    sc_fft_destroy(f); free(r); free(i);
}

static void test_vna_range(void)
{
    const double sr = 48000, c = 343;
    uint32_t nc; float *ch = sc_chirp(sr, 2000, 8000, 0.1, 0.9, &nc);
    uint32_t n = 48000, pre = 2400;
    float *ref = calloc(n, sizeof(float)), *rx = malloc(sizeof(float) * n);
    for (uint32_t k = 0; k < nc; k++) ref[pre + k] = ch[k];
    double lat = 0.1234567;                     /* unknown device latency */
    double tau[3] = { lat, lat + 2 * 1.20 / c, lat + 2 * 1.30 / c }, amp[3] = { 1.0, 0.05, 0.03 };
    make_rx(ref, n, sr, 3, tau, amp, rx);
    sc_vna v;
    CHECK(sc_vna_measure(&v, rx, ref, n, sr, 2000, 8000) == 0, "S21 measured (%d bins)", v.nb);
    /* |S21| at mid band = |1 + 0.05 e.. + 0.03 e..| within [0.92, 1.08] */
    double m = hypot(v.hr[v.nb / 2], v.hi[v.nb / 2]);
    CHECK(m > 0.9 && m < 1.1, "|S21| mid band %.3f (expected about 1)", m);
    CHECK(sc_vna_align(&v, -10) == 0 && fabs(v.direct_s - lat) < 2e-6,
          "direct path aligned: %.7f s (true %.7f s)", v.direct_s, lat);
    CHECK(fabs(v.direct_amp - 1.0) < 0.05, "direct amplitude %.3f (expected 1)", v.direct_amp);
    sc_profile p;
    sc_vna_profile(&v, 0, 0.012, 8, 1, &p);
    /* two echoes 10 cm apart (resolution c/2B = 2.9 cm): find the two largest local maxima past 1 m */
    int i1 = -1, i2 = -1;
    for (int i = 1; i < p.n - 1; i++) {
        double a = hypot(p.re[i], p.im[i]);
        if (c * (p.t0 + i * p.dt) / 2 < 1.0) continue;
        if (a < hypot(p.re[i - 1], p.im[i - 1]) || a < hypot(p.re[i + 1], p.im[i + 1])) continue;
        if (i1 < 0 || a > hypot(p.re[i1], p.im[i1])) { i2 = i1; i1 = i; }
        else if (i2 < 0 || a > hypot(p.re[i2], p.im[i2])) i2 = i;
    }
    double d1 = c * (p.t0 + i1 * p.dt) / 2, d2 = c * (p.t0 + i2 * p.dt) / 2;
    CHECK(fabs(d1 - 1.20) < 0.005, "echo 1 at %.4f m (true 1.200), |h| %.3f (true 0.05)", d1, hypot(p.re[i1], p.im[i1]));
    CHECK(fabs(d2 - 1.30) < 0.005, "echo 2 at %.4f m (true 1.300)", d2);
    sc_profile_free(&p); sc_vna_free(&v);
    free(ch); free(ref); free(rx);
}

static void test_sar_point(void)
{
    /* synthetic monostatic-ish scan of one point target; check the image peak lands on it */
    const double sr = 48000, c = 343, X = 0.33, Y = 1.5;
    uint32_t nc; float *ch = sc_chirp(sr, 2000, 8000, 0.05, 0.9, &nc);
    uint32_t n = 16384, pre = 1000;
    float *ref = calloc(n, sizeof(float)), *rx = malloc(sizeof(float) * n);
    for (uint32_t k = 0; k < nc; k++) ref[pre + k] = ch[k];
    sc_sar_params sp = sc_sar_defaults();
    sp.c = c; sp.mic_dx = 0.1; sp.x0 = -0.3; sp.x1 = 1.0; sp.y0 = 0.5; sp.y1 = 2.5; sp.res = 0.01;
    int npos = 41; double xs[41]; sc_profile prof[41];
    for (int k = 0; k < npos; k++) {
        xs[k] = k * 0.02;
        double d = 0.1, lat = 0.03 + 0.001 * k;
        double rs = hypot(X - xs[k], Y), rm = hypot(X - xs[k] - 0.1, Y);
        double tau[2] = { lat + d / c, lat + (rs + rm) / c }, amp[2] = { 1, 0.02 };
        make_rx(ref, n, sr, 2, tau, amp, rx);
        sc_vna v; sc_vna_measure(&v, rx, ref, n, sr, 2000, 8000); sc_vna_align(&v, -10);
        sc_vna_profile(&v, -0.002, 0.03, 4, 1, &prof[k]);
        sc_vna_free(&v);
    }
    /* remove the direct path: same at every position */
    sc_sar_image img;
    CHECK(sc_sar_backproject(&sp, npos, xs, prof, &img) == 0, "backprojection %dx%d", img.nx, img.ny);
    double px, py;
    /* ignore the near field where the direct path smears */
    for (int iy = 0; iy < img.ny; iy++) if (img.y0 + iy * img.res < 0.8)
        for (int ix = 0; ix < img.nx; ix++) { img.re[iy * img.nx + ix] = 0; img.im[iy * img.nx + ix] = 0; }
    sc_sar_image_peak(&img, &px, &py);
    CHECK(fabs(px - X) < 0.03 && fabs(py - Y) < 0.03, "target imaged at (%.2f, %.2f), true (%.2f, %.2f)", px, py, X, Y);
    double t = sc_sar_delay(&sp, 0, 0.05, 1.0);
    CHECK(fabs(t - (2 * hypot(0.05, 1.0) - 0.1) / c) < 1e-12, "delay model symmetric case");
    sc_sar_image_free(&img);
    for (int k = 0; k < npos; k++) sc_profile_free(&prof[k]);
    free(ch); free(ref); free(rx);
}

int main(void)
{
    test_vna_range();
    test_sar_point();
    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails ? 1 : 0;
}
