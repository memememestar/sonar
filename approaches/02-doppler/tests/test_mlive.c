/* Live multi-phone simulator: a walk along the wall must be detected with the right direction,
   an empty room must stay quiet, and the engine must give the same answer in any step size. */
#include "sc_mlive.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } else { printf("ok: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static sc_mlive_score S;
static void run(int id, double dt, double *r)
{
    sc_mlive_cfg c = sc_mlive_defaults();
    sc_mlive_scen_apply(id, &c);
    sc_mlive *e = sc_mlive_create(&c);
    memset(&S, 0, sizeof S);
    sc_mlive_frame fr[16];
    for (double t = 0; t < sc_mlive_scen(id)->seconds; t += dt) {
        for (int i = 0; i < SC_ML_PEOPLE; i++) { sc_pt p; int on = sc_mlive_scen_pos(id, i, t + dt, &p); sc_mlive_set_person(e, i, p, on); }
        int n = sc_mlive_step(e, dt, fr, 16);
        for (int k = 0; k < n; k++) if (fr[k].t > 1.5) sc_mlive_score_add(&S, &fr[k]);
    }
    sc_mlive_score_get(&S, &r[0], &r[1], &r[2], &r[3]);
    sc_mlive_destroy(e);
}

int main(void)
{
    double r[4], q[4];
    run(0, 1.0 / 60, r);
    CHECK(r[0] > 90, "walk along the wall detected %.0f%% of the time", r[0]);
    CHECK(r[2] < 20, "direction error %.1f deg", r[2]);
    CHECK(r[3] < 0.8, "position error %.2f m", r[3]);
    run(0, 0.25, q);
    CHECK(fabs(q[2] - r[2]) < 5 && q[0] > 90, "same result with 0.25 s steps (%.0f%%, %.1f deg)", q[0], q[2]);
    run(1, 1.0 / 60, r);
    CHECK(r[0] > 90 && r[2] < 20, "toward/away: %.0f%%, %.1f deg", r[0], r[2]);
    run(9, 1.0 / 60, r);
    CHECK(r[1] < 5, "empty room: %.0f%% false alarms", r[1]);
    run(3, 1.0 / 60, r);
    CHECK(r[1] < 10, "standing still mid-walk: %.0f%% false alarms", r[1]);
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
