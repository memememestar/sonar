/* Tests for the CW Doppler detector on synthetic scenes (no audio hardware). */
#include "sc_doppler.h"
#include "sc_dopsim.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); } else printf("ok   "); \
                              printf(__VA_ARGS__); printf("\n"); } while (0)

typedef struct { int frames, motion, still_false, moving_missed; double verr_max, vsum; int vn; } stats;

/* Run the detector over a scene, judge each update against the script.
   Updates within `guard` s of a phase change are skipped (the 1.3 s window straddles it). */
static stats run_scene(const sc_dopsim_params *sp, double guard, double sign_of_interest)
{
    stats st = {0};
    uint32_t n; float *x = sc_dopsim_make(sp, &n);
    sc_dop_params p = sc_doppler_defaults(sp->fs);
    p.f0 = sp->f0;
    sc_doppler *d = sc_doppler_create(&p);
    double win = p.nfft / sc_doppler_bb_rate(d);
    uint32_t hop = (uint32_t)(0.1 * sp->fs);
    for (uint32_t s = 0; s + hop <= n; s += hop) {
        sc_doppler_push(d, x + s, hop);
        sc_dop_frame f;
        if (sc_doppler_analyze(d, &f)) continue;
        /* the window covers [t - win, t]; require the whole window inside one phase */
        double q = sp->seconds / 4, a = f.t - win - guard, b = f.t + guard;
        int same = (int)floor(a / q) == (int)floor(b / q) && a >= 0;
        if (!same) continue;
        double vt = sc_dopsim_velocity(sp, f.t - win / 2);
        if (sign_of_interest != 0 && (vt == 0 ? 0 : (vt > 0 ? 1 : -1)) != sign_of_interest && vt != 0) continue;
        st.frames++;
        st.motion += f.motion;
        if (vt == 0 && f.motion) st.still_false++;
        if (vt != 0) {
            if (!f.motion) st.moving_missed++;
            else { double e = fabs(f.v_mps - vt); if (e > st.verr_max) st.verr_max = e; st.vsum += f.v_mps; st.vn++; }
        }
    }
    sc_doppler_destroy(d); free(x);
    return st;
}

static void test_static_only(double fs)
{
    sc_dopsim_params sp = sc_dopsim_defaults();
    sp.fs = fs; sp.target_dbc = -300; sp.seconds = 8;      /* wall echo only */
    uint32_t n; float *x = sc_dopsim_make(&sp, &n);
    sc_dop_params p = sc_doppler_defaults(fs);
    sc_doppler *d = sc_doppler_create(&p);
    int frames = 0, motion = 0; double carrier = 0, worst = -300;
    uint32_t hop = (uint32_t)(0.1 * fs);
    for (uint32_t s = 0; s + hop <= n; s += hop) {
        sc_doppler_push(d, x + s, hop);
        sc_dop_frame f;
        if (sc_doppler_analyze(d, &f) == 0) { frames++; motion += f.motion; carrier = f.carrier_db; if (f.peak_dbc > worst) worst = f.peak_dbc; }
    }
    CHECK(frames > 40 && motion == 0, "fs %.0f: static wall only -> no motion in %d updates (worst residual %.0f dBc)", fs, frames, worst);
    CHECK(fabs(carrier - 20 * log10(0.3)) < 0.2, "fs %.0f: carrier level %.2f dBFS (expected %.2f)", fs, carrier, 20 * log10(0.3));
    sc_doppler_destroy(d); free(x);
}

static void test_walk(double fs, double f0, double speed, double dbc)
{
    sc_dopsim_params sp = sc_dopsim_defaults();
    sp.fs = fs; sp.f0 = f0; sp.speed = speed; sp.target_dbc = dbc; sp.seconds = 16;
    stats st = run_scene(&sp, 0.5, 0);
    CHECK(st.frames > 20 && st.still_false == 0 && st.moving_missed == 0,
          "fs %.0f f0 %.0f: %.1f m/s at %.0f dBc: %d updates, %d false alarms while still, %d missed while walking",
          fs, f0, speed, dbc, st.frames, st.still_false, st.moving_missed);
    double tol = 0.1 * speed + 0.05;
    CHECK(st.vn > 0 && st.verr_max < tol, "   speed error max %.3f m/s (tolerance %.3f)", st.verr_max, tol);
    sp.seed = 7;
    stats toward = run_scene(&sp, 0.5, +1), away = run_scene(&sp, 0.5, -1);
    CHECK(toward.vn > 0 && toward.vsum / toward.vn > 0 && away.vn > 0 && away.vsum / away.vn < 0,
          "   direction: toward mean %+.2f m/s, away mean %+.2f m/s", toward.vn ? toward.vsum / toward.vn : 0,
          away.vn ? away.vsum / away.vn : 0);
}

static void sensitivity(void)
{
    printf("info sensitivity (1 m/s, noise -80 dBFS): ");
    double last = 0;
    for (double dbc = -40; dbc >= -110; dbc -= 10) {
        sc_dopsim_params sp = sc_dopsim_defaults();
        sp.target_dbc = dbc; sp.seconds = 16;
        stats st = run_scene(&sp, 0.5, 0);
        double pd = st.vn + st.moving_missed ? (double)st.vn / (st.vn + st.moving_missed) : 0;
        printf("%.0f dBc: %.0f%%  ", dbc, 100 * pd);
        if (pd > 0.9) last = dbc;
    }
    printf("\n");
    CHECK(last <= -70, "detects a person echo at least 70 dB below the wall echo (reliable down to %.0f dBc)", last);
}

int main(void)
{
    test_static_only(48000);
    test_static_only(44100);   /* fs/D not an exact multiple: checks the 2*f0 mixing image is suppressed */
    test_static_only(16000);   /* e.g. a phone mic in voice mode */
    test_walk(48000, 1500, 1.0, -50);
    test_walk(48000, 1500, 0.5, -60);
    test_walk(44100, 1000, 2.0, -50);
    test_walk(48000, 2000, 1.0, -50);
    sensitivity();
    sc_dop_params bad = sc_doppler_defaults(48000); bad.nfft = 100;
    CHECK(sc_doppler_create(&bad) == NULL, "rejects nfft that is not a power of two");
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
