/* Tests for approach 1 on a simulated room (no audio hardware). Run: ctest, or ./test_resonance */
#include "res_core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); } else printf("ok   "); printf(__VA_ARGS__); printf("\n"); } while (0)

static const uint32_t SR = 48000;

/* Run `readings` readings of the probe through the room, return how many were "present". */
static int run(res_probe *p, res_room *room, res_detector *d, int readings, double gain, int calibrate, double *zmax)
{
    const uint32_t n = res_probe_period(p);
    float *x = malloc(sizeof(float) * n), *y = malloc(sizeof(float) * n);
    for (uint32_t i = 0; i < n; i++) x[i] = (float)(res_probe_signal(p)[i] * gain);
    int got = 0, present = 0; double zm = 0;
    while (got < readings) {
        res_room_process(room, x, y, n);
        res_reading rd;
        if (!res_probe_feed(p, y, &rd)) continue;
        got++;
        if (calibrate) res_detector_add_baseline(d, rd.level_db);
        else { res_score s = res_detector_score(d, rd.level_db, NULL); present += s.present; if (s.z > zm) zm = s.z; }
    }
    if (zmax) *zmax = zm;
    free(x); free(y);
    return present;
}

static void test_probe_flat(void)
{
    res_params pp = res_defaults();
    res_probe *p = res_probe_create(&pp, SR);
    const uint32_t n = res_probe_period(p);
    double peak = 0;
    for (uint32_t i = 0; i < n; i++) peak = fmax(peak, fabs(res_probe_signal(p)[i]));
    CHECK(fabs(peak - pp.amp) < 1e-4, "probe peak amplitude %.4f (want %.2f)", peak, pp.amp);
    int nb = res_probe_bins(p);
    CHECK(res_probe_freq(p, 0) >= 40 && res_probe_freq(p, nb - 1) <= 100, "%d tones from %.2f to %.2f Hz", nb, res_probe_freq(p, 0), res_probe_freq(p, nb - 1));
    /* crest factor: a Schroeder multisine should be far below sqrt(2*nb) of an in-phase sum */
    double rms = 0; for (uint32_t i = 0; i < n; i++) rms += res_probe_signal(p)[i] * res_probe_signal(p)[i];
    rms = sqrt(rms / n);
    CHECK(peak / rms < 2.5, "crest factor %.2f (low = more energy per tone)", peak / rms);
    res_reading rd; int done = 0;
    for (int k = 0; k < pp.avg_periods; k++) done = res_probe_feed(p, res_probe_signal(p), &rd);
    double lo = 1e9, hi = -1e9;
    for (int i = 0; i < nb; i++) { lo = fmin(lo, rd.level_db[i]); hi = fmax(hi, rd.level_db[i]); }
    CHECK(done && hi - lo < 0.01, "loopback response is flat (spread %.4f dB)", hi - lo);
    CHECK(rd.snr_db > 100, "loopback SNR %.0f dB", rd.snr_db);
    res_probe_destroy(p);
}

static void test_detect_person(void)
{
    res_params pp = res_defaults();
    res_probe *p = res_probe_create(&pp, SR);
    res_room *room = res_room_create(SR, 0.002, 3);
    res_detector *d = res_detector_create(res_probe_bins(p), 1);
    run(p, room, d, 2, 1.0, 0, NULL);  /* settle: no detector yet, discard */
    res_detector_destroy(d); d = res_detector_create(res_probe_bins(p), 1);
    run(p, room, d, 12, 1.0, 1, NULL);
    CHECK(res_detector_finish_baseline(d, 3.0, 0) == 0, "baseline from 12 readings, threshold z = %.2f", res_detector_threshold(d));

    double z; int fa = run(p, room, d, 15, 1.0, 0, &z);
    CHECK(fa == 0, "empty room: %d false alarms in 15 readings (max z %.2f)", fa, z);

    fa = run(p, room, d, 10, 1.41, 0, &z);
    CHECK(fa == 0, "speaker 3 dB louder, normalised: %d false alarms (max z %.2f)", fa, z);

    res_room_set_person(room, 0.003, 0.9);
    int hit = run(p, room, d, 10, 1.0, 0, &z);
    CHECK(hit >= 8, "person (modes -0.3%%, Q x0.9): present in %d/10 readings (max z %.1f)", hit, z);

    res_room_set_person(room, 0, 1);
    run(p, room, d, 3, 1.0, 0, NULL);                  /* let the debounce release */
    fa = run(p, room, d, 10, 1.0, 0, &z);
    CHECK(fa == 0, "person left: %d presence readings afterwards", fa);

    /* save / load round trip */
    const char *path = "test_baseline.txt";
    CHECK(res_detector_save(d, p, path) == 0, "baseline saved");
    res_detector *d2 = res_detector_load(path, p, 1);
    CHECK(d2 && fabs(res_detector_threshold(d2) - res_detector_threshold(d)) < 1e-4 &&
          fabs(res_detector_mean(d2)[5] - res_detector_mean(d)[5]) < 1e-4, "baseline loaded back");
    res_params other = pp; other.fmax = 120;
    res_probe *p2 = res_probe_create(&other, SR);
    CHECK(res_detector_load(path, p2, 1) == NULL, "baseline from other settings is rejected");
    remove(path);
    res_detector_destroy(d2); res_probe_destroy(p2);
    res_detector_destroy(d); res_room_destroy(room); res_probe_destroy(p);
}

/* Informational: smallest change the detector sees at this noise level. */
static void sensitivity(void)
{
    printf("\nSensitivity on the simulated room (noise 0.002 rms, Q unchanged):\n");
    const double shifts[] = { 0.0002, 0.0005, 0.001, 0.002, 0.005 };
    for (int s = 0; s < 5; s++) {
        res_params pp = res_defaults();
        res_probe *p = res_probe_create(&pp, SR);
        res_room *room = res_room_create(SR, 0.002, 11);
        res_detector *d = res_detector_create(res_probe_bins(p), 1);
        run(p, room, d, 2, 1.0, 1, NULL);
        res_detector_destroy(d); d = res_detector_create(res_probe_bins(p), 1);
        run(p, room, d, 12, 1.0, 1, NULL);
        res_detector_finish_baseline(d, 3.0, 0);
        res_room_set_person(room, shifts[s], 1.0);
        double z; int hit = run(p, room, d, 10, 1.0, 0, &z);
        printf("  mode shift %.2f%% (%.3f Hz at 70 Hz): z %6.2f vs threshold %.2f, present %d/10\n",
               100 * shifts[s], 70 * shifts[s], z, res_detector_threshold(d), hit);
        res_detector_destroy(d); res_room_destroy(room); res_probe_destroy(p);
    }
}

int main(void)
{
    test_probe_flat();
    test_detect_person();
    sensitivity();
    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}
