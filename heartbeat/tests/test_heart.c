/* Synthetic tests for HeartScope (no audio hardware). Run: ctest, or ./test_heart */
#include "hb_heart.h"
#include <math.h>
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL "); } else printf("ok   "); \
                              printf(__VA_ARGS__); printf("\n"); } while (0)
static const double FS = 48000, AMP = 0.2;
static const char *qname[] = { "none", "weak", "GOOD" };

static hb_result run(hb_sim s, hb_params p, double secs)
{
    hb *h = hb_create(FS, &p);
    float buf[4800];
    for (int b = 0; b < (int)(secs * 10); b++) { hb_sim_run(&s, &p, AMP, buf, 4800); hb_push(h, buf, 4800); }
    hb_result r;
    hb_analyze(h, &r);
    hb_destroy(h);
    printf("     bpm %5.1f (spec %5.1f acf %5.1f) SNR %4.1f dB acf %.2f q=%s breath %4.1f tone %.0f drift %.1f ppm | ",
           r.bpm, r.bpm_spec, r.bpm_acf, r.snr_db, r.acf, qname[r.quality], r.breath_bpm, r.tone_hz, r.drift_ppm);
    return r;
}

int main(void)
{
    hb_params p = hb_defaults();
    hb_sim s0 = hb_sim_defaults(FS);

    /* 1. heart rates across the band, normal breathing (15/min, 4 mm), 30 ppm clock drift */
    double rates[] = { 50, 60, 72, 85, 100, 120, 150 };
    for (int i = 0; i < 7; i++) {
        hb_sim s = s0; s.heart_bpm = rates[i]; s.drift_ppm = 30; s.rng += i;
        hb_result r = run(s, p, 30);
        CHECK(r.quality >= HB_WEAK && fabs(r.bpm - rates[i]) <= 3, "%.0f /min while breathing", rates[i]);
    }
    /* 2. breath held: should be a good reading */
    { hb_sim s = s0; s.breath_mm = 0; hb_result r = run(s, p, 25);
      CHECK(r.quality == HB_GOOD && fabs(r.bpm - 72) <= 2, "72 /min, breath held"); }
    /* 3. heart rate equal to a breathing harmonic: 15 breaths/min x 5 = 75 /min */
    { hb_sim s = s0; s.heart_bpm = 75; hb_result r = run(s, p, 30);
      CHECK(r.quality >= HB_WEAK && fabs(r.bpm - 75) <= 3, "75 /min (= 5th breathing harmonic)"); }
    /* 4. weaker echo (chest further away) */
    { hb_sim s = s0; s.chest_amp = s.direct_amp * pow(10, -25 / 20.0); hb_result r = run(s, p, 30);
      CHECK(r.quality >= HB_WEAK && fabs(r.bpm - 72) <= 3, "72 /min, chest echo -25 dB"); }
    { hb_sim s = s0; s.chest_amp = s.direct_amp * pow(10, -30 / 20.0); hb_result r = run(s, p, 30);
      CHECK(r.quality == HB_NONE || fabs(r.bpm - 72) <= 3, "chest echo -30 dB (limit): correct or no reading"); }
    /* 4b. weaker heartbeat movement (0.1 mm) */
    { hb_sim s = s0; s.heart_mm = 0.1; hb_result r = run(s, p, 30);
      CHECK(r.quality >= HB_WEAK && fabs(r.bpm - 72) <= 3, "72 /min, 0.1 mm heartbeat"); }
    /* 4c. 10x more room noise: breathing hides the heart, holding the breath brings it back */
    { hb_sim s = s0; s.noise_rms = 0.02; hb_result r = run(s, p, 30);
      CHECK(r.quality == HB_NONE || fabs(r.bpm - 72) <= 3, "72 /min, noisy room, breathing: correct or no reading"); }
    { hb_sim s = s0; s.noise_rms = 0.02; s.breath_mm = 0; hb_result r = run(s, p, 25);
      CHECK(r.quality == HB_NONE || fabs(r.bpm - 72) <= 3, "72 /min, noisy room, breath held: correct or no reading (past the limit)"); }
    /* 4d. both: past the limit. Must not show a wrong number (no reading is fine). */
    { hb_sim s = s0; s.heart_mm = 0.1; s.noise_rms = 0.02; hb_result r = run(s, p, 30);
      CHECK(r.quality == HB_NONE || fabs(r.bpm - 72) <= 3, "0.1 mm + noisy room: correct or no reading"); }
    /* 4e. faster breathing (20/min) and 1.5 kHz tones instead of ultrasound, for comparison */
    { hb_sim s = s0; s.breath_hz = 20 / 60.0; hb_params q = p; q.tones_hz[0] = 1500; q.tones_hz[1] = 1700;
      hb_result r = run(s, q, 30);
      printf("(info only: audible tones, expect a weaker SNR than ultrasound)\n"); (void)r; }
    /* 5. nobody there: must not report a heart rate */
    { hb_sim s = s0; s.chest_amp = 0; hb_result r = run(s, p, 30);
      CHECK(r.quality == HB_NONE, "empty scene gives no reading"); }
    /* 6. person breathing but no heartbeat movement: must not invent one */
    { hb_sim s = s0; s.heart_mm = 0; hb_result r = run(s, p, 30);
      CHECK(r.quality == HB_NONE, "breathing only gives no heart reading"); }
    /* 7. randomised: breathing 10-21 /min and 2-6 mm, drift 0-40 ppm, heart 45-170 /min.
          A wrong number is never acceptable; "no reading" is allowed but should be rare. */
    {
        const char *nm[] = { "random heart rates", "nobody there", "breathing only" };
        for (int sc = 0; sc < 3; sc++) {
            int ok = 0, none = 0, wrong = 0;
            for (int seed = 0; seed < 12; seed++) {
                hb_sim s = s0;
                s.rng = 1000 + seed * 77; s.drift_ppm = (seed % 5) * 10;
                s.breath_hz = (10 + seed % 12) / 60.0; s.breath_mm = 2 + seed % 5;
                s.heart_bpm = 45 + (seed * 37) % 125;
                if (sc == 1) s.chest_amp = 0;
                if (sc == 2) s.heart_mm = 0;
                hb *h = hb_create(FS, &p);
                float buf[4800];
                for (int b = 0; b < 300; b++) { hb_sim_run(&s, &p, AMP, buf, 4800); hb_push(h, buf, 4800); }
                hb_result r;
                hb_analyze(h, &r);
                hb_destroy(h);
                if (r.quality == HB_NONE) none++;
                else if (sc == 0 && fabs(r.bpm - s.heart_bpm) <= 3) ok++;
                else wrong++;
            }
            printf("     %-20s correct %2d  no reading %2d  wrong %2d | ", nm[sc], ok, none, wrong);
            CHECK(wrong == 0 && (sc != 0 || ok >= 10), "randomised: %s", nm[sc]);
        }
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
