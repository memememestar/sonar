/* Tests for the multi-phone / multi-speaker pipeline on a synthetic scene (no audio hardware). */
#include "sc_mrun.h"
#include "sc_msim.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); } else printf("ok   "); \
                              printf(__VA_ARGS__); printf("\n"); } while (0)

static void test_solver(void)
{
    /* exact pair speeds from the geometry -> the solver must give back v (and p) */
    sc_pt spk[2] = { { 0.5, -0.3 }, { 3.5, -0.3 } }, mic[3] = { { 1, -0.2 }, { 2, -0.2 }, { 3, -0.2 } };
    sc_pt p = { 2.3, 1.8 }, v = { 0.6, -0.4 };
    sc_pair_obs o[6]; int k = 0;
    for (int s = 0; s < 2; s++) for (int m = 0; m < 3; m++) {
        o[k].spk = spk[s]; o[k].mic = mic[m]; o[k].v_meas = sc_bistatic_speed(spk[s], mic[m], p, v); o[k].weight = 1; k++;
    }
    sc_vel_area ar = { -0.5, 0.3, 5, 5, 0.05, 0 };
    sc_vel_fix f;
    sc_vel_solve(o, k, &ar, NULL, &f);
    CHECK(fabs(f.v.x - v.x) < 0.05 && fabs(f.v.y - v.y) < 0.05, "solver: v = (%.2f, %.2f), true (0.60, -0.40)", f.v.x, f.v.y);
    sc_pt pred = p;
    sc_vel_solve(o, k, &ar, &pred, &f);
    CHECK(hypot(f.p.x - p.x, f.p.y - p.y) < 0.3, "solver with prior: p = (%.2f, %.2f), true (2.30, 1.80)", f.p.x, f.p.y);
}

typedef struct { const sc_msim_params *sp; double t_off; int n, motion, still_false, moving, moving_found, fixes;
                 double vx_err, vy_err; int nerr; } acc;

static void on_frame(const sc_mrun_frame *f, void *user)
{
    acc *a = user;
    double t = f->t + a->t_off;                         /* phone-1 time -> true scene time */
    /* judge only windows that sit fully inside one leg of the walk */
    sc_pt v0 = sc_msim_vel(a->sp, t - 0.8), v1 = sc_msim_vel(a->sp, t + 0.8), v = sc_msim_vel(a->sp, t);
    if (fabs(v0.x - v1.x) > 1e-6 || fabs(v0.y - v1.y) > 1e-6) return;
    double sp = hypot(v.x, v.y);
    a->n++;
    if (sp == 0) { a->still_false += f->motion; return; }
    a->moving++; a->moving_found += f->motion;
    if (f->fix_ok) { a->fixes++; a->vx_err += fabs(f->fix.v.x - v.x); a->vy_err += fabs(f->fix.v.y - v.y); a->nerr++; }
}

static void test_pipeline(void)
{
    sc_msim_params sp = sc_msim_defaults();
    sc_mrun_in in = {0};
    float *x[SC_MSIM_MAX];
    in.nspk = sp.nspk; in.nmic = sp.nmic;
    for (int s = 0; s < sp.nspk; s++) { in.spk[s] = sp.spk[s].pos; in.f0[s] = sp.spk[s].f0; }
    for (int m = 0; m < sp.nmic; m++) {
        x[m] = sc_msim_record(&sp, m, &in.n[m]);
        in.x[m] = x[m]; in.mic[m] = sp.mic[m].pos; in.fs[m] = sp.mic[m].fs;
    }
    in.has_area = 1; in.area = (sc_vel_area){ -0.5, 0.3, 5, 5, 0.1, 0 };
    in.hop = 0.1;
    sc_mrun_sync sy; char err[256];
    int r = sc_mrun(&in, &sy, NULL, NULL, err, sizeof err);
    CHECK(r == 0, "sync ran (%s)", r ? err : "ok");
    for (int m = 1; m < sp.nmic; m++) {
        double true_off = sp.mic[m].start_s - sp.mic[0].start_s;
        /* clap arrives later at farther phones: allow the path difference (~1 m -> 3 ms) */
        CHECK(fabs(sy.offset_s[m] - true_off) < 0.005, "phone %d start offset %.4f s (true %.4f)", m + 1, sy.offset_s[m], true_off);
        double true_ppm = ((1 + sp.mic[m].ppm * 1e-6) / (1 + sp.mic[0].ppm * 1e-6) - 1) * 1e6;
        CHECK(fabs(sy.ppm_clap[m] - true_ppm) < 15, "phone %d clock from claps %+.1f ppm (true %+.1f)", m + 1, sy.ppm_clap[m], true_ppm);
        CHECK(fabs(sy.ppm_tone[m] - true_ppm) < 5, "phone %d clock from tones %+.1f ppm (true %+.1f)", m + 1, sy.ppm_tone[m], true_ppm);
    }
    acc a = { &sp, sp.mic[0].start_s, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    sc_mrun(&in, &sy, on_frame, &a, err, sizeof err);
    CHECK(a.still_false == 0, "no MOTION while standing still (%d false of %d still updates)", a.still_false, a.n - a.moving);
    CHECK(a.moving_found >= 0.9 * a.moving, "MOTION while walking: %d of %d", a.moving_found, a.moving);
    double ex = a.nerr ? a.vx_err / a.nerr : 9, ey = a.nerr ? a.vy_err / a.nerr : 9;
    CHECK(a.nerr > 0.8 * a.moving && ex < 0.2 && ey < 0.2, "velocity solved in %d updates, mean error vx %.3f vy %.3f m/s", a.nerr, ex, ey);
    for (int m = 0; m < sp.nmic; m++) free(x[m]);
}

static void test_one_clap(void)
{
    /* only one clap: the clock drift must then come from the tone frequencies */
    sc_msim_params sp = sc_msim_defaults();
    sp.clap_t[1] = 1e9; sp.seconds = 12;
    sc_mrun_in in = {0};
    float *x[SC_MSIM_MAX];
    in.nspk = sp.nspk; in.nmic = sp.nmic;
    for (int s = 0; s < sp.nspk; s++) { in.spk[s] = sp.spk[s].pos; in.f0[s] = sp.spk[s].f0; }
    for (int m = 0; m < sp.nmic; m++) { x[m] = sc_msim_record(&sp, m, &in.n[m]); in.x[m] = x[m]; in.fs[m] = sp.mic[m].fs; }
    sc_mrun_sync sy; char err[256];
    int r = sc_mrun(&in, &sy, NULL, NULL, err, sizeof err);
    CHECK(r == 0 && sy.drift_from == 1, "one clap: drift taken from the tones (mode %d)", sy.drift_from);
    double true_ppm = ((1 + sp.mic[1].ppm * 1e-6) / (1 + sp.mic[0].ppm * 1e-6) - 1) * 1e6;
    CHECK(fabs(sy.ppm_tone[1] - true_ppm) < 5, "one clap: phone 2 clock %+.1f ppm (true %+.1f)", sy.ppm_tone[1], true_ppm);
    for (int m = 0; m < sp.nmic; m++) free(x[m]);
}

int main(void)
{
    test_solver();
    test_pipeline();
    test_one_clap();
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
