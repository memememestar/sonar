/* Synthetic tests for the vitals pipeline (no audio hardware). Run: ctest, or ./test_vitals */
#include "sc_vitals.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); } else printf("ok   "); \
                              printf(__VA_ARGS__); printf("\n"); } while (0)

static const double FS = 48000, AMP = 0.3;

/* run a scene for `secs` and analyse */
static sc_vitals_result run(sc_vitals_sim sim, sc_vitals_params p, double secs, sc_vitals **keep)
{
    sc_vitals *v = sc_vitals_create(FS, &p);
    float buf[4800];
    for (int b = 0; b < (int)(secs * 10); b++) {
        sc_vitals_sim_run(&sim, &p, AMP, buf, 4800);
        sc_vitals_push(v, buf, 4800);
    }
    sc_vitals_result r;
    sc_vitals_analyze(v, &r);
    if (keep) *keep = v; else sc_vitals_destroy(v);
    return r;
}

static void show(const char *name, const sc_vitals_result *r)
{
    printf("     %-28s breath %5.1f/min SNR %5.1f dB | heart %5.1f/min SNR %4.1f dB | tone %d level %.1f dBFS mod %.1f dB drift %.1f ppm motion %.2f method %d\n",
           name, r->breath_bpm, r->breath_snr_db, r->heart_bpm, r->heart_snr_db, r->best,
           r->level_db[r->best], r->mod_db[r->best], r->drift_ppm[r->best], r->motion, r->method[r->best]);
}

int main(void)
{
    sc_vitals_params p = sc_vitals_defaults();
    sc_vitals_sim s0 = sc_vitals_sim_defaults(FS);

    /* 1. basic scene: chest echo -40 dB below the static echo, 15 breaths/min */
    sc_vitals_result r = run(s0, p, 40, NULL);
    show("default", &r);
    CHECK(r.valid && r.breathing, "breathing detected in default scene");
    CHECK(fabs(r.breath_bpm - 15) < 1, "breathing rate 15/min (got %.2f)", r.breath_bpm);
    CHECK(fabs(r.level_db[0] - 20 * log10(AMP / 2 * 0.5)) < 0.5, "tone level %.2f dBFS (expected %.2f)",
          r.level_db[0], 20 * log10(AMP / 2 * 0.5));

    /* 2. heart: strong chest echo so the 0.3 mm heartbeat is visible */
    sc_vitals_sim s = s0; s.chest_amp = 0.05; s.noise_rms = 0.0005;
    r = run(s, p, 40, NULL);
    show("heart, strong echo", &r);
    CHECK(fabs(r.heart_bpm - 72) < 3 && r.heart_snr_db > 10, "heart 72/min found (got %.1f, %.1f dB)", r.heart_bpm, r.heart_snr_db);

    /* 3. clock drift between speaker and mic (Continuity) */
    s = s0; s.drift_ppm = 40;
    r = run(s, p, 40, NULL);
    show("drift 40 ppm", &r);
    CHECK(r.breathing && fabs(r.breath_bpm - 15) < 1, "rate survives 40 ppm clock drift (got %.2f)", r.breath_bpm);
    CHECK(fabs(r.drift_ppm[0] - 40) < 3, "drift estimate %.1f ppm", r.drift_ppm[0]);

    /* 4. slow and fast breathing */
    s = s0; s.breath_hz = 0.15;
    r = run(s, p, 45, NULL);
    show("9/min", &r);
    CHECK(r.breathing && fabs(r.breath_bpm - 9) < 1, "slow breathing 9/min (got %.2f)", r.breath_bpm);
    s = s0; s.breath_hz = 0.5;
    r = run(s, p, 40, NULL);
    show("30/min", &r);
    CHECK(r.breathing && fabs(r.breath_bpm - 30) < 1, "fast breathing 30/min (got %.2f)", r.breath_bpm);

    /* 5. weak echo (through-wall-like): -60 dB below static, find the limit */
    s = s0; s.chest_amp = 0.0005;
    r = run(s, p, 40, NULL);
    show("chest -60 dB", &r);
    CHECK(r.breathing && fabs(r.breath_bpm - 15) < 1, "weak echo -60 dB still detected (got %.2f, %.1f dB)", r.breath_bpm, r.breath_snr_db);

    /* 6. nobody there: no false alarm over several noise seeds */
    int false_alarms = 0; double worst = -99;
    for (int seed = 1; seed <= 30; seed++) {
        s = s0; s.chest_amp = 0; s.rng = 777u * seed;
        r = run(s, p, 35, NULL);
        if (r.breathing) false_alarms++;
        if (r.breath_snr_db > worst) worst = r.breath_snr_db;
    }
    CHECK(false_alarms == 0, "empty room: no false detections in 30 runs (worst SNR %.1f dB, threshold %.0f)", worst, p.detect_db);

    /* 7. frequency diversity: one tone sits in a deep fade, the other still works */
    p.ntones = 2; p.tones_hz[0] = 1500; p.tones_hz[1] = 1700;
    s = s0;
    r = run(s, p, 40, NULL);
    CHECK(r.best >= 0 && r.best < 2, "picks one of two tones (best=%d, SNR %.1f / %.1f dB)", r.best, r.snr_db[0], r.snr_db[1]);

    /* 8. ultrasonic tone (in-room sanity test setting) */
    p.ntones = 1; p.tones_hz[0] = 18000;
    r = run(s0, p, 40, NULL);
    show("18 kHz", &r);
    CHECK(r.breathing && fabs(r.breath_bpm - 15) < 1, "18 kHz tone, phase wraps: 15/min (got %.2f)", r.breath_bpm);
    CHECK(r.method[0] == 1 && fabs(r.depth_mm[0] - 10) < 1.5, "18 kHz: chest motion %.1f mm peak-to-peak (true 10)", r.depth_mm[0]);

    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails != 0;
}
