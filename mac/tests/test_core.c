/* Unit tests for the C core (no audio hardware needed). Run: ctest, or ./test_core */
#include "../core/sc_dsp.h"
#include "../core/sc_ping.h"
#include "../core/sc_wav.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } else { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static double frand(unsigned *s) { *s = *s * 1103515245u + 12345u; return ((*s >> 8) & 0xFFFF) / 32768.0 - 1.0; }

static void test_fft_roundtrip(void)
{
    int n = 1024; sc_fft *f = sc_fft_create(n);
    double re[1024], im[1024], o[1024]; unsigned s = 1;
    for (int i = 0; i < n; i++) { re[i] = o[i] = frand(&s); im[i] = 0; }
    sc_fft_run(f, re, im, 0); sc_fft_run(f, re, im, 1);
    double err = 0; for (int i = 0; i < n; i++) err = fmax(err, fabs(re[i] - o[i]));
    CHECK(err < 1e-12, "FFT forward+inverse roundtrip (max err %.2e)", err);
    CHECK(sc_fft_create(1000) == NULL, "FFT rejects non power of two");
    sc_fft_destroy(f);
}

static void test_spectrum_tone(void)
{
    const double sr = 48000, f = 19000, amp = 0.25;
    sc_spectrum *s = sc_spectrum_create(8192, sr);
    float *x = malloc(sizeof(float) * 8192);
    for (int i = 0; i < 8192; i++) x[i] = (float)(amp * sin(2 * M_PI * f * i / sr));
    sc_spectrum_process(s, x, 0);
    double pf, pl; sc_spectrum_peak(s, 20, &pf, &pl);
    double want = 20 * log10(amp);
    CHECK(fabs(pf - f) < 1.0, "19 kHz tone found at %.2f Hz", pf);
    CHECK(fabs(pl - want) < 0.5, "level %.2f dBFS (expected %.2f)", pl, want);
    free(x); sc_spectrum_destroy(s);
}

static void test_ping_echoes(void)
{
    const uint32_t sr = 48000;
    sc_ping job; memset(&job, 0, sizeof job);
    job.p = sc_ping_defaults(); job.sample_rate = sr;
    uint32_t nc; float *tx = sc_chirp(sr, job.p.f0, job.p.f1, job.p.length_s, 0.9, &nc);
    const uint32_t n = sr / 2, pre = 2400, lat = 576;
    float *rx = calloc(n, sizeof(float)); unsigned s = 7;
    const double d[3] = { 0.0, 1.2, 3.0 }, g[3] = { 0.5, 0.05, 0.01 };
    for (int e = 0; e < 3; e++) {
        uint32_t k = pre + lat + (uint32_t)lround(2 * d[e] / 343.0 * sr);
        for (uint32_t i = 0; i < nc && k + i < n; i++) rx[k + i] += (float)(g[e] * tx[i]);
    }
    for (uint32_t i = 0; i < n; i++) rx[i] += (float)(0.002 * frand(&s));
    CHECK(sc_ping_analyze(&job, rx, n, pre) == 0, "ping analysis runs");
    CHECK(fabs(job.direct_ms - lat * 1000.0 / sr) < 0.05, "direct path latency %.2f ms", job.direct_ms);
    CHECK(job.necho >= 2, "found %d echoes", job.necho);
    if (job.necho >= 2) {
        CHECK(fabs(job.echoes[0].metres - 1.2) < 0.01, "echo 1 at %.3f m (%.1f dB)", job.echoes[0].metres, job.echoes[0].db);
        CHECK(fabs(job.echoes[1].metres - 3.0) < 0.01, "echo 2 at %.3f m (%.1f dB)", job.echoes[1].metres, job.echoes[1].db);
    }
    free(tx); free(rx); sc_ping_free(&job);
}

static void test_wav(void)
{
    const char *path = "test_core_tmp.wav";
    float st[200]; for (int i = 0; i < 200; i++) st[i] = (float)(i - 100) / 100.0f;
    sc_wav w; CHECK(sc_wav_open(&w, path, 48000, 2) == 0, "wav open");
    sc_wav_write(&w, st, 60); sc_wav_write(&w, st + 120, 40);
    CHECK(sc_wav_close(&w) == 0, "wav close");
    float *d = NULL; uint64_t fr; uint32_t ch, sr;
    CHECK(sc_wav_read(path, &d, &fr, &ch, &sr) == 0 && fr == 100 && ch == 2 && sr == 48000, "wav read back 100 stereo frames @ 48 kHz");
    if (d) CHECK(d[0] == st[0] && d[199] == st[199], "wav samples identical");
    free(d); remove(path);
}

int main(void)
{
    test_fft_roundtrip();
    test_spectrum_tone();
    test_ping_echoes();
    test_wav();
    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails ? 1 : 0;
}
